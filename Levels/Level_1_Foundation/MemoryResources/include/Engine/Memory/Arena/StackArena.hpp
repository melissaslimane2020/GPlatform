#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
namespace Engine {
class StackArena final {
 std::unique_ptr<std::byte[]> storage_; std::size_t capacity_{},offset_{}; mutable std::mutex mutex_;
public:
 struct Marker { std::size_t offset{}; };
 explicit StackArena(std::size_t n):storage_(n?std::make_unique<std::byte[]>(n):nullptr),capacity_(n){}
 StackArena(const StackArena&)=delete; StackArena& operator=(const StackArena&)=delete;
 void* allocate(std::size_t n,std::size_t a=alignof(std::max_align_t))noexcept {
  if(!n||!a||(a&(a-1)))return nullptr; std::lock_guard l(mutex_);
  auto base=reinterpret_cast<std::uintptr_t>(storage_.get()); if(offset_>capacity_||base>UINTPTR_MAX-offset_)return nullptr;
  auto cur=base+offset_; if(cur>UINTPTR_MAX-(a-1))return nullptr;
  auto aligned=(cur+a-1)&~(static_cast<std::uintptr_t>(a)-1); auto pad=static_cast<std::size_t>(aligned-cur);
  if(pad>capacity_-offset_||n>capacity_-offset_-pad)return nullptr;
  offset_+=pad+n; return reinterpret_cast<void*>(aligned);
 }
 Marker mark()const noexcept{std::lock_guard l(mutex_);return{offset_};}
 bool rewind(Marker m)noexcept{std::lock_guard l(mutex_);if(m.offset>offset_)return false;offset_=m.offset;return true;}
 void reset()noexcept{std::lock_guard l(mutex_);offset_=0;}
 std::size_t used()const noexcept{std::lock_guard l(mutex_);return offset_;}
 std::size_t capacity()const noexcept{return capacity_;}
}; }
