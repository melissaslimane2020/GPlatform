#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <string_view>
#include <type_traits>
#include <utility>
namespace GPlatform::Events {
enum class EventLatencyKind:std::uint8_t{EnqueueToDispatch,Callback,RetryAttempt,Acknowledgement,StorageFlush,Count};
enum class EventMetricOutcome:std::uint8_t{Published,Delivered,Failed,Rejected};
enum class EventMetricDimension:std::uint8_t{Consumer,EventType,Tenant,Count};
inline constexpr std::array<std::uint64_t,12> EventLatencyBucketUpperBoundsMicros{10,50,100,250,500,1000,2500,5000,10000,50000,100000,1000000};
inline constexpr std::size_t EventLatencyBucketCount=13,EventMetricDimensionBucketCount=16;
struct EventLatencyHistogramSnapshot{std::uint64_t count=0,sumMicros=0,maxMicros=0;std::array<std::uint64_t,EventLatencyBucketCount>buckets{};};
struct EventMetricDimensions{std::string_view consumerId{},eventType{},tenantId{};};
struct EventDimensionCounterSnapshot{EventMetricDimension dimension=EventMetricDimension::Consumer;std::uint8_t bucket=0;std::uint64_t published=0,delivered=0,failed=0,rejected=0;};
struct EventMetricsSnapshot{
 std::uint64_t published=0,delivered=0,failed=0,rejected=0,queued=0,cancelled=0,slowCallbacks=0,consumerAdmissionRejected=0;
 std::uint64_t queueDepth=0,activeDispatches=0,pendingTasks=0,oldestEventAgeMicros=0;bool storageHealthy=true,transportHealthy=true,retryWorkerRunning=false;
 std::array<EventLatencyHistogramSnapshot,static_cast<std::size_t>(EventLatencyKind::Count)>latency{};
 EventLatencyHistogramSnapshot enqueueToDispatch{};
 std::array<EventDimensionCounterSnapshot,static_cast<std::size_t>(EventMetricDimension::Count)*EventMetricDimensionBucketCount>dimensions{};
};
class EventLatencyHistogram final{
public:
 void Observe(std::chrono::steady_clock::duration d)noexcept{auto n=std::chrono::duration_cast<std::chrono::microseconds>(d).count();auto us=n>0?static_cast<std::uint64_t>(n):0;count_++;sum_+=us;auto mx=max_.load();while(mx<us&&!max_.compare_exchange_weak(mx,us)){}std::size_t b=0;while(b<EventLatencyBucketUpperBoundsMicros.size()&&us>EventLatencyBucketUpperBoundsMicros[b])++b;buckets_[b]++;}
 EventLatencyHistogramSnapshot Snapshot()const noexcept{EventLatencyHistogramSnapshot s;s.count=count_.load();s.sumMicros=sum_.load();s.maxMicros=max_.load();for(std::size_t i=0;i<EventLatencyBucketCount;++i)s.buckets[i]=buckets_[i].load();return s;}
private:std::atomic<std::uint64_t>count_{0},sum_{0},max_{0};std::array<std::atomic<std::uint64_t>,EventLatencyBucketCount>buckets_{};
};
class EventMetricsExporter{public:virtual~EventMetricsExporter()=default;virtual void Export(const EventMetricsSnapshot&)=0;};
class EventMetrics final{
 struct Counters{std::atomic<std::uint64_t>published{0},delivered{0},failed{0},rejected{0};};
 static std::uint8_t Bucket(std::string_view v)noexcept{std::uint32_t h=2166136261u;for(unsigned char c:v){h^=c;h*=16777619u;}return static_cast<std::uint8_t>(h%EventMetricDimensionBucketCount);}
 void Record(EventMetricDimension d,std::string_view v,EventMetricOutcome o)noexcept{if(v.empty())return;auto&c=dimensions_[static_cast<std::size_t>(d)*EventMetricDimensionBucketCount+Bucket(v)];switch(o){case EventMetricOutcome::Published:c.published++;break;case EventMetricOutcome::Delivered:c.delivered++;break;case EventMetricOutcome::Failed:c.failed++;break;case EventMetricOutcome::Rejected:c.rejected++;break;}}
public:
 void Published()noexcept{published_++;}void Delivered(std::uint64_t n=1)noexcept{delivered_+=n;}void Failed()noexcept{failed_++;}void Rejected()noexcept{rejected_++;}void Queued()noexcept{queued_++;}void Cancelled(std::uint64_t n=1)noexcept{cancelled_+=n;}void SlowCallback()noexcept{slowCallbacks_++;}void ConsumerAdmissionRejected()noexcept{consumerAdmissionRejected_++;}
 void ObserveLatency(EventLatencyKind k,std::chrono::steady_clock::duration d)noexcept{auto i=static_cast<std::size_t>(k);if(i<latency_.size())latency_[i].Observe(d);}
 void RecordOutcome(const EventMetricDimensions&d,EventMetricOutcome o)noexcept{Record(EventMetricDimension::Consumer,d.consumerId,o);Record(EventMetricDimension::EventType,d.eventType,o);Record(EventMetricDimension::Tenant,d.tenantId,o);}
 void SetGauges(std::uint64_t q,std::uint64_t a,std::uint64_t p,std::uint64_t oldest)noexcept{queueDepth_=q;activeDispatches_=a;pendingTasks_=p;oldestEventAgeMicros_=oldest;}void SetStorageHealth(bool v)noexcept{storageHealthy_=v;}void SetTransportHealth(bool v)noexcept{transportHealthy_=v;}void SetRetryWorkerRunning(bool v)noexcept{retryWorkerRunning_=v;}
 template<class F>auto Measure(EventLatencyKind k,F&&f){auto start=std::chrono::steady_clock::now();try{auto r=std::forward<F>(f)();ObserveLatency(k,std::chrono::steady_clock::now()-start);if(k==EventLatencyKind::StorageFlush){if constexpr(std::is_same_v<std::remove_cvref_t<decltype(r)>,bool>)SetStorageHealth(r);}return r;}catch(...){ObserveLatency(k,std::chrono::steady_clock::now()-start);if(k==EventLatencyKind::StorageFlush)SetStorageHealth(false);throw;}}
 EventMetricsSnapshot Snapshot()const noexcept{EventMetricsSnapshot s;s.published=published_.load();s.delivered=delivered_.load();s.failed=failed_.load();s.rejected=rejected_.load();s.queued=queued_.load();s.cancelled=cancelled_.load();s.slowCallbacks=slowCallbacks_.load();s.consumerAdmissionRejected=consumerAdmissionRejected_.load();s.queueDepth=queueDepth_.load();s.activeDispatches=activeDispatches_.load();s.pendingTasks=pendingTasks_.load();s.oldestEventAgeMicros=oldestEventAgeMicros_.load();s.storageHealthy=storageHealthy_.load();s.transportHealthy=transportHealthy_.load();s.retryWorkerRunning=retryWorkerRunning_.load();for(std::size_t i=0;i<latency_.size();++i)s.latency[i]=latency_[i].Snapshot();for(std::size_t d=0;d<static_cast<std::size_t>(EventMetricDimension::Count);++d)for(std::size_t b=0;b<EventMetricDimensionBucketCount;++b){auto&x=dimensions_[d*EventMetricDimensionBucketCount+b];auto&y=s.dimensions[d*EventMetricDimensionBucketCount+b];y.dimension=static_cast<EventMetricDimension>(d);y.bucket=static_cast<std::uint8_t>(b);y.published=x.published.load();y.delivered=x.delivered.load();y.failed=x.failed.load();y.rejected=x.rejected.load();}return s;}
 void ExportTo(EventMetricsExporter&e)const{e.Export(Snapshot());}
private:
 std::atomic<std::uint64_t>published_{0},delivered_{0},failed_{0},rejected_{0},queued_{0},cancelled_{0},slowCallbacks_{0},consumerAdmissionRejected_{0},queueDepth_{0},activeDispatches_{0},pendingTasks_{0},oldestEventAgeMicros_{0};std::atomic<bool>storageHealthy_{true},transportHealthy_{true},retryWorkerRunning_{false};
 std::array<EventLatencyHistogram,static_cast<std::size_t>(EventLatencyKind::Count)>latency_{};
 std::array<Counters,static_cast<std::size_t>(EventMetricDimension::Count)*EventMetricDimensionBucketCount>dimensions_{};
};
class EventLatencyRecorder final{public:EventLatencyRecorder(EventMetrics&m,EventLatencyKind k)noexcept:m_(m),k_(k),start_(std::chrono::steady_clock::now()){}~EventLatencyRecorder(){m_.ObserveLatency(k_,std::chrono::steady_clock::now()-start_);}EventLatencyRecorder(const EventLatencyRecorder&)=delete;EventLatencyRecorder&operator=(const EventLatencyRecorder&)=delete;private:EventMetrics&m_;EventLatencyKind k_;std::chrono::steady_clock::time_point start_;};
} // namespace GPlatform::Events
