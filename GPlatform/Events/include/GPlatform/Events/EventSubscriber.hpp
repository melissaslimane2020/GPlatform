#pragma once
namespace GPlatform::Events {template<class T>class EventSubscriber{public:virtual~EventSubscriber()=default;virtual void OnEvent(const T&)=0;};}
