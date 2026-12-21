#pragma once
#include "EventBusTypes.hpp"
#include "detail/EventBusCore.hpp"

namespace GPlatform::Events {

// Stable public facade. Implementation and state ownership live in detail/.
class EventBus final : public Detail::EventBusCore {
public:
    using Detail::EventBusCore::EventBusCore;
};

}
