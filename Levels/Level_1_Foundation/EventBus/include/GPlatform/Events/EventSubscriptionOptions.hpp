#pragma once
#include "EventPriority.hpp"
namespace GPlatform::Events {struct EventSubscriptionOptions{EventPriority priority=EventPriority::Normal;bool once=false;};}
