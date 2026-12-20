#pragma once
#include "EventPriority.hpp"
#include "EventSecurity.hpp"
#include "EventRetryPolicy.hpp"
#include <chrono>
#include <cstddef>
#include <limits>
#include <string>
namespace GPlatform::Events {
struct EventSubscriptionOptions {
 EventPriority priority=EventPriority::Normal;bool once=false;
 std::string consumerId,channel,source,tenantId,workspaceId;
 EventPrincipal principal;
 std::size_t maxInFlight=std::numeric_limits<std::size_t>::max();
 std::uint32_t schemaVersion=0;
 // Extended controls are appended to preserve existing aggregate initializers.
 std::string projectId;
 std::size_t maxPendingDeliveries=0;
 EventRetryPolicy retryPolicy{1,std::chrono::milliseconds{0},std::chrono::milliseconds{0},1.0,0.0};
 std::chrono::milliseconds admissionTimeout{0};
 std::chrono::milliseconds slowCallbackThreshold{100};
 bool Valid()const noexcept{return maxInFlight>0&&admissionTimeout.count()>=0&&slowCallbackThreshold.count()>=0&&retryPolicy.Valid()&&static_cast<unsigned>(priority)<=4;}
 bool Matches(const EventContext&c)const noexcept{return(channel.empty()||channel==c.channel)&&(source.empty()||source==c.source)&&(tenantId.empty()||tenantId==c.tenantId)&&(workspaceId.empty()||workspaceId==c.workspaceId)&&(projectId.empty()||projectId==c.projectId);}
};
}
