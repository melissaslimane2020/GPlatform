#pragma once
#include <functional>
#include <mutex>
#include <typeindex>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <utility>
namespace Engine {
class EventBus {
 struct Entry{std::size_t id;std::function<void(const void*)> callback;};mutable std::mutex mutex_;std::unordered_map<std::type_index,std::vector<Entry>> entries_;std::size_t next_{1};
public:template<class E,class F>std::size_t subscribe(F&& f){std::lock_guard lock(mutex_);auto id=next_++;entries_[typeid(E)].push_back({id,[fn=std::forward<F>(f)](const void* p){fn(*static_cast<const E*>(p));}});return id;}
 template<class E>bool unsubscribe(std::size_t id){std::lock_guard lock(mutex_);auto i=entries_.find(typeid(E));if(i==entries_.end())return false;auto n=i->second.size();std::erase_if(i->second,[id](const Entry& e){return e.id==id;});return n!=i->second.size();}
 template<class E>void publish(const E& e)const{std::vector<std::function<void(const void*)>> c;{std::lock_guard lock(mutex_);auto i=entries_.find(typeid(E));if(i==entries_.end())return;for(auto& x:i->second)c.push_back(x.callback);}for(auto& f:c)f(&e);}
 std::size_t subscriber_count()const;
};}
