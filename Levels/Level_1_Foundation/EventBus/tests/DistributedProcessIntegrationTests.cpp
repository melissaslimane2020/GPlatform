#include <GPlatform/Events/Distributed/DistributedEventNode.hpp>
#include <GPlatform/Events/Distributed/DistributedEventAcknowledgement.hpp>
#include <GPlatform/Events/EventOutbox.hpp>
#include <array>
#include <cassert>
#include <cerrno>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
using namespace GPlatform::Events;
namespace {
bool Transfer(int fd,void*data,std::size_t size,bool sendMode){
 auto*p=static_cast<unsigned char*>(data);std::size_t done=0;
 while(done<size){ssize_t n=0;if(sendMode)n=static_cast<ssize_t>(::send(fd,p+done,size-done,MSG_NOSIGNAL));else n=static_cast<ssize_t>(::recv(fd,p+done,size-done,0));if(n<=0)return false;done+=static_cast<std::size_t>(n);}return true;
}
bool PipeTransfer(int fd,void*data,std::size_t size,bool writeMode){auto*p=static_cast<unsigned char*>(data);std::size_t done=0;while(done<size){ssize_t n=0;if(writeMode)n=static_cast<ssize_t>(::write(fd,p+done,size-done));else n=static_cast<ssize_t>(::read(fd,p+done,size-done));if(n<=0)return false;done+=static_cast<std::size_t>(n);}return true;}
class SocketTransport final:public Distributed::Transport{
public:explicit SocketTransport(int fd):fd_(fd){
#ifdef SO_NOSIGPIPE
  int enabled=1;(void)::setsockopt(fd_,SOL_SOCKET,SO_NOSIGPIPE,&enabled,sizeof(enabled));
#endif
 }~SocketTransport()override{Close();}
 bool Send(std::span<const std::byte> frame,std::string&error)override{if(!Transfer(fd_,const_cast<std::byte*>(frame.data()),frame.size(),true)){error="socket send failed";return false;}return true;}
 bool Receive(std::vector<std::byte>&frame,std::string&error)override{
  std::array<std::byte,24> header{};if(!Transfer(fd_,header.data(),header.size(),false)){error="socket header read failed";return false;}
  std::uint32_t n=0;for(unsigned i=0;i<4;++i)n|=static_cast<std::uint32_t>(std::to_integer<unsigned char>(header[8+i]))<<(8*i);
  if(n>1024*1024){error="oversized frame";return false;}frame.assign(header.begin(),header.end());const auto old=frame.size();frame.resize(old+n);
  if(n&&!Transfer(fd_,frame.data()+old,n,false)){error="socket payload read failed";return false;}return true;
 }
 void Close()noexcept override{if(fd_>=0){::close(fd_);fd_=-1;}}
private:int fd_=-1;
};
class AllowSecurity final:public Distributed::SecurityProvider{
public:bool Authenticate(std::string_view,std::span<const std::byte>)override{return true;}
 bool Authorize(std::string_view,std::string_view)override{return true;}
 bool ProtectFrame(std::string_view,std::string_view,std::span<const std::byte>,std::span<const std::byte>f,std::vector<std::byte>&o,std::string&)override{o.assign(f.begin(),f.end());return true;}
 bool VerifyFrame(std::string_view,std::string_view,std::span<const std::byte>,std::span<const std::byte>,std::string&)override{return true;}
};
bool MakeFrame(std::uint64_t sequence,std::vector<std::byte>&frame){Distributed::FrameHeader h;h.sequence=sequence;h.flags=2;return Distributed::EncodeFrame(h,std::vector<std::byte>{std::byte{0x42}},frame,1024);}
void ChildReceiveAndCommit(int fd,const std::filesystem::path&peerPath,bool sendAck,int ackFd){
 auto store=std::make_shared<Distributed::PeerStateStore>(peerPath);auto transport=std::make_shared<SocketTransport>(fd);
 Distributed::Node node(Distributed::Config{},transport,std::make_shared<AllowSecurity>(),store);
 std::vector<std::byte>payload;std::string error;Distributed::FrameHeader header;
 if(!node.Receive("sender","events",{},payload,error,&header)||header.sequence!=1)_exit(20);
 auto decision=store->Inspect("sender","partition","consumer",EventId{501},1);
 if(sendAck){if(decision!=Distributed::PeerEventDecision::Duplicate)_exit(21);}
 else{if(decision!=Distributed::PeerEventDecision::New)_exit(22);if(!store->CommitProcessed("sender","partition","consumer",EventId{501},1))_exit(23);if(!node.CommitReceivedSequence("sender","events",1))_exit(24);}
 if(sendAck){
  usleep(120000);
  Distributed::ProcessingAcknowledgement ack{EventId{501},1,"receiver","partition","consumer",Distributed::AcknowledgementKind::Duplicate};
  std::vector<std::byte>bytes;if(!Distributed::EncodeAcknowledgement(ack,bytes))_exit(25);
  std::uint32_t n=static_cast<std::uint32_t>(bytes.size());if(!PipeTransfer(ackFd,&n,sizeof(n),true)||!PipeTransfer(ackFd,bytes.data(),bytes.size(),true))_exit(26);
 }
 _exit(0);
}
}
int main(){
 const auto root=std::filesystem::temp_directory_path();const auto peerPath=root/"gplatform-process-peer.journal";const auto senderPath=root/"gplatform-process-sender.journal";const auto outboxPath=root/"gplatform-process-outbox.journal";
 std::filesystem::remove(peerPath);std::filesystem::remove(senderPath);std::filesystem::remove(outboxPath);
 std::vector<std::byte>frame;assert(MakeFrame(1,frame));
 EventOutbox outbox(outboxPath);OutboxEvent item;item.id={501};item.type="integration.message";item.sequence=1;item.destinationPeer="receiver";item.destinationTopic="events";item.payload={std::byte{0x42}};assert(outbox.Append(item));
 // First receiver process commits the event, then exits without an ACK.
 int first[2];assert(::socketpair(AF_UNIX,SOCK_STREAM,0,first)==0);pid_t child=::fork();assert(child>=0);
 if(child==0){::close(first[0]);ChildReceiveAndCommit(first[1],peerPath,false,-1);}
 ::close(first[1]);
 {auto senderStore=std::make_shared<Distributed::PeerStateStore>(senderPath);auto transport=std::make_shared<SocketTransport>(first[0]);Distributed::Node sender(Distributed::Config{},transport,std::make_shared<AllowSecurity>(),senderStore);std::string error;assert(sender.Send("receiver","events",{},frame,error));}
 int status=0;assert(::waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);assert(outbox.Size()==1);
 // Reconnect and restart both sides. The receiver recognizes the duplicate;
 // the sender may redeliver the same sequence after its own restart.
 int second[2],ackPipe[2];assert(::socketpair(AF_UNIX,SOCK_STREAM,0,second)==0);assert(::pipe(ackPipe)==0);child=::fork();assert(child>=0);
 if(child==0){::close(second[0]);::close(ackPipe[0]);ChildReceiveAndCommit(second[1],peerPath,true,ackPipe[1]);}
 ::close(second[1]);::close(ackPipe[1]);
 {auto senderStore=std::make_shared<Distributed::PeerStateStore>(senderPath);auto transport=std::make_shared<SocketTransport>(second[0]);Distributed::Node sender(Distributed::Config{},transport,std::make_shared<AllowSecurity>(),senderStore);std::string error;assert(sender.Send("receiver","events",{},frame,error));}
 assert(outbox.Size()==1); // never delete before a valid ACK arrives
 std::uint32_t ackSize=0;assert(PipeTransfer(ackPipe[0],&ackSize,sizeof(ackSize),false));assert(ackSize<65536);std::vector<std::byte>ackBytes(ackSize);assert(PipeTransfer(ackPipe[0],ackBytes.data(),ackBytes.size(),false));
 Distributed::ProcessingAcknowledgement ack;assert(Distributed::DecodeAcknowledgement(ackBytes,ack));assert(ack.eventId==item.id&&ack.sequence==1&&ack.peerId=="receiver"&&ack.kind==Distributed::AcknowledgementKind::Duplicate);
 assert(outbox.Acknowledge(ack.eventId));assert(outbox.Size()==0);::close(ackPipe[0]);assert(::waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
 // A corrupted frame is rejected by the receiver integrity check.
 int corrupt[2];assert(::socketpair(AF_UNIX,SOCK_STREAM,0,corrupt)==0);child=::fork();assert(child>=0);
 if(child==0){::close(corrupt[0]);auto store=std::make_shared<Distributed::PeerStateStore>(peerPath);Distributed::Node receiver(Distributed::Config{},std::make_shared<SocketTransport>(corrupt[1]),std::make_shared<AllowSecurity>(),store);std::vector<std::byte>payload;std::string error;_exit(receiver.Receive("sender","events",{},payload,error)?30:0);}
 ::close(corrupt[1]);frame.back()^=std::byte{1};assert(Transfer(corrupt[0],frame.data(),frame.size(),true));::close(corrupt[0]);assert(::waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
 // A network partition leaves the durable outbox item intact.
 OutboxEvent partitioned;partitioned.id={502};partitioned.type="integration.message";partitioned.sequence=2;partitioned.destinationPeer="receiver";partitioned.destinationTopic="events";assert(outbox.Append(partitioned));
 int broken[2];assert(::socketpair(AF_UNIX,SOCK_STREAM,0,broken)==0);::close(broken[1]);std::vector<std::byte>nextFrame;assert(MakeFrame(2,nextFrame));
 {auto senderStore=std::make_shared<Distributed::PeerStateStore>(senderPath);Distributed::Node sender(Distributed::Config{},std::make_shared<SocketTransport>(broken[0]),std::make_shared<AllowSecurity>(),senderStore);std::string error;assert(!sender.Send("receiver","events",{},nextFrame,error));}
 assert(outbox.Size()==1);
 std::filesystem::remove(peerPath);std::filesystem::remove(senderPath);std::filesystem::remove(outboxPath);
}
