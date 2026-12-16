#include "GPlatform/Events/EventMiddlewarePipeline.hpp"
#include <stdexcept>
namespace GPlatform::Events {
void EventMiddlewarePipeline::Add(EventMiddleware m){if(!m)throw std::invalid_argument("Empty middleware");std::scoped_lock l(mutex_);stages_.push_back(std::move(m));}
void EventMiddlewarePipeline::Clear(){std::scoped_lock l(mutex_);stages_.clear();}
EventResult EventMiddlewarePipeline::Execute(const EventContext&c,const EventNext&terminal)const{std::vector<EventMiddleware>copy;{std::scoped_lock l(mutex_);copy=stages_;}EventNext next=terminal;for(auto i=copy.rbegin();i!=copy.rend();++i){auto stage=*i;auto downstream=next;next=[stage=std::move(stage),downstream,c]{return stage(c,downstream);};}return next();}
}
