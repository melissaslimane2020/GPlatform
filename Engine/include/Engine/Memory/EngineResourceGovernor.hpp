#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
namespace Engine {
class EngineResourceGovernor final {
public:
 struct CategorySnapshot { std::size_t limit{},used{},peak{}; std::uint64_t reservations{},rejections{}; };
 struct Snapshot { std::size_t global_limit{},global_used{},global_peak{}; std::uint64_t total_reservations{},total_rejections{}; std::map<std::string,CategorySnapshot,std::less<>> categories; };
 class Reservation final {
  friend class EngineResourceGovernor;
  EngineResourceGovernor* owner_{}; std::string category_; std::size_t bytes_{};
  Reservation(EngineResourceGovernor* o,std::string c,std::size_t b) noexcept:owner_(o),category_(std::move(c)),bytes_(b){}
 public:
  Reservation()=default; ~Reservation(){reset();}
  Reservation(const Reservation&)=delete; Reservation& operator=(const Reservation&)=delete;
  Reservation(Reservation&& o) noexcept:owner_(std::exchange(o.owner_,nullptr)),category_(std::move(o.category_)),bytes_(std::exchange(o.bytes_,0)){}
  Reservation& operator=(Reservation&& o) noexcept {if(this!=&o){reset();owner_=std::exchange(o.owner_,nullptr);category_=std::move(o.category_);bytes_=std::exchange(o.bytes_,0);}return *this;}
  explicit operator bool()const noexcept{return owner_!=nullptr;} std::size_t bytes()const noexcept{return bytes_;} std::string_view category()const noexcept{return category_;}
  void reset()noexcept{if(owner_)owner_->release(category_,bytes_);owner_=nullptr;bytes_=0;category_.clear();}
 };
 explicit EngineResourceGovernor(std::size_t global_limit)noexcept:global_limit_(global_limit){}
 EngineResourceGovernor(const EngineResourceGovernor&)=delete; EngineResourceGovernor& operator=(const EngineResourceGovernor&)=delete;
 bool set_global_limit(std::size_t limit)noexcept{std::lock_guard l(mutex_);if(limit<global_used_)return false;global_limit_=limit;return true;}
 bool set_category_limit(std::string category,std::size_t limit){if(category.empty())return false;std::lock_guard l(mutex_);auto i=categories_.find(category);if(i!=categories_.end()&&limit<i->second.used)return false;if(i==categories_.end())categories_.emplace(std::move(category),CategorySnapshot{limit});else i->second.limit=limit;return true;}
 Reservation try_reserve(std::string_view category,std::size_t bytes){
  if(category.empty()||bytes==0){reject(category);return{};}
  std::string owned_category(category);
  std::lock_guard l(mutex_);auto i=categories_.find(owned_category);
  if(i==categories_.end()||bytes>global_limit_-global_used_||bytes>i->second.limit-i->second.used){++total_rejections_;if(i!=categories_.end())++i->second.rejections;return{};}
  i->second.used+=bytes;if(i->second.used>i->second.peak)i->second.peak=i->second.used;++i->second.reservations;
  global_used_+=bytes;if(global_used_>global_peak_)global_peak_=global_used_;++total_reservations_;
  return Reservation(this,std::move(owned_category),bytes);
 }
 Snapshot snapshot()const{std::lock_guard l(mutex_);return{global_limit_,global_used_,global_peak_,total_reservations_,total_rejections_,categories_};}
private:
 mutable std::mutex mutex_;std::size_t global_limit_{},global_used_{},global_peak_{};std::uint64_t total_reservations_{},total_rejections_{};std::map<std::string,CategorySnapshot,std::less<>> categories_;
 void reject(std::string_view c)noexcept{std::lock_guard l(mutex_);++total_rejections_;auto i=categories_.find(c);if(i!=categories_.end())++i->second.rejections;}
 void release(std::string_view c,std::size_t b)noexcept{std::lock_guard l(mutex_);auto i=categories_.find(c);if(i==categories_.end()||b>i->second.used||b>global_used_)return;i->second.used-=b;global_used_-=b;}
};
} // namespace Engine
