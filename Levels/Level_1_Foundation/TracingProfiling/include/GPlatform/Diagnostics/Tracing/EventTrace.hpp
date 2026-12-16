#pragma once
#include "EventContext.hpp"
namespace GPlatform::Events {inline EventContext ChildContext(const EventContext&p){auto c=p;c.id=NextEventId();c.publishedAt=std::chrono::steady_clock::now();if(!c.correlationId)c.correlationId=p.id.value;return c;}}
