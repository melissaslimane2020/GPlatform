#include "GPlatform/Events/EventMetrics.hpp"
#include "GPlatform/Events/EventQueue.hpp"
#include <cassert>
#include <chrono>
#include <functional>
using namespace GPlatform::Events;
struct Exporter final:EventMetricsExporter{void Export(const EventMetricsSnapshot&s)override{snapshot=s;called=true;}EventMetricsSnapshot snapshot{};bool called=false;};
int main(){EventMetrics m;m.Published();m.Delivered();m.Failed();m.Queued();m.ObserveLatency(EventLatencyKind::Callback,std::chrono::microseconds(275));m.RecordOutcome({"consumer-A","OrderCreated","tenant-A"},EventMetricOutcome::Delivered);m.SetGauges(3,2,4,1250);m.SetStorageHealth(false);m.SetTransportHealth(false);m.SetRetryWorkerRunning(true);auto s=m.Snapshot();assert(s.published==1&&s.delivered==1&&s.failed==1&&s.queued==1);assert(s.latency[1].count==1&&s.latency[1].buckets[4]==1);assert(s.queueDepth==3&&s.activeDispatches==2&&s.pendingTasks==4&&s.oldestEventAgeMicros==1250);assert(!s.storageHealthy&&!s.transportHealthy&&s.retryWorkerRunning);std::uint64_t dimensions=0;for(const auto&d:s.dimensions)if(d.delivered)++dimensions;assert(dimensions==3);Exporter e;m.ExportTo(e);assert(e.called);EventQueue q;assert(q.Push([]{}));std::function<void()>task;assert(q.WaitPop(task));task();assert(q.Metrics().enqueueToDispatch.count==1);}