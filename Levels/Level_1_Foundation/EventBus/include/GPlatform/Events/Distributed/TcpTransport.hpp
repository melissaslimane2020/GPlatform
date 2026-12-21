#pragma once

// Outbound-only TCP client transport.
//
// TcpTransport resolves and connects to config.host:config.port. It does not
// bind a local endpoint, listen, accept inbound sockets, or own server-side
// sessions. Inbound deployments must use a separately hosted TCP ingress
// service that creates one Transport instance per accepted socket and hands
// that session to Distributed::Node::Receive. The ingress must authenticate
// and authorize each session/frame with the configured SecurityProvider
// before exposing decoded events to application code. See
// DISTRIBUTED_TRANSPORT.md for the supported topology and ingress contract.
#include "DistributedEventTransport.hpp"
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <condition_variable>
#include <vector>
#include <string>
#include <stop_token>
namespace GPlatform::Events::Distributed {
struct TcpTransportConfig {
 std::string host; std::uint16_t port=0; std::size_t maxFrameBytes=16u*1024u*1024u;
 std::chrono::milliseconds ioTimeout{3000}; bool keepAlive=true,noDelay=true;
 std::uint32_t keepAliveIdleSeconds=30,keepAliveIntervalSeconds=10,keepAliveProbeCount=3;
 bool Valid()const noexcept{return !host.empty()&&port!=0&&maxFrameBytes>0&&maxFrameBytes<=64u*1024u*1024u&&ioTimeout.count()>0&&keepAliveIdleSeconds>0&&keepAliveIdleSeconds<=86400&&keepAliveIntervalSeconds>0&&keepAliveIntervalSeconds<=3600&&keepAliveProbeCount>0&&keepAliveProbeCount<=255;}
};
class TcpTransport final:public Transport {
public:
 explicit TcpTransport(TcpTransportConfig);
 ~TcpTransport()override;
 TcpTransport(const TcpTransport&)=delete;TcpTransport&operator=(const TcpTransport&)=delete;
 bool Send(std::span<const std::byte>,std::string&)override;
 bool Send(std::span<const std::byte>,std::string&,std::stop_token,std::chrono::steady_clock::time_point)override;
 bool Receive(std::vector<std::byte>&,std::string&)override;
 void Close()noexcept override;
private:
 using Socket=std::intptr_t; static constexpr Socket InvalidSocket=static_cast<Socket>(-1);
 class OperationGuard {
 public:
  explicit OperationGuard(TcpTransport& owner) noexcept : owner_(&owner), active_(owner.BeginOperation()) {}
  ~OperationGuard(){if(active_)owner_->EndOperation();}
  explicit operator bool()const noexcept{return active_;}
  OperationGuard(const OperationGuard&)=delete;OperationGuard&operator=(const OperationGuard&)=delete;
 private: TcpTransport* owner_; bool active_;
 };
 bool BeginOperation()noexcept; void EndOperation()noexcept; void BeginClose()noexcept;
 void Retire(Socket)noexcept;
 Socket EnsureConnected(std::string&); void Drop(Socket)noexcept; static void ShutdownSocket(Socket)noexcept; static void CloseSocket(Socket)noexcept;
 bool SendAll(Socket,const std::byte*,std::size_t,std::string&); bool ReceiveAll(Socket,std::byte*,std::size_t,std::string&);
 TcpTransportConfig config_;std::atomic<Socket>socket_{InvalidSocket};std::atomic_bool closed_{false};
 std::mutex connectMutex_,sendMutex_,receiveMutex_;
 std::mutex lifecycleMutex_; std::condition_variable lifecycleChanged_; std::size_t activeOperations_=0; std::vector<Socket> retiredSockets_;
};
}
