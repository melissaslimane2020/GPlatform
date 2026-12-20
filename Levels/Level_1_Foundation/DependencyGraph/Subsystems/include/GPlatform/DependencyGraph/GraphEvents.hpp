#pragma once
#include "Graph.hpp"

namespace GPlatform::DependencyGraph {
using GraphEventSubscription = GraphEventBus::Subscription;
using GraphEventCallback = std::function<void(const GraphEvent&)>;
inline GraphEventSubscription SubscribeGraphEvents(SnapshotStore& store,GraphEventCallback callback){
 return store.Events().Subscribe(std::move(callback));
}
inline std::size_t DispatchGraphEvents(SnapshotStore& store,std::size_t maximum_events=64){
 return store.Events().DispatchPending(maximum_events);
}
}