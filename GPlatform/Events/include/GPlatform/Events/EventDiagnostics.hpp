#pragma once
#include "EventBus.hpp"
#include <string>
namespace GPlatform::Events {inline std::string Describe(const EventBusSnapshot&s){return "state="+std::to_string(static_cast<int>(s.state))+" subscriptions="+std::to_string(s.subscriptions)+" queued="+std::to_string(s.queued)+" published="+std::to_string(s.metrics.published)+" failed="+std::to_string(s.metrics.failed);}}
