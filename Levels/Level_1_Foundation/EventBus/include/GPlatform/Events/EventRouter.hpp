#pragma once
#include <algorithm>
#include <mutex>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <vector>
#include <utility>
namespace GPlatform::Events {class EventRouter final{public:void Add(std::type_index type,std::string channel){if(channel.empty())throw std::invalid_argument("Empty event channel");std::scoped_lock l(m_);auto&v=routes_[type];if(std::find(v.begin(),v.end(),channel)==v.end())v.push_back(std::move(channel));}std::vector<std::string>Routes(std::type_index type)const{std::scoped_lock l(m_);auto i=routes_.find(type);return i==routes_.end()?std::vector<std::string>{}:i->second;}private:mutable std::mutex m_;std::unordered_map<std::type_index,std::vector<std::string>>routes_;};}
