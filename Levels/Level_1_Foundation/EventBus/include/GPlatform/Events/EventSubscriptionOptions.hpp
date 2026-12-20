#pragma once
#include "EventPriority.hpp"
#include "EventSecurity.hpp"
#include "EventRetryPolicy.hpp"
#include <chrono>
#include <cstddef>
#include <string>
namespace GPlatform::Events {
struct EventSubscriptionOptions {
 EventPriority priority=EventPriority::Normal;bool once=false;
 std::string consumerId,channel,source,tenantId,workspaceId;
 EventPrincipal principal;
 std::size_t maxInFlight=16;
 std::uint32_t schemaVersion=0;
 // Extended controls are appended to preserve existing aggregate initializers.
 std::string projectId;
 std::size_t maxPendingDeliveries=128;
 std::size_t maxAsyncInFlight=1;
 EventRetryPolicy retryPolicy{1,std::chrono::milliseconds{0},std::chrono::milliseconds{0},1.0,0.0};
 std::chrono::milliseconds admissionTimeout{250};
 std::chrono::milliseconds slowCallbackThreshold{100};
 bool Valid()const noexcept{const auto bounded=[](const std::string&v,std::size_t n){return v.size()<=n&&v.find('\0')==std::string::npos;};return maxInFlight>0&&maxInFlight<=65536&&maxAsyncInFlight>0&&maxAsyncInFlight<=maxInFlight&&maxPendingDeliveries<=65536&&admissionTimeout.count()>=0&&slowCallbackThreshold.count()>=0&&retryPolicy.Valid()&&static_cast<unsigned>(priority)<=4&&bounded(consumerId,256)&&bounded(channel,256)&&bounded(source,1024)&&bounded(tenantId,256)&&bounded(workspaceId,256)&&bounded(projectId,256);}
 bool Matches(const EventContext&c)const noexcept{return(channel.empty()||channel==c.channel)&&(source.empty()||source==c.source)&&(tenantId.empty()||tenantId==c.tenantId)&&(workspaceId.empty()||workspaceId==c.workspaceId)&&(projectId.empty()||projectId==c.projectId);}
};
}
