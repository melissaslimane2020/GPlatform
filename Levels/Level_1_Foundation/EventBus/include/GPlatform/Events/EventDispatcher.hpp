#pragma once
#include "EventResult.hpp"
#include <exception>
#include <functional>
#include <vector>
namespace GPlatform::Events {class EventDispatcher final{public:template<class T>EventResult Dispatch(const T&e,const std::vector<std::function<void(const T&)>>&listeners)const{EventResult r{EventStatus::NoSubscribers,0,{}};bool failed=false;for(const auto&f:listeners){try{f(e);++r.delivered;}catch(const std::exception&x){failed=true;r.message=x.what();}catch(...){failed=true;r.message="Unknown listener exception";}}r.status=failed?EventStatus::ListenerFailed:(r.delivered?EventStatus::Delivered:EventStatus::NoSubscribers);return r;}};}
