#pragma once
#include <algorithm>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <vector>
#include <utility>
namespace GPlatform::Events {
class EventRouter final {
public:
 void Add(std::type_index type,std::string channel){
  if(channel.empty())throw std::invalid_argument("Empty event channel");
  std::scoped_lock lock(mutex_);auto&v=routes_[type];if(std::find(v.begin(),v.end(),channel)==v.end())v.push_back(std::move(channel));
 }
 bool Remove(std::type_index type,std::string_view channel){
  std::scoped_lock lock(mutex_);auto i=routes_.find(type);if(i==routes_.end())return false;
  auto&v=i->second;auto p=std::find(v.begin(),v.end(),channel);if(p==v.end())return false;v.erase(p);if(v.empty())routes_.erase(i);return true;
 }
 bool HasRoutes(std::type_index type)const{std::scoped_lock lock(mutex_);auto i=routes_.find(type);return i!=routes_.end()&&!i->second.empty();}
 bool Allows(std::type_index type,std::string_view channel)const{
  std::scoped_lock lock(mutex_);auto i=routes_.find(type);if(i==routes_.end())return true;
  return !channel.empty()&&std::find(i->second.begin(),i->second.end(),channel)!=i->second.end();
 }
 std::vector<std::string> Routes(std::type_index type)const{std::scoped_lock lock(mutex_);auto i=routes_.find(type);return i==routes_.end()?std::vector<std::string>{}:i->second;}
private:mutable std::mutex mutex_;std::unordered_map<std::type_index,std::vector<std::string>>routes_;
};
} // namespace GPlatform::Events
