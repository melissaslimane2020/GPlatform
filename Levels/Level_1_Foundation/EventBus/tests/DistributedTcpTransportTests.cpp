#include <GPlatform/Events/Distributed/TcpTransport.hpp>
#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <thread>
#include <future>
#include <vector>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using namespace GPlatform::Events::Distributed;
namespace {
bool ReceiveExact(int socket,char*data,std::size_t size){std::size_t offset=0;while(offset<size){const auto n=recv(socket,data+offset,size-offset,0);if(n<=0)return false;offset+=static_cast<std::size_t>(n);}return true;}
bool SendExact(int socket,const char*data,std::size_t size){std::size_t offset=0;while(offset<size){const auto n=send(socket,data+offset,size-offset,0);if(n<=0)return false;offset+=static_cast<std::size_t>(n);}return true;}
}
int main(){
 const int listener=socket(AF_INET,SOCK_STREAM,0);assert(listener>=0);int reuse=1;setsockopt(listener,SOL_SOCKET,SO_REUSEADDR,&reuse,sizeof(reuse));
 sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);address.sin_port=0;
 assert(bind(listener,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0);socklen_t addressSize=sizeof(address);assert(getsockname(listener,reinterpret_cast<sockaddr*>(&address),&addressSize)==0);assert(listen(listener,2)==0);
 std::thread server([&]{
  for(int connection=0;connection<2;++connection){
   const int client=accept(listener,nullptr,nullptr);assert(client>=0);std::array<unsigned char,4>prefix{};
   assert(ReceiveExact(client,reinterpret_cast<char*>(prefix.data()),prefix.size()));
   const std::uint32_t length=(static_cast<std::uint32_t>(prefix[0])<<24)|(static_cast<std::uint32_t>(prefix[1])<<16)|(static_cast<std::uint32_t>(prefix[2])<<8)|prefix[3];assert(length==3);
   std::array<char,3>payload{};assert(ReceiveExact(client,payload.data(),payload.size()));
   assert(SendExact(client,reinterpret_cast<const char*>(prefix.data()),prefix.size()));assert(SendExact(client,payload.data(),payload.size()));
   linger reset{1,0};setsockopt(client,SOL_SOCKET,SO_LINGER,&reset,sizeof(reset));close(client);
  }
 });
 TcpTransportConfig config;config.host="127.0.0.1";config.port=ntohs(address.sin_port);config.ioTimeout=std::chrono::seconds(2);config.keepAliveIdleSeconds=2;config.keepAliveIntervalSeconds=1;
 TcpTransport transport(config);const std::array<std::byte,3>payload{std::byte{1},std::byte{2},std::byte{3}};std::string error;
 for(int i=0;i<2;++i){assert(transport.Send(payload,error));std::vector<std::byte>received;assert(transport.Receive(received,error));assert(received.size()==payload.size()&&received[0]==payload[0]&&received[2]==payload[2]);}
 transport.Close();server.join();close(listener);
 // A peer that accepts but never reads must not pin a cancellable TCP send
 // beyond the supplied absolute deadline.
 const int stalledListener=socket(AF_INET,SOCK_STREAM,0);assert(stalledListener>=0);
 int smallReceiveBuffer=1024;setsockopt(stalledListener,SOL_SOCKET,SO_RCVBUF,&smallReceiveBuffer,sizeof(smallReceiveBuffer));
 int stalledReuse=1;setsockopt(stalledListener,SOL_SOCKET,SO_REUSEADDR,&stalledReuse,sizeof(stalledReuse));
 sockaddr_in stalledAddress{};stalledAddress.sin_family=AF_INET;stalledAddress.sin_addr.s_addr=htonl(INADDR_LOOPBACK);stalledAddress.sin_port=0;
 assert(bind(stalledListener,reinterpret_cast<sockaddr*>(&stalledAddress),sizeof(stalledAddress))==0);
 socklen_t stalledAddressSize=sizeof(stalledAddress);assert(getsockname(stalledListener,reinterpret_cast<sockaddr*>(&stalledAddress),&stalledAddressSize)==0);assert(listen(stalledListener,1)==0);
 std::promise<void>acceptedPromise;auto accepted=acceptedPromise.get_future();
 std::thread stalledServer([&]{const int client=accept(stalledListener,nullptr,nullptr);assert(client>=0);acceptedPromise.set_value();std::this_thread::sleep_for(std::chrono::seconds(1));shutdown(client,SHUT_RDWR);close(client);});
 TcpTransportConfig stalledConfig;stalledConfig.host="127.0.0.1";stalledConfig.port=ntohs(stalledAddress.sin_port);stalledConfig.maxFrameBytes=32u*1024u*1024u;stalledConfig.ioTimeout=std::chrono::seconds(5);stalledConfig.keepAlive=false;
 TcpTransport stalledTransport(stalledConfig);std::vector<std::byte>largeFrame(24u*1024u*1024u,std::byte{0x5a});std::string stalledError;bool stalledSent=true;
 const auto sendStarted=std::chrono::steady_clock::now();const auto sendDeadline=sendStarted+std::chrono::milliseconds(250);
 std::thread stalledSender([&]{stalledSent=stalledTransport.Send(largeFrame,stalledError,std::stop_token{},sendDeadline);});
 assert(accepted.wait_for(std::chrono::seconds(2))==std::future_status::ready);stalledSender.join();
 assert(!stalledSent&&std::chrono::steady_clock::now()-sendStarted<std::chrono::seconds(2));
 stalledServer.join();stalledTransport.Close();close(stalledListener);


 // Close must shutdown a socket to wake concurrent blocked send/receive,
 // but defer the native close until both operations have released their guards.
 const int closeListener=socket(AF_INET,SOCK_STREAM,0);assert(closeListener>=0);
 sockaddr_in closeAddress{};closeAddress.sin_family=AF_INET;closeAddress.sin_addr.s_addr=htonl(INADDR_LOOPBACK);closeAddress.sin_port=0;
 assert(bind(closeListener,reinterpret_cast<sockaddr*>(&closeAddress),sizeof(closeAddress))==0);
 socklen_t closeAddressSize=sizeof(closeAddress);assert(getsockname(closeListener,reinterpret_cast<sockaddr*>(&closeAddress),&closeAddressSize)==0);assert(listen(closeListener,1)==0);
 std::promise<void>closeAcceptedPromise;auto closeAccepted=closeAcceptedPromise.get_future();
 std::thread closeServer([&]{const int client=accept(closeListener,nullptr,nullptr);assert(client>=0);closeAcceptedPromise.set_value();std::this_thread::sleep_for(std::chrono::milliseconds(400));shutdown(client,SHUT_RDWR);close(client);});
 TcpTransportConfig closeConfig;closeConfig.host="127.0.0.1";closeConfig.port=ntohs(closeAddress.sin_port);closeConfig.maxFrameBytes=32u*1024u*1024u;closeConfig.ioTimeout=std::chrono::seconds(5);closeConfig.keepAlive=false;
 TcpTransport closingTransport(closeConfig);std::vector<std::byte>closeFrame(24u*1024u*1024u,std::byte{0x33});std::string closeSendError,closeReceiveError;bool closeSendResult=true,closeReceiveResult=true;
 std::thread closeSender([&]{closeSendResult=closingTransport.Send(closeFrame,closeSendError);});
 std::thread closeReceiver([&]{std::vector<std::byte>inbound;closeReceiveResult=closingTransport.Receive(inbound,closeReceiveError);});
 assert(closeAccepted.wait_for(std::chrono::seconds(2))==std::future_status::ready);
 const auto closeStarted=std::chrono::steady_clock::now();closingTransport.Close();
 closeSender.join();closeReceiver.join();
 assert(!closeSendResult&&!closeReceiveResult);
 assert(std::chrono::steady_clock::now()-closeStarted<std::chrono::seconds(2));
 std::string afterCloseError;assert(!closingTransport.Send(payload,afterCloseError));
 closeServer.join();close(closeListener);
 // Fault injection: peer sends a valid length prefix and a truncated payload,
 // then remains open. Receive must be interruptible by Close rather than waiting
 // for the socket I/O timeout. Repeat to exercise the close/read interleaving.
 for(int repetition=0;repetition<8;++repetition){
  const int partialListener=socket(AF_INET,SOCK_STREAM,0);assert(partialListener>=0);
  int partialReuse=1;setsockopt(partialListener,SOL_SOCKET,SO_REUSEADDR,&partialReuse,sizeof(partialReuse));
  sockaddr_in partialAddress{};partialAddress.sin_family=AF_INET;partialAddress.sin_addr.s_addr=htonl(INADDR_LOOPBACK);partialAddress.sin_port=0;
  assert(bind(partialListener,reinterpret_cast<sockaddr*>(&partialAddress),sizeof(partialAddress))==0);
  socklen_t partialAddressSize=sizeof(partialAddress);assert(getsockname(partialListener,reinterpret_cast<sockaddr*>(&partialAddress),&partialAddressSize)==0);
  assert(listen(partialListener,1)==0);
  std::promise<void> partialSentPromise,releasePeerPromise;
  auto partialSent=partialSentPromise.get_future();
  auto releasePeer=releasePeerPromise.get_future();
  std::thread partialServer([&]{
   const int client=accept(partialListener,nullptr,nullptr);assert(client>=0);
   const std::array<char,4> prefix{0,0,0,static_cast<char>(64)};
   const char firstPayloadByte='x';
   assert(SendExact(client,prefix.data(),prefix.size()));
   assert(SendExact(client,&firstPayloadByte,1));
   partialSentPromise.set_value();
   releasePeer.wait();
   shutdown(client,SHUT_RDWR);close(client);
  });
  TcpTransportConfig partialConfig;partialConfig.host="127.0.0.1";partialConfig.port=ntohs(partialAddress.sin_port);
  partialConfig.ioTimeout=std::chrono::seconds(5);partialConfig.keepAlive=false;
  TcpTransport partialTransport(partialConfig);
  std::promise<void> receiveStartedPromise;auto receiveStarted=receiveStartedPromise.get_future();
  bool partialReceiveResult=true;std::string partialReceiveError;
  std::thread partialReceiver([&]{
   receiveStartedPromise.set_value();
   std::vector<std::byte> frame;
   partialReceiveResult=partialTransport.Receive(frame,partialReceiveError);
  });
  assert(receiveStarted.wait_for(std::chrono::seconds(2))==std::future_status::ready);
  assert(partialSent.wait_for(std::chrono::seconds(2))==std::future_status::ready);
  const auto closeStarted=std::chrono::steady_clock::now();
  std::promise<void> closeFinishedPromise;auto closeFinished=closeFinishedPromise.get_future();
  std::thread closer([&]{partialTransport.Close();closeFinishedPromise.set_value();});
  assert(closeFinished.wait_for(std::chrono::seconds(2))==std::future_status::ready);
  closer.join();
  partialReceiver.join();
  assert(!partialReceiveResult);
  assert(std::chrono::steady_clock::now()-closeStarted<std::chrono::seconds(2));
  releasePeerPromise.set_value();
  partialServer.join();
  close(partialListener);
 }

}
