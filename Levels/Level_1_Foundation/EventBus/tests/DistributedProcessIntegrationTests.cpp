#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <GPlatform/Events/Distributed/DistributedEventNode.hpp>
#include <GPlatform/Events/Distributed/DistributedEventAcknowledgement.hpp>
#include <GPlatform/Events/EventOutbox.hpp>
#include <array>
#include <cassert>
#include <climits>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace GPlatform::Events;
namespace {
class WinsockRuntime {
public:
    WinsockRuntime() { WSADATA data{}; valid_ = ::WSAStartup(MAKEWORD(2, 2), &data) == 0; }
    ~WinsockRuntime() { if (valid_) ::WSACleanup(); }
    bool Valid() const noexcept { return valid_; }
private:
    bool valid_ = false;
};

bool Transfer(SOCKET socket, void* data, std::size_t size, bool sendMode) {
    auto* bytes = static_cast<char*>(data);
    std::size_t completed = 0;
    while (completed < size) {
        const int amount = static_cast<int>((size - completed) > static_cast<std::size_t>(INT_MAX)
            ? INT_MAX : size - completed);
        const int result = sendMode
            ? ::send(socket, bytes + completed, amount, 0)
            : ::recv(socket, bytes + completed, amount, 0);
        if (result <= 0) return false;
        completed += static_cast<std::size_t>(result);
    }
    return true;
}

class SocketTransport final : public Distributed::Transport {
public:
    explicit SocketTransport(SOCKET socket) : socket_(socket) {}
    ~SocketTransport() override { Close(); }

    bool Send(std::span<const std::byte> frame, std::string& error) override {
        if (socket_ == INVALID_SOCKET ||
            !Transfer(socket_, const_cast<std::byte*>(frame.data()), frame.size(), true)) {
            error = "loopback TCP send failed";
            return false;
        }
        return true;
    }

    bool Receive(std::vector<std::byte>& frame, std::string& error) override {
        std::array<std::byte, 24> header{};
        if (socket_ == INVALID_SOCKET || !Transfer(socket_, header.data(), header.size(), false)) {
            error = "loopback TCP header read failed";
            return false;
        }
        std::uint32_t payloadSize = 0;
        for (unsigned i = 0; i < 4; ++i) {
            payloadSize |= static_cast<std::uint32_t>(
                std::to_integer<unsigned char>(header[8 + i])) << (8 * i);
        }
        if (payloadSize > 1024 * 1024) {
            error = "oversized frame";
            return false;
        }
        frame.assign(header.begin(), header.end());
        const auto offset = frame.size();
        frame.resize(offset + payloadSize);
        if (payloadSize && !Transfer(socket_, frame.data() + offset, payloadSize, false)) {
            error = "loopback TCP payload read failed";
            return false;
        }
        return true;
    }

    void Close() noexcept override {
        if (socket_ != INVALID_SOCKET) {
            ::shutdown(socket_, SD_BOTH);
            ::closesocket(socket_);
            socket_ = INVALID_SOCKET;
        }
    }
private:
    SOCKET socket_ = INVALID_SOCKET;
};

class AllowSecurity final : public Distributed::SecurityProvider {
public:
    bool Authenticate(std::string_view, std::span<const std::byte>) override { return true; }
    bool Authorize(std::string_view, std::string_view) override { return true; }
    bool ProtectFrame(std::string_view, std::string_view, std::span<const std::byte>,
        std::span<const std::byte> frame, std::vector<std::byte>& output, std::string&) override {
        output.assign(frame.begin(), frame.end());
        return true;
    }
    bool VerifyFrame(std::string_view, std::string_view, std::span<const std::byte>,
        std::span<const std::byte>, std::string&) override { return true; }
};

bool MakeFrame(std::uint64_t sequence, std::vector<std::byte>& frame) {
    Distributed::FrameHeader header;
    header.sequence = sequence;
    header.flags = 2;
    return Distributed::EncodeFrame(header, std::vector<std::byte>{std::byte{0x42}}, frame, 1024);
}

SOCKET CreateListener(std::uint16_t& port) {
    SOCKET listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET) return INVALID_SOCKET;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (::bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR ||
        ::listen(listener, 1) == SOCKET_ERROR) {
        ::closesocket(listener);
        return INVALID_SOCKET;
    }
    int length = sizeof(address);
    if (::getsockname(listener, reinterpret_cast<sockaddr*>(&address), &length) == SOCKET_ERROR) {
        ::closesocket(listener);
        return INVALID_SOCKET;
    }
    port = ntohs(address.sin_port);
    return listener;
}

bool LaunchChild(const std::wstring& mode, std::uint16_t port,
    const std::filesystem::path& peerPath, PROCESS_INFORMATION& process) {
    std::array<wchar_t, 32768> executable{};
    const DWORD length = ::GetModuleFileNameW(nullptr, executable.data(),
        static_cast<DWORD>(executable.size()));
    if (length == 0 || length >= executable.size()) return false;

    std::wstring command = L"\"" + std::wstring(executable.data(), length) + L"\" --child " +
        mode + L" " + std::to_wstring(port) + L" \"" + peerPath.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    process = {};
    return ::CreateProcessW(executable.data(), command.data(), nullptr, nullptr, FALSE,
        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process) != FALSE;
}

SOCKET AcceptChild(SOCKET listener) {
    SOCKET connection = ::accept(listener, nullptr, nullptr);
    ::closesocket(listener);
    return connection;
}

bool WaitChild(PROCESS_INFORMATION& process) {
    const DWORD wait = ::WaitForSingleObject(process.hProcess, 15000);
    DWORD exitCode = STILL_ACTIVE;
    const bool queried = wait == WAIT_OBJECT_0 &&
        ::GetExitCodeProcess(process.hProcess, &exitCode) != FALSE;
    ::CloseHandle(process.hThread);
    ::CloseHandle(process.hProcess);
    return queried && exitCode == 0;
}

int RunChild(const std::wstring& mode, std::uint16_t port,
    const std::filesystem::path& peerPath) {
    SOCKET connection = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (connection == INVALID_SOCKET) return 40;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    if (::connect(connection, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR) {
        ::closesocket(connection);
        return 41;
    }

    auto store = std::make_shared<Distributed::PeerStateStore>(peerPath);
    auto transport = std::make_shared<SocketTransport>(connection);
    Distributed::Node node(Distributed::Config{}, transport,
        std::make_shared<AllowSecurity>(), store);
    std::vector<std::byte> payload;
    std::string error;
    Distributed::FrameHeader header;
    const bool received = node.Receive("sender", "events", {}, payload, error, &header);

    if (mode == L"corrupt") return received ? 42 : 0;
    if (!received || header.sequence != 1) return 43;

    const auto decision = store->Inspect("sender", "partition", "consumer", EventId{501}, 1);
    const bool duplicate = mode == L"duplicate";
    if (duplicate) {
        if (decision != Distributed::PeerEventDecision::Duplicate) return 44;
        Distributed::ProcessingAcknowledgement ack{
            EventId{501}, 1, "receiver", "partition", "consumer",
            Distributed::AcknowledgementKind::Duplicate};
        std::vector<std::byte> encoded;
        if (!Distributed::EncodeAcknowledgement(ack, encoded)) return 45;
        std::uint32_t size = static_cast<std::uint32_t>(encoded.size());
        if (!Transfer(connection, &size, sizeof(size), true)) return 46;
        if (!Transfer(connection, encoded.data(), encoded.size(), true)) return 47;
    } else {
        if (decision != Distributed::PeerEventDecision::New) return 48;
        if (!node.CommitProcessedFrame("sender", "events", "partition", "consumer",
            EventId{501}, 1)) return 49;
    }
    return 0;
}

bool SendFromParent(SOCKET connection, const std::filesystem::path& senderPath,
    const std::vector<std::byte>& frame, std::shared_ptr<SocketTransport>& transport) {
    auto store = std::make_shared<Distributed::PeerStateStore>(senderPath);
    transport = std::make_shared<SocketTransport>(connection);
    Distributed::Node sender(Distributed::Config{}, transport,
        std::make_shared<AllowSecurity>(), store);
    std::string error;
    return sender.Send("receiver", "events", {}, frame, error);
}
}

int wmain(int argc, wchar_t** argv) {
    WinsockRuntime winsock;
    if (!winsock.Valid()) return 1;
    if (argc == 5 && std::wstring_view(argv[1]) == L"--child") {
        const auto port = static_cast<std::uint16_t>(std::stoul(argv[3]));
        return RunChild(argv[2], port, std::filesystem::path(argv[4]));
    }

    const auto root = std::filesystem::temp_directory_path();
    const auto peerPath = root / L"gplatform-process-peer.journal";
    const auto senderPath = root / L"gplatform-process-sender.journal";
    const auto outboxPath = root / L"gplatform-process-outbox.journal";
    std::filesystem::remove(peerPath);
    std::filesystem::remove(senderPath);
    std::filesystem::remove(outboxPath);

    std::vector<std::byte> frame;
    assert(MakeFrame(1, frame));
    EventOutbox outbox(outboxPath);
    OutboxEvent item;
    item.id = {501};
    item.type = "integration.message";
    item.sequence = 1;
    item.destinationPeer = "receiver";
    item.destinationTopic = "events";
    item.payload = {std::byte{0x42}};
    assert(outbox.Append(item));

    // A separate Windows process commits the event and exits before acknowledging it.
    std::uint16_t port = 0;
    SOCKET listener = CreateListener(port);
    assert(listener != INVALID_SOCKET);
    PROCESS_INFORMATION child{};
    assert(LaunchChild(L"first", port, peerPath, child));
    SOCKET connection = AcceptChild(listener);
    assert(connection != INVALID_SOCKET);
    std::shared_ptr<SocketTransport> firstTransport;
    assert(SendFromParent(connection, senderPath, frame, firstTransport));
    firstTransport->Close();
    assert(WaitChild(child));
    assert(outbox.Size() == 1);

    // Restart the receiver process. It must classify the redelivery as a duplicate
    // and return an ACK before the durable sender outbox can discard its item.
    listener = CreateListener(port);
    assert(listener != INVALID_SOCKET);
    assert(LaunchChild(L"duplicate", port, peerPath, child));
    connection = AcceptChild(listener);
    assert(connection != INVALID_SOCKET);
    std::shared_ptr<SocketTransport> secondTransport;
    assert(SendFromParent(connection, senderPath, frame, secondTransport));
    std::uint32_t ackSize = 0;
    assert(Transfer(connection, &ackSize, sizeof(ackSize), false));
    assert(ackSize > 0 && ackSize < 65536);
    std::vector<std::byte> ackBytes(ackSize);
    assert(Transfer(connection, ackBytes.data(), ackBytes.size(), false));
    Distributed::ProcessingAcknowledgement ack;
    assert(Distributed::DecodeAcknowledgement(ackBytes, ack));
    assert(ack.eventId == item.id && ack.sequence == 1 && ack.peerId == "receiver" &&
        ack.kind == Distributed::AcknowledgementKind::Duplicate);
    assert(outbox.Acknowledge(ack.eventId));
    assert(outbox.Size() == 0);
    secondTransport->Close();
    assert(WaitChild(child));

    // A corrupted frame must be rejected by a receiver in another process.
    frame.back() ^= std::byte{1};
    listener = CreateListener(port);
    assert(listener != INVALID_SOCKET);
    assert(LaunchChild(L"corrupt", port, peerPath, child));
    connection = AcceptChild(listener);
    assert(connection != INVALID_SOCKET);
    assert(Transfer(connection, frame.data(), frame.size(), true));
    ::shutdown(connection, SD_BOTH);
    ::closesocket(connection);
    assert(WaitChild(child));

    // A disconnected transport must leave the durable outbox entry untouched.
    OutboxEvent partitioned;
    partitioned.id = {502};
    partitioned.type = "integration.message";
    partitioned.sequence = 2;
    partitioned.destinationPeer = "receiver";
    partitioned.destinationTopic = "events";
    assert(outbox.Append(partitioned));
    std::vector<std::byte> nextFrame;
    assert(MakeFrame(2, nextFrame));
    {
        auto store = std::make_shared<Distributed::PeerStateStore>(senderPath);
        auto transport = std::make_shared<SocketTransport>(INVALID_SOCKET);
        Distributed::Node sender(Distributed::Config{}, transport,
            std::make_shared<AllowSecurity>(), store);
        std::string error;
        assert(!sender.Send("receiver", "events", {}, nextFrame, error));
    }
    assert(outbox.Size() == 1);

    std::filesystem::remove(peerPath);
    std::filesystem::remove(senderPath);
    std::filesystem::remove(outboxPath);
    return 0;
}
#else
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
 else{if(decision!=Distributed::PeerEventDecision::New)_exit(22);if(!node.CommitProcessedFrame("sender","events","partition","consumer",EventId{501},1))_exit(23);}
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

#endif
