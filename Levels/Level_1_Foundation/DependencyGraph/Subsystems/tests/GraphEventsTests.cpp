#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
#include <stdexcept>
using namespace GPlatform::DependencyGraph;
int main(){
 SnapshotStore store;int attempts=0;std::string eventId;auto subscription=SubscribeGraphEvents(store,[&](const GraphEvent& event){++attempts;if(eventId.empty())eventId=event.id;else assert(eventId==event.id);assert(event.changed_node_ids==std::vector<std::string>{"event"});assert(event.removed_node_ids.empty());assert(event.sources.size()==1&&event.source.record_id=="event");if(attempts==1)throw std::runtime_error("retry");});
 auto tx=store.BeginTransaction();Node n;n.id="event";n.kind="test";n.source.system="event-tests";n.source.record_id="event";n.source.revision="r1";assert(tx.AddNode(n));auto snapshot=tx.Commit();assert(snapshot&&store.Events().PendingCount()==1);
 assert(DispatchGraphEvents(store)==0);assert(store.Events().PendingCount()==1);assert(DispatchGraphEvents(store)==1);assert(store.Events().PendingCount()==0&&attempts==2);
 subscription.Reset();return 0;
}
