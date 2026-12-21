#pragma once
#include "EventOutbox.hpp"
#include "EventMetrics.hpp"
#include "EventRetryPolicy.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <thread>
namespace GPlatform::Events {
struct DistributedOutboxRetrySnapshot { std::uint64_t attempts=0,sent=0,sendFailures=0,exhausted=0,quarantined=0,storageFailures=0; bool running=false,stopping=false,storageHealthy=true,transportHealthy=true; EventLatencyHistogramSnapshot retryLatency{},storageLatency{}; };
class DistributedOutboxRetryWorker final:public std::enable_shared_from_this<DistributedOutboxRetryWorker> {
public:
 using Sender=std::function<bool(const OutboxEvent&,std::string&,std::stop_token,std::chrono::steady_clock::time_point)>;
 using LegacySender=std::function<bool(const OutboxEvent&,std::string&)>;
 using Exhausted=std::function<bool(const OutboxEvent&,std::string&)>;
 [[deprecated("Use the shared-ownership constructor")]] DistributedOutboxRetryWorker(EventOutbox&,Sender,EventRetryPolicy={},std::chrono::milliseconds ackTimeout=std::chrono::seconds(3),Exhausted={},std::chrono::milliseconds pollInterval=std::chrono::milliseconds(50));
 [[deprecated("Use the shared-ownership constructor")]] DistributedOutboxRetryWorker(EventOutbox&,LegacySender,EventRetryPolicy={},std::chrono::milliseconds ackTimeout=std::chrono::seconds(3),Exhausted={},std::chrono::milliseconds pollInterval=std::chrono::milliseconds(50));
 DistributedOutboxRetryWorker(std::shared_ptr<EventOutbox>,std::shared_ptr<void> senderLifetime,Sender,EventRetryPolicy={},std::chrono::milliseconds ackTimeout=std::chrono::seconds(3),Exhausted={},std::chrono::milliseconds pollInterval=std::chrono::milliseconds(50));
 DistributedOutboxRetryWorker(std::shared_ptr<EventOutbox>,std::shared_ptr<void> senderLifetime,LegacySender,EventRetryPolicy={},std::chrono::milliseconds ackTimeout=std::chrono::seconds(3),Exhausted={},std::chrono::milliseconds pollInterval=std::chrono::milliseconds(50));
 ~DistributedOutboxRetryWorker();
 DistributedOutboxRetryWorker(const DistributedOutboxRetryWorker&)=delete;
 DistributedOutboxRetryWorker&operator=(const DistributedOutboxRetryWorker&)=delete;
 void RequestStop()noexcept;
 bool StopFor(std::chrono::milliseconds timeout)noexcept;
 void Stop()noexcept;
 void Wake()noexcept;
 DistributedOutboxRetrySnapshot Snapshot()const noexcept;
private:
 void Run()noexcept; static std::int64_t UnixMillis()noexcept;
 std::shared_ptr<EventOutbox> outbox_;std::shared_ptr<void> senderLifetime_;Sender sender_;EventRetryPolicy policy_;std::chrono::milliseconds ackTimeout_,pollInterval_;Exhausted exhausted_;
 static Sender AdaptLegacySender(LegacySender);
 mutable std::mutex mutex_;std::timed_mutex joinMutex_;std::condition_variable changed_;std::thread worker_;std::thread::id workerId_{};std::stop_source stopSource_;DistributedOutboxRetrySnapshot metrics_{};EventLatencyHistogram retryLatency_,storageLatency_;
};
}
