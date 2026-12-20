#pragma once
#include "EventPriority.hpp"
#include "EventSecurity.hpp"
#include <cstddef>
#include <limits>
#include <string>
namespace GPlatform::Events {
struct EventSubscriptionOptions {EventPriority priority=EventPriority::Normal;bool once=false;std::string consumerId,channel,source,tenantId,workspaceId;EventPrincipal principal;std::size_t maxInFlight=std::numeric_limits<std::size_t>::max();std::uint32_t schemaVersion=0;
 bool Valid()const noexcept{return maxInFlight>0;}bool Matches(const EventContext&c)const noexcept{return(channel.empty()||channel==c.channel)&&(source.empty()||source==c.source)&&(tenantId.empty()||tenantId==c.tenantId)&&(workspaceId.empty()||workspaceId==c.workspaceId);}};
}