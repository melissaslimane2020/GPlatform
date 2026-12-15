#pragma once
#include "Engine/Memory/MemoryErrors.hpp"
#include "Engine/Memory/Ownership/ResourceHandle.hpp"
#include <memory>
#include <mutex>
#include <typeindex>
#include <vector>
#include <utility>
namespace Engine {
class ResourceManager final {
 struct Slot { std::shared_ptr<void> object; std::type_index type{typeid(void)}; ResourceGeneration generation{1}; };
 mutable std::mutex mutex_; std::vector<Slot> slots_; std::vector<std::uint32_t> free_;
public:
 ResourceManager()=default; ResourceManager(const ResourceManager&)=delete; ResourceManager& operator=(const ResourceManager&)=delete;
 template<class T,class... A> ResourceHandle<T> create(A&&... a) {
  auto p=std::make_shared<T>(std::forward<A>(a)...); std::lock_guard l(mutex_); std::uint32_t i;
  if(free_.empty()){if(slots_.size()>=UINT32_MAX)throw AllocationError("resource index space exhausted");i=static_cast<std::uint32_t>(slots_.size());slots_.emplace_back();}
  else{i=free_.back();free_.pop_back();}
  auto& s=slots_[i];s.object=std::move(p);s.type=std::type_index(typeid(T));if(!s.generation)s.generation=1;return{i,s.generation};
 }
 template<class T> std::shared_ptr<T> get(ResourceHandle<T> h)const {
  std::lock_guard l(mutex_);if(!h||h.index>=slots_.size())return{};const auto& s=slots_[h.index];
  if(!s.object||s.generation!=h.generation||s.type!=std::type_index(typeid(T)))return{};
  return std::static_pointer_cast<T>(s.object);
 }
 template<class T> bool destroy(ResourceHandle<T> h)noexcept {
  std::lock_guard l(mutex_);if(!h||h.index>=slots_.size())return false;auto& s=slots_[h.index];
  if(!s.object||s.generation!=h.generation||s.type!=std::type_index(typeid(T)))return false;
  s.object.reset();s.type=std::type_index(typeid(void));++s.generation;if(!s.generation)++s.generation;free_.push_back(h.index);return true;
 }
 std::size_t live_count()const noexcept{std::lock_guard l(mutex_);std::size_t n=0;for(const auto& s:slots_)if(s.object)++n;return n;}
}; }
