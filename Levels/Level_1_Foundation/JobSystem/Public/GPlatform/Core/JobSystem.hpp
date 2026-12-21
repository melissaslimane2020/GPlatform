#pragma once
#include "GPlatform/Core/JobTypes.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <type_traits>
#include <utility>
#include <unordered_map>
#include <vector>
namespace GPlatform::Core {
class JobSystem {
public:
 static constexpr std::size_t ExternalThreadIndex=static_cast<std::size_t>(-1);
 using FailureHandler=std::function<void(const JobFailure&)>;
 JobSystem()=default;JobSystem(const JobSystem&)=delete;JobSystem& operator=(const JobSystem&)=delete;~JobSystem();
 bool Start(std::size_t workerCount=0);void RequestShutdown()noexcept;JobSystemShutdownReport Shutdown(std::chrono::milliseconds timeout=std::chrono::seconds(30))noexcept;
 bool IsRunning()const noexcept;std::size_t PendingCount()const noexcept;std::size_t WorkerCount()const noexcept;std::size_t StealCount()const noexcept;
 bool ConfigureWorkerScaling(std::size_t minimumWorkers,std::size_t maximumWorkers,std::size_t pendingJobsPerWorker=2,std::chrono::milliseconds idleRetirementTimeout=std::chrono::milliseconds(500))noexcept;
 bool WorkerScalingEnabled()const noexcept;bool ConfigurePriorityAging(std::chrono::milliseconds promotionInterval)noexcept;bool ConfigureTenantQueueQuota(std::size_t maxPendingPerTenant)noexcept;bool ConfigureQueueBackpressure(std::size_t maxPendingJobs,std::size_t highWatermarkPercent=90,std::size_t lowWatermarkPercent=60)noexcept;
 QueueBackpressureSnapshot BackpressureSnapshot()const noexcept;std::vector<TenantQueueSnapshot> TenantSnapshots()const;void SetFailureHandler(FailureHandler handler);std::uint64_t FailureCount()const noexcept;std::size_t CurrentWorkerIndex()const noexcept;
 template<class F,class...A>auto Submit(F&&f,A&&...a){return Submit(JobAffinity::Any(),JobPriority::Normal,std::forward<F>(f),std::forward<A>(a)...);}
 template<class F,class...A>auto Submit(JobPriority p,F&&f,A&&...a){return Submit(JobAffinity::Any(),p,std::forward<F>(f),std::forward<A>(a)...);}
 template<class F,class...A>auto Submit(JobAffinity af,F&&f,A&&...a){return Submit(af,JobPriority::Normal,std::forward<F>(f),std::forward<A>(a)...);}
 template<class F,class...A>auto Submit(JobAffinity af,JobPriority p,F&&f,A&&...a){
  return SubmitImpl(af,p,JobServiceClass::Production,0,std::nullopt,std::forward<F>(f),std::forward<A>(a)...);
 }
 template<class F,class...A>auto SubmitWithStartDeadline(
     std::chrono::steady_clock::time_point deadline,F&&f,A&&...a){
  return SubmitWithStartDeadline(JobAffinity::Any(),JobPriority::Normal,deadline,
      std::forward<F>(f),std::forward<A>(a)...);
 }
 template<class F,class...A>auto SubmitWithStartDeadline(
     JobPriority p,std::chrono::steady_clock::time_point deadline,F&&f,A&&...a){
  return SubmitWithStartDeadline(JobAffinity::Any(),p,deadline,
      std::forward<F>(f),std::forward<A>(a)...);
 }
 template<class F,class...A>auto SubmitWithStartDeadline(
     JobAffinity af,JobPriority p,std::chrono::steady_clock::time_point deadline,
     F&&f,A&&...a){
  return SubmitImpl(af,p,JobServiceClass::Production,0,deadline,std::forward<F>(f),std::forward<A>(a)...);
 }
 template<class F,class...A>auto SubmitForTenant(std::uint64_t tenantId,F&&f,A&&...a){
  return SubmitForTenant(tenantId,JobServiceClass::Production,JobPriority::Normal,
      std::forward<F>(f),std::forward<A>(a)...);
 }
 template<class F,class...A>auto SubmitForTenant(
     std::uint64_t tenantId,JobPriority p,F&&f,A&&...a){
  return SubmitForTenant(tenantId,JobServiceClass::Production,p,
      std::forward<F>(f),std::forward<A>(a)...);
 }
 template<class F,class...A>auto SubmitForTenant(
     std::uint64_t tenantId,JobServiceClass serviceClass,F&&f,A&&...a){
  return SubmitForTenant(tenantId,serviceClass,JobPriority::Normal,
      std::forward<F>(f),std::forward<A>(a)...);
 }
 template<class F,class...A>auto SubmitForTenant(
     std::uint64_t tenantId,JobServiceClass serviceClass,JobPriority p,F&&f,A&&...a){
  return SubmitForTenant(tenantId,JobAffinity::Any(),serviceClass,p,
      std::forward<F>(f),std::forward<A>(a)...);
 }
 template<class F,class...A>auto SubmitForTenant(
     std::uint64_t tenantId,JobAffinity af,JobServiceClass serviceClass,
     JobPriority p,F&&f,A&&...a){
  if(tenantId==0)throw std::invalid_argument("tenant id zero is reserved for unscoped jobs");
  if(static_cast<std::size_t>(serviceClass)>3)
   throw std::invalid_argument("invalid job service class");
  return SubmitImpl(af,p,serviceClass,tenantId,std::nullopt,
      std::forward<F>(f),std::forward<A>(a)...);
 }
 template<class F,class...A>auto TrySubmit(F&&f,A&&...a)->std::optional<std::future<std::invoke_result_t<std::decay_t<F>,std::decay_t<A>...>>>{
  return TrySubmit(JobAffinity::Any(),JobPriority::Normal,std::forward<F>(f),std::forward<A>(a)...);
 }
 template<class F,class...A>auto TrySubmit(JobPriority p,F&&f,A&&...a)->std::optional<std::future<std::invoke_result_t<std::decay_t<F>,std::decay_t<A>...>>>{
  return TrySubmit(JobAffinity::Any(),p,std::forward<F>(f),std::forward<A>(a)...);
 }
 template<class F,class...A>auto TrySubmit(JobAffinity af,F&&f,A&&...a)->std::optional<std::future<std::invoke_result_t<std::decay_t<F>,std::decay_t<A>...>>>{
  return TrySubmit(af,JobPriority::Normal,std::forward<F>(f),std::forward<A>(a)...);
 }
 template<class F,class...A>auto TrySubmit(JobAffinity af,JobPriority p,F&&f,A&&...a)->std::optional<std::future<std::invoke_result_t<std::decay_t<F>,std::decay_t<A>...>>>{
  using R=std::invoke_result_t<std::decay_t<F>,std::decay_t<A>...>;const auto id=m_nextJobId.fetch_add(1,std::memory_order_relaxed);
  auto bound=std::bind(std::forward<F>(f),std::forward<A>(a)...);
  auto task=std::make_shared<std::packaged_task<R()>>([this,bound=std::move(bound),id,p]()mutable->R{try{if constexpr(std::is_void_v<R>){std::invoke(bound);return;}else return std::invoke(bound);}catch(...){ReportFailure(id,p,0,JobServiceClass::Production,std::current_exception());throw;}});
  auto future=task->get_future();if(!TryEnqueue(QueuedJob{[task]{(*task)();},af.workerMask,p}))return std::nullopt;return std::optional<std::future<R>>(std::move(future));
 }
private:
 template<class F,class...A>auto SubmitImpl(
     JobAffinity affinity,JobPriority priority,JobServiceClass serviceClass,
     std::uint64_t tenantId,std::optional<std::chrono::steady_clock::time_point> startDeadline,
     F&&f,A&&...a){
  using R=std::invoke_result_t<std::decay_t<F>,std::decay_t<A>...>;
  const auto id=m_nextJobId.fetch_add(1,std::memory_order_relaxed);
  auto bound=std::bind(std::forward<F>(f),std::forward<A>(a)...);
  auto task=std::make_shared<std::packaged_task<R()>>(
   [this,bound=std::move(bound),id,priority,tenantId,serviceClass,startDeadline]()mutable->R{
    try{
     if(startDeadline&&std::chrono::steady_clock::now()>=*startDeadline)
      throw JobDeadlineExceeded();
     if constexpr(std::is_void_v<R>){std::invoke(bound);return;}
     else return std::invoke(bound);
    }catch(...){ReportFailure(id,priority,tenantId,serviceClass,std::current_exception());throw;}
   });
  auto future=task->get_future();
  Enqueue(QueuedJob{[task]{(*task)();},affinity.workerMask,priority,tenantId,serviceClass,startDeadline});
  return future;
 }
 struct QueuedJob{std::function<void()>execute;std::uint32_t allowedWorkers;JobPriority priority;std::uint64_t tenantId{};JobServiceClass serviceClass{JobServiceClass::Production};std::optional<std::chrono::steady_clock::time_point> startDeadline;std::chrono::steady_clock::time_point enqueuedAt{};};
 struct WorkerQueue{std::mutex mutex;std::array<std::deque<QueuedJob>,5>jobs;};
 void Enqueue(QueuedJob);bool TryEnqueue(QueuedJob);void UpdateBackpressureState(std::size_t)noexcept;void ReportFailure(std::uint64_t,JobPriority,std::uint64_t,JobServiceClass,std::exception_ptr)noexcept;
 bool TryTakeJob(std::size_t,std::function<void()>&)noexcept;bool HasPendingJobs()const noexcept;bool HasRunnableJob(std::size_t)const noexcept;void MaybeScaleUp()noexcept;void WorkerLoop(std::size_t)noexcept;
 std::atomic<std::uint64_t>m_nextJobId{1};mutable std::mutex m_mutex;std::mutex m_lifecycleMutex;std::condition_variable m_condition,m_spaceCondition;
 bool m_accepting{false},m_stopping{false};std::vector<std::unique_ptr<WorkerQueue>>m_queues;std::vector<std::thread>m_workers;std::array<std::atomic<bool>,32>m_workerExited{};
 std::size_t m_exitedWorkers{},m_totalStartedWorkers{};std::atomic<std::size_t>m_activeWorkerCount{0},m_pendingJobs{0},m_nextQueue{0},m_stealCount{0};
 std::size_t m_minWorkerCount{1},m_maxWorkerCount{32},m_pendingJobsPerWorker{2};std::chrono::milliseconds m_idleRetirementTimeout{500},m_priorityAgingInterval{250};
 std::size_t m_maxPendingJobs{static_cast<std::size_t>(-1)},m_highWatermarkPercent{90},m_lowWatermarkPercent{60};std::atomic<std::size_t>m_blockedProducers{0},m_rejectedSubmissions{0};std::atomic<bool>m_backpressureActive{false};
 std::size_t m_maxPendingPerTenant{static_cast<std::size_t>(-1)};
 mutable std::mutex m_tenantFairnessMutex;std::unordered_map<std::uint64_t,std::uint64_t>m_tenantServiceCount;std::unordered_map<std::uint64_t,std::size_t>m_tenantPendingCount;
 mutable std::mutex m_failureMutex;FailureHandler m_failureHandler;std::atomic<std::uint64_t>m_failureCount{0};
};
}