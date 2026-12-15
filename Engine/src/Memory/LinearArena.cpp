#include "Engine/Memory/LinearArena.hpp"
#include <cstdint>
namespace Engine {
LinearArena::LinearArena(std::size_t n):storage_(n?std::make_unique<std::byte[]>(n):nullptr),capacity_(n){}
void* LinearArena::allocate(std::size_t n,std::size_t a){if(!n||!a||(a&(a-1)))return nullptr;std::lock_guard lock(mutex_);auto base=reinterpret_cast<std::uintptr_t>(storage_.get());auto cur=base+offset_;auto aligned=(cur+a-1)&~(static_cast<std::uintptr_t>(a)-1);auto pad=static_cast<std::size_t>(aligned-cur);if(pad>capacity_-offset_||n>capacity_-offset_-pad)return nullptr;offset_+=pad+n;return reinterpret_cast<void*>(aligned);}
void LinearArena::reset()noexcept{std::lock_guard lock(mutex_);offset_=0;}std::size_t LinearArena::used()const noexcept{std::lock_guard lock(mutex_);return offset_;}std::size_t LinearArena::remaining()const noexcept{std::lock_guard lock(mutex_);return capacity_-offset_;}
}
