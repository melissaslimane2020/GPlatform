#pragma once
#include <functional>
#include <utility>
namespace GPlatform::Events {template<class T>class EventFilter final{public:using Predicate=std::function<bool(const T&)>;void Set(Predicate p){predicate_=std::move(p);}void Clear()noexcept{predicate_={};}bool Accept(const T& e)const{return !predicate_||predicate_(e);}private:Predicate predicate_;};}
