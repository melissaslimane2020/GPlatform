#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
#include <stdexcept>
using namespace GPlatform::DependencyGraph;
int main(){
 SnapshotStore store;int attempts=0;std::string eventId;auto subscription=SubscribeGraphEvents(store,[&](const GraphEvent& event){++attempts;if(eventId.empty())eventId=event.id;else assert(eventId==event.id);assert(event.changed_node_ids==std::vector<std::string>{"event"});assert(event.removed_node_ids.empty());assert(event.sources.size()==1&&event.source.record_id=="event");if(attempts==1)throw std::runtime_error("retry");});
 auto tx=store.BeginTransaction();Node n;n.id="event";n.kind="test";n.source.system="event-tests";n.source.record_id="event";n.source.revision="r1";assert(tx.AddNode(n));auto snapshot=tx.Commit();assert(snapshot&&store.Events().PendingCount()==1);
 assert(DispatchGraphEvents(store)==0);assert(store.Events().PendingCount()==1);assert(DispatchGraphEvents(store)==1);assert(store.Events().PendingCount()==0&&attempts==2);
 subscription.Reset();
 SnapshotStore constraintStore;std::vector<GraphEvent> changeEvents;auto changeSubscription=SubscribeGraphEvents(constraintStore,[&](const GraphEvent& event){changeEvents.push_back(event);});
 auto initial=constraintStore.BeginTransaction();Context firstContext;firstContext.project="project-a";assert(initial.SetContext(firstContext));Node constrained;constrained.id="constrained";constrained.kind="module";constrained.source.system="module-registry";constrained.source.record_id="module-1";constrained.source.revision="r1";Constraint projectRule;projectRule.id="project-scope";projectRule.type=ConstraintType::ProjectEquals;projectRule.expected="project-a";constrained.constraints.push_back(projectRule);assert(initial.AddNode(constrained));assert(initial.Commit());assert(DispatchGraphEvents(constraintStore)==1);assert(changeEvents.size()==1&&changeEvents[0].context_changed);
 auto revised=constraintStore.BeginTransaction();Context secondContext;secondContext.project="project-b";assert(revised.SetContext(secondContext));constrained.constraints[0].expected="project-b";assert(revised.UpdateNode(constrained));assert(revised.Commit());assert(DispatchGraphEvents(constraintStore)==1);assert(changeEvents.size()==2&&changeEvents[1].context_changed);assert(changeEvents[1].changed_node_ids==std::vector<std::string>{"constrained"});assert(changeEvents[1].sources.size()==1&&changeEvents[1].source.record_id=="module-1");changeSubscription.Reset();return 0;
}
