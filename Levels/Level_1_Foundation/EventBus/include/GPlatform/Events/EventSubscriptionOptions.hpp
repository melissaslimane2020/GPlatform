#pragma once
#include "EventPriority.hpp"
#include "EventContext.hpp"
#include <string>
namespace GPlatform::Events {
struct EventSubscriptionOptions {
 EventPriority priority=EventPriority::Normal;
 bool once=false;
 std::string channel,source,tenantId,workspaceId;
 bool Matches(const EventContext&c)const noexcept{
  return(channel.empty()||channel==c.channel)&&(source.empty()||source==c.source)&&
   (tenantId.empty()||tenantId==c.tenantId)&&(workspaceId.empty()||workspaceId==c.workspaceId);
 }
};
} // namespace GPlatform::Events
