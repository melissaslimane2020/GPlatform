#pragma once
#include "EventContext.hpp"
#include "EventResult.hpp"
#include <functional>
namespace GPlatform::Events {using EventNext=std::function<EventResult()>;using EventMiddleware=std::function<EventResult(const EventContext&,const EventNext&)>;}
