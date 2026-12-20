#include "GPlatform/Events/Distributed/TcpTransport.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <climits>
#include <cstring>
#include <condition_variable>
#include <stop_token>
#include <limits>
#include <stdexcept>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#else
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif
namespace GPlatform::Events::Distributed { namespace {
#ifdef _WIN32
using Native=SOCKET;constexpr Native Bad=INVALID_SOCKET;
Native ToNative(std::intptr_t s){return static_cast<Native>(s);}std::intptr_t FromNative(Native s){return static_cast<std::intptr_t>(s);}
int LastSocketError(){return WSAGetLastError();}
bool WouldBlock(int e){return e==WSAEWOULDBLOCK||e==WSAEINPROGRESS;}
#else
using Native=int;constexpr Native Bad=-1;
Native ToNative(std::intptr_t s){return static_cast<Native>(s);}std::intptr_t FromNative(Native s){return static_cast<std::intptr_t>(s);}
int LastSocketError(){return errno;}
bool WouldBlock(int e){return e==EINPROGRESS||e==EWOULDBLOCK||e==EAGAIN;}
#endif
std::string SocketError(const char*operation,int code){return std::string(operation)+" failed (socket error "+std::to_string(code)+")";}
bool WaitWritable(Native s,std::chrono::milliseconds timeout){fd_set set;FD_ZERO(&set);FD_SET(s,&set);timeval tv{};tv.tv_sec=static_cast<long>(timeout.count()/1000);tv.tv_usec=static_cast<long>((timeout.count()%1000)*1000);
#ifdef _WIN32
 return select(0,nullptr,&set,nullptr,&tv)>0;
#else
 return select(s+1,nullptr,&set,nullptr,&tv)>0;
#endif
}
bool SetBlocking(Native s,bool blocking){
#ifdef _WIN32
 u_long mode=blocking?0:1;return ioctlsocket(s,FIONBIO,&mode)==0;
#else
 int flags=fcntl(s,F_GETFL,0);if(flags<0)return false;return fcntl(s,F_SETFL,blocking?(flags&~O_NONBLOCK):(flags|O_NONBLOCK))==0;
#endif
}
}
TcpTransport::TcpTransport(TcpTransportConfig c):config_(std::move(c)){
 if(!config_.Valid())throw std::invalid_argument("Invalid TCP transport configuration");
#ifdef _WIN32
 static std::once_flag once;static int startup=0;std::call_once(once,[]{WSADATA data{};startup=WSAStartup(MAKEWORD(2,2),&data);});if(startup!=0)throw std::runtime_error("WSAStartup failed");
#endif
}
TcpTransport::~TcpTransport(){Close();}
void TcpTransport::ShutdownSocket(Socket value)noexcept{if(value==InvalidSocket)return;Native s=ToNative(value);
#ifdef _WIN32
 shutdown(s,SD_BOTH);
#else
 shutdown(s,SHUT_RDWR);
#endif
}
void TcpTransport::CloseSocket(Socket value)noexcept{if(value==InvalidSocket)return;Native s=ToNative(value);
#ifdef _WIN32
 shutdown(s,SD_BOTH);closesocket(s);
#else
 shutdown(s,SHUT_RDWR);::close(s);
#endif
}
bool TcpTransport::BeginOperation()noexcept{
 std::lock_guard lock(lifecycleMutex_);
 if(closed_.load(std::memory_order_acquire))return false;
 ++activeOperations_;
 return true;
}
void TcpTransport::EndOperation()noexcept{
 std::vector<Socket> ready;
 {
  std::lock_guard lock(lifecycleMutex_);
  if(activeOperations_>0)--activeOperations_;
  if(activeOperations_==0){
   lifecycleChanged_.notify_all();
   if(!closed_.load(std::memory_order_acquire))ready.swap(retiredSockets_);
  }
 }
 for(const auto value:ready)CloseSocket(value);
}
void TcpTransport::Retire(Socket expected)noexcept{
 Socket current=expected;
 if(!socket_.compare_exchange_strong(current,InvalidSocket,std::memory_order_acq_rel))return;
 ShutdownSocket(expected);
 std::vector<Socket> ready;
 {
  std::lock_guard lock(lifecycleMutex_);
  retiredSockets_.push_back(expected);
  if(activeOperations_==0&&!closed_.load(std::memory_order_acquire))ready.swap(retiredSockets_);
 }
 for(const auto value:ready)CloseSocket(value);
}
void TcpTransport::Drop(Socket expected)noexcept{Retire(expected);}
void TcpTransport::BeginClose()noexcept{
 closed_.store(true,std::memory_order_release);
 const Socket current=socket_.exchange(InvalidSocket,std::memory_order_acq_rel);
 if(current!=InvalidSocket){
  ShutdownSocket(current);
  std::lock_guard lock(lifecycleMutex_);
  retiredSockets_.push_back(current);
 }
}
void TcpTransport::Close()noexcept{
 BeginClose();
 std::vector<Socket> retired;
 {
  std::unique_lock lock(lifecycleMutex_);
  lifecycleChanged_.wait(lock,[this]{return activeOperations_==0;});
  retired.swap(retiredSockets_);
 }
 for(const auto value:retired)CloseSocket(value);
}
TcpTransport::Socket TcpTransport::EnsureConnected(std::string&error){std::scoped_lock lock(connectMutex_);if(closed_.load(std::memory_order_acquire)){error="TCP transport is closed";return InvalidSocket;}auto current=socket_.load(std::memory_order_acquire);if(current!=InvalidSocket)return current;
 addrinfo hints{};hints.ai_family=AF_UNSPEC;hints.ai_socktype=SOCK_STREAM;hints.ai_protocol=IPPROTO_TCP;addrinfo*addresses=nullptr;const auto service=std::to_string(config_.port);int resolved=getaddrinfo(config_.host.c_str(),service.c_str(),&hints,&addresses);if(resolved!=0){
#ifdef _WIN32
 error="getaddrinfo failed (Winsock error "+std::to_string(resolved)+")";
#else
 error=std::string("getaddrinfo failed: ")+gai_strerror(resolved);
#endif
 return InvalidSocket;}
 Native connected=Bad;for(auto*address=addresses;address;address=address->ai_next){Native candidate=::socket(address->ai_family,address->ai_socktype,address->ai_protocol);if(candidate==Bad)continue;if(!SetBlocking(candidate,false)){
#ifdef _WIN32
 closesocket(candidate);
#else
 ::close(candidate);
#endif
 continue;}
 int rc=::connect(candidate,address->ai_addr,static_cast<int>(address->ai_addrlen));if(rc!=0){const int code=LastSocketError();if(!WouldBlock(code)||!WaitWritable(candidate,config_.ioTimeout)){
#ifdef _WIN32
 closesocket(candidate);
#else
 ::close(candidate);
#endif
 continue;}int socketStatus=0;
#ifdef _WIN32
 int statusLength=sizeof(socketStatus);
#else
 socklen_t statusLength=sizeof(socketStatus);
#endif
 if(getsockopt(candidate,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&socketStatus),&statusLength)!=0||socketStatus!=0){
#ifdef _WIN32
 closesocket(candidate);
#else
 ::close(candidate);
#endif
 continue;}}
 if(!SetBlocking(candidate,true)){
#ifdef _WIN32
 closesocket(candidate);
#else
 ::close(candidate);
#endif
 continue;}
 const auto timeoutMs=static_cast<long>(std::min<std::int64_t>(config_.ioTimeout.count(),std::numeric_limits<long>::max()));
#ifdef _WIN32
 DWORD timeout=static_cast<DWORD>(std::min<long>(timeoutMs,MAXDWORD));setsockopt(candidate,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<const char*>(&timeout),sizeof(timeout));setsockopt(candidate,SOL_SOCKET,SO_SNDTIMEO,reinterpret_cast<const char*>(&timeout),sizeof(timeout));
#else
 timeval timeout{};timeout.tv_sec=timeoutMs/1000;timeout.tv_usec=(timeoutMs%1000)*1000;setsockopt(candidate,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));setsockopt(candidate,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
#endif
 if(config_.keepAlive){
  int yes=1;
#ifdef _WIN32
  if(setsockopt(candidate,SOL_SOCKET,SO_KEEPALIVE,reinterpret_cast<const char*>(&yes),sizeof(yes))==0){
   tcp_keepalive keepalive{};keepalive.onoff=1;
   keepalive.keepalivetime=static_cast<ULONG>(std::min<std::uint64_t>(static_cast<std::uint64_t>(config_.keepAliveIdleSeconds)*1000u,MAXDWORD));
   keepalive.keepaliveinterval=static_cast<ULONG>(std::min<std::uint64_t>(static_cast<std::uint64_t>(config_.keepAliveIntervalSeconds)*1000u,MAXDWORD));
   DWORD returned=0;(void)WSAIoctl(candidate,SIO_KEEPALIVE_VALS,&keepalive,sizeof(keepalive),nullptr,0,&returned,nullptr,nullptr);
  }
#else
  if(setsockopt(candidate,SOL_SOCKET,SO_KEEPALIVE,&yes,sizeof(yes))==0){
#ifdef TCP_KEEPIDLE
   const int idle=static_cast<int>(config_.keepAliveIdleSeconds);(void)setsockopt(candidate,IPPROTO_TCP,TCP_KEEPIDLE,&idle,sizeof(idle));
#endif
#ifdef TCP_KEEPINTVL
   const int interval=static_cast<int>(config_.keepAliveIntervalSeconds);(void)setsockopt(candidate,IPPROTO_TCP,TCP_KEEPINTVL,&interval,sizeof(interval));
#endif
#ifdef TCP_KEEPCNT
   const int probes=static_cast<int>(config_.keepAliveProbeCount);(void)setsockopt(candidate,IPPROTO_TCP,TCP_KEEPCNT,&probes,sizeof(probes));
#endif
  }
#endif
 }
 if(config_.noDelay){int yes=1;
#ifdef _WIN32
  (void)setsockopt(candidate,IPPROTO_TCP,TCP_NODELAY,reinterpret_cast<const char*>(&yes),sizeof(yes));
#else
  (void)setsockopt(candidate,IPPROTO_TCP,TCP_NODELAY,&yes,sizeof(yes));
#endif
 }
 connected=candidate;break;}
 freeaddrinfo(addresses);if(connected==Bad){error="Unable to connect to "+config_.host+":"+service;return InvalidSocket;}const auto result=FromNative(connected);if(closed_.load(std::memory_order_acquire)){CloseSocket(result);error="TCP transport was cancelled while connecting";return InvalidSocket;}Socket expected=InvalidSocket;if(!socket_.compare_exchange_strong(expected,result,std::memory_order_acq_rel)){CloseSocket(result);if(expected!=InvalidSocket)return expected;error="TCP transport was cancelled while publishing the connection";return InvalidSocket;}if(closed_.load(std::memory_order_acquire)){Drop(result);error="TCP transport was cancelled while connecting";return InvalidSocket;}return result;
}
bool TcpTransport::SendAll(Socket socket,const std::byte*data,std::size_t size,std::string&error){Native s=ToNative(socket);std::size_t offset=0;while(offset<size){
#ifdef _WIN32
 int n=send(s,reinterpret_cast<const char*>(data+offset),static_cast<int>(std::min<std::size_t>(size-offset,INT_MAX)),0);
#else
 int n=static_cast<int>(send(s,data+offset,size-offset,
#ifdef MSG_NOSIGNAL
 MSG_NOSIGNAL
#else
 0
#endif
 ));
#endif
 if(n<=0){error=SocketError("send",LastSocketError());return false;}offset+=static_cast<std::size_t>(n);}return true;}
bool TcpTransport::ReceiveAll(Socket socket,std::byte*data,std::size_t size,std::string&error){Native s=ToNative(socket);std::size_t offset=0;while(offset<size){
#ifdef _WIN32
 int n=recv(s,reinterpret_cast<char*>(data+offset),static_cast<int>(std::min<std::size_t>(size-offset,INT_MAX)),0);
#else
 int n=static_cast<int>(recv(s,data+offset,size-offset,0));
#endif
 if(n<=0){error=SocketError("recv",LastSocketError());return false;}offset+=static_cast<std::size_t>(n);}return true;}
bool TcpTransport::Send(std::span<const std::byte>frame,std::string&error){OperationGuard operation(*this);if(!operation){error="TCP transport is closed";return false;}if(frame.empty()||frame.size()>config_.maxFrameBytes||frame.size()>std::numeric_limits<std::uint32_t>::max()){error="TCP frame is empty or exceeds configured bounds";return false;}std::scoped_lock serial(sendMutex_);std::array<std::byte,4>header{static_cast<std::byte>((frame.size()>>24)&255),static_cast<std::byte>((frame.size()>>16)&255),static_cast<std::byte>((frame.size()>>8)&255),static_cast<std::byte>(frame.size()&255)};
 for(int attempt=0;attempt<2;++attempt){auto s=EnsureConnected(error);if(s==InvalidSocket)return false;if(SendAll(s,header.data(),header.size(),error)&&SendAll(s,frame.data(),frame.size(),error))return true;Drop(s);}return false;}
bool TcpTransport::Receive(std::vector<std::byte>&frame,std::string&error){OperationGuard operation(*this);if(!operation){error="TCP transport is closed";return false;}std::scoped_lock serial(receiveMutex_);for(int attempt=0;attempt<2;++attempt){auto s=EnsureConnected(error);if(s==InvalidSocket)return false;std::array<std::byte,4>header{};if(!ReceiveAll(s,header.data(),header.size(),error)){Drop(s);continue;}const auto size=(static_cast<std::uint32_t>(std::to_integer<unsigned char>(header[0]))<<24)|(static_cast<std::uint32_t>(std::to_integer<unsigned char>(header[1]))<<16)|(static_cast<std::uint32_t>(std::to_integer<unsigned char>(header[2]))<<8)|static_cast<std::uint32_t>(std::to_integer<unsigned char>(header[3]));if(size==0||size>config_.maxFrameBytes){error="Inbound TCP frame length exceeds configured bounds";Drop(s);return false;}frame.resize(size);if(ReceiveAll(s,frame.data(),frame.size(),error))return true;frame.clear();Drop(s);}return false;}

bool TcpTransport::Send(std::span<const std::byte>frame,std::string&error,std::stop_token stop,std::chrono::steady_clock::time_point deadline){
 if(stop.stop_requested()||std::chrono::steady_clock::now()>=deadline){error="TCP send cancelled or deadline expired";return false;}
 std::stop_callback cancellation(stop,[this]{BeginClose();});
 std::mutex timerMutex;std::condition_variable_any timerChanged;
 std::jthread deadlineCloser([this,deadline,&timerMutex,&timerChanged](std::stop_token timerStop){
  std::unique_lock lock(timerMutex);
  const bool interrupted=timerChanged.wait_until(lock,timerStop,deadline,[]{return false;});
  (void)interrupted;
  if(!timerStop.stop_requested())BeginClose();
 });
 const bool sent=Send(frame,error);
 deadlineCloser.request_stop();timerChanged.notify_all();
 if(stop.stop_requested()||std::chrono::steady_clock::now()>deadline){if(error.empty())error="TCP send cancelled or exceeded its deadline";return false;}
 return sent;
}
}
