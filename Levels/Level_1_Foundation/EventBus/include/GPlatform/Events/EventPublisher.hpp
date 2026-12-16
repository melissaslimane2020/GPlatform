#pragma once
#include "EventResult.hpp"
namespace GPlatform::Events {template<class T>class EventPublisher{public:virtual~EventPublisher()=default;virtual EventResult Publish(const T&)=0;};}
