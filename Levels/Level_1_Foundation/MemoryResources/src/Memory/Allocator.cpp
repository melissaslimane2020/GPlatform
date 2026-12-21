#include "Engine/Memory/Allocator.hpp"
#include <algorithm>
#include <limits>
#include <new>
#include <stdexcept>
namespace Engine {
void* HeapAllocator::allocate(std::size_t n,std::size_t a){if(!n||!a||(a&(a-1)))return nullptr;a=std::max(a,alignof(std::max_align_t));try{return ::operator new(n,std::align_val_t(a));}catch(...){return nullptr;}}
void HeapAllocator::deallocate(void* p,std::size_t,std::size_t a)noexcept{if(p){a=std::max(a,alignof(std::max_align_t));::operator delete(p,std::align_val_t(a));}}
TrackingAllocator::~TrackingAllocator(){
 std::unordered_map<void*,AllocationRecord> retired;
 {std::lock_guard l(mutex_);retired.swap(live_);live_bytes_=0;}
 for(const auto& [p,r]:retired)upstream_.deallocate(p,r.bytes,r.alignment);
}
void* TrackingAllocator::allocate(std::size_t n,std::size_t a){void* p=nullptr;try{p=upstream_.allocate(n,a);}catch(...){return nullptr;}if(!p)return nullptr;try{std::lock_guard l(mutex_);auto [it,inserted]=live_.emplace(p,AllocationRecord{n,a});if(!inserted){upstream_.deallocate(p,n,a);return nullptr;}live_bytes_+=n;peak_bytes_=std::max(peak_bytes_,live_bytes_);}catch(...){upstream_.deallocate(p,n,a);return nullptr;}return p;}
void TrackingAllocator::deallocate(void* p,std::size_t,std::size_t)noexcept{if(!p)return;AllocationRecord r;{std::lock_guard l(mutex_);auto i=live_.find(p);if(i==live_.end())return;r=i->second;live_bytes_-=r.bytes;live_.erase(i);}upstream_.deallocate(p,r.bytes,r.alignment);}
std::vector<std::pair<void*,AllocationRecord>> TrackingAllocator::leaks()const{std::lock_guard l(mutex_);return {live_.begin(),live_.end()};}
std::size_t TrackingAllocator::live_allocations()const{std::lock_guard l(mutex_);return live_.size();}
std::size_t TrackingAllocator::live_bytes()const{std::lock_guard l(mutex_);return live_bytes_;}
std::size_t TrackingAllocator::peak_bytes()const{std::lock_guard l(mutex_);return peak_bytes_;}

BudgetAllocator::~BudgetAllocator(){
 std::unordered_map<void*,AllocationRecord> retired;
 {std::lock_guard l(mutex_);retired.swap(live_);live_bytes_=0;reserved_bytes_=0;}
 for(const auto& [p,r]:retired)upstream_.deallocate(p,r.bytes,r.alignment);
}
void* BudgetAllocator::allocate(std::size_t n,std::size_t a){
 if(!n||!a||(a&(a-1)))return nullptr;
 a=std::max(a,alignof(std::max_align_t));
 {
  std::lock_guard l(mutex_);
  if(live_bytes_>limit_||reserved_bytes_>limit_-live_bytes_||
     n>limit_-live_bytes_-reserved_bytes_)return nullptr;
  reserved_bytes_+=n;
 }
 void* p=nullptr;
 try{p=upstream_.allocate(n,a);}catch(...){std::lock_guard l(mutex_);reserved_bytes_-=n;return nullptr;}
 if(!p){std::lock_guard l(mutex_);reserved_bytes_-=n;return nullptr;}
 bool inserted=false;
 try{
  std::lock_guard l(mutex_);
  auto result=live_.emplace(p,AllocationRecord{n,a});
  inserted=result.second;
  reserved_bytes_-=n;
  if(inserted){live_bytes_+=n;peak_bytes_=std::max(peak_bytes_,live_bytes_);}
 }catch(...){
  {std::lock_guard l(mutex_);reserved_bytes_-=n;}
  upstream_.deallocate(p,n,a);
  return nullptr;
 }
 if(!inserted){upstream_.deallocate(p,n,a);return nullptr;}
 return p;
}
void BudgetAllocator::deallocate(void* p,std::size_t,std::size_t)noexcept{
 if(!p)return;
 AllocationRecord record;
 {
  std::lock_guard l(mutex_);
  auto it=live_.find(p);
  if(it==live_.end())return;
  record=it->second;live_.erase(it);live_bytes_-=record.bytes;
 }
 upstream_.deallocate(p,record.bytes,record.alignment);
}
bool BudgetAllocator::set_limit(std::size_t n)noexcept{
 std::lock_guard l(mutex_);
 if(live_bytes_>n||reserved_bytes_>n-live_bytes_)return false;
 limit_=n;return true;
}
std::size_t BudgetAllocator::limit()const noexcept{std::lock_guard l(mutex_);return limit_;}
std::size_t BudgetAllocator::live_bytes()const noexcept{std::lock_guard l(mutex_);return live_bytes_;}
std::size_t BudgetAllocator::peak_bytes()const noexcept{std::lock_guard l(mutex_);return peak_bytes_;}
std::size_t BudgetAllocator::live_allocations()const noexcept{std::lock_guard l(mutex_);return live_.size();}

GovernedAllocator::~GovernedAllocator(){
 std::unordered_map<void*,Record> retired;
 {std::lock_guard l(mutex_);retired.swap(live_);}
 for(const auto& [p,r]:retired)upstream_.deallocate(p,r.bytes,r.alignment);
}
void* GovernedAllocator::allocate(std::size_t n,std::size_t a){
 if(!n)return nullptr;
 auto reservation=governor_.try_reserve(category_,n);if(!reservation)return nullptr;
 void* p=nullptr;try{p=upstream_.allocate(n,a);}catch(...){return nullptr;}if(!p)return nullptr;
 try{std::lock_guard l(mutex_);auto [it,ok]=live_.emplace(p,Record{n,a,std::move(reservation)});if(!ok){upstream_.deallocate(p,n,a);return nullptr;}}
 catch(...){upstream_.deallocate(p,n,a);return nullptr;}
 return p;
}
void GovernedAllocator::deallocate(void* p,std::size_t,std::size_t)noexcept{
 if(!p)return;Record r;{std::lock_guard l(mutex_);auto i=live_.find(p);if(i==live_.end())return;r=std::move(i->second);live_.erase(i);}
 upstream_.deallocate(p,r.bytes,r.alignment);r.reservation.reset();
}
std::size_t GovernedAllocator::live_allocations()const noexcept{std::lock_guard l(mutex_);return live_.size();}

namespace { constexpr std::byte kLeftGuard{0xA7},kRightGuard{0xD3},kFreedPattern{0xDD}; bool power2(std::size_t n)noexcept{return n&&(n&(n-1))==0;} }
GuardedAllocator::GuardedAllocator(IAllocator& a,std::size_t n)noexcept:upstream_(a),quarantine_limit_(n){}
GuardedAllocator::~GuardedAllocator(){
 std::unordered_map<void*,Block> retired_live;
 std::deque<Block> retired_quarantine;
 {
  std::lock_guard l(mutex_);
  retired_live.swap(live_);
  retired_quarantine.swap(quarantine_);
  freed_.clear();
  live_bytes_=0;
  quarantine_bytes_=0;
 }
 for(const auto& [_,b]:retired_live)upstream_.deallocate(b.raw,b.total,b.alignment);
 for(const auto& b:retired_quarantine){
  if(!freed_pattern_intact(b))record_violation(MemoryViolation::UseAfterFree);
  upstream_.deallocate(b.raw,b.total,b.alignment);
 }
}
bool GuardedAllocator::guards_intact(const Block& b)const noexcept{for(std::size_t i=0;i<GuardSize;++i)if(b.user[-static_cast<std::ptrdiff_t>(GuardSize)+static_cast<std::ptrdiff_t>(i)]!=kLeftGuard||b.user[b.bytes+i]!=kRightGuard)return false;return true;}
bool GuardedAllocator::freed_pattern_intact(const Block& b)const noexcept{for(std::size_t i=0;i<b.bytes;++i)if(b.user[i]!=kFreedPattern)return false;return true;}
void GuardedAllocator::record_violation(MemoryViolation v)noexcept{
 stats_.last_violation=v;
 auto increment=[](std::uint64_t& value)noexcept{
  if(value!=std::numeric_limits<std::uint64_t>::max())++value;
 };
 switch(v){
  case MemoryViolation::BufferUnderflow:increment(stats_.buffer_underflows);break;
  case MemoryViolation::BufferOverflow:increment(stats_.buffer_overflows);break;
  case MemoryViolation::UseAfterFree:increment(stats_.use_after_free);break;
  case MemoryViolation::DoubleFree:increment(stats_.double_frees);break;
  case MemoryViolation::InvalidFree:increment(stats_.invalid_frees);break;
  default:break;
 }
}
GuardedAllocator::Block GuardedAllocator::take_oldest()noexcept{
 if(quarantine_.empty())return {};
 Block block=quarantine_.front();
 quarantine_.pop_front();
 quarantine_bytes_-=block.total;
 freed_.erase(block.user);
 if(!freed_pattern_intact(block))record_violation(MemoryViolation::UseAfterFree);
 return block;
}
void* GuardedAllocator::allocate(std::size_t n,std::size_t alignment){
 if(!n||!power2(alignment))return nullptr;
 const auto a=std::max(alignment,alignof(std::max_align_t));
 if(n>std::numeric_limits<std::size_t>::max()-2*GuardSize-(a-1))return nullptr;
 const auto total=n+2*GuardSize+(a-1);
 void* raw=upstream_.allocate(total,a);
 if(!raw)return nullptr;
 const auto rawAddress=reinterpret_cast<std::uintptr_t>(raw);
 if(rawAddress>std::numeric_limits<std::uintptr_t>::max()-GuardSize){
  upstream_.deallocate(raw,total,a);
  return nullptr;
 }
 const auto start=rawAddress+GuardSize;
 if(start>std::numeric_limits<std::uintptr_t>::max()-(a-1)){
  upstream_.deallocate(raw,total,a);
  return nullptr;
 }
 const auto aligned=(start+a-1)&~(static_cast<std::uintptr_t>(a)-1);
 auto* user=reinterpret_cast<std::byte*>(aligned);
 Block block{raw,user,n,total,a};
 std::fill(user-GuardSize,user,kLeftGuard);
 std::fill(user+n,user+n+GuardSize,kRightGuard);
 for(;;){
  Block retired{};
  bool evicted=false;
  bool inserted=false;
  try{
   std::lock_guard lock(mutex_);
   const bool needsEviction=!quarantine_.empty()&&
    (quarantine_bytes_>quarantine_limit_||
     total>quarantine_limit_-std::min(quarantine_limit_,quarantine_bytes_));
   if(needsEviction){
    retired=take_oldest();
    evicted=true;
   }else if(n<=std::numeric_limits<std::size_t>::max()-live_bytes_){
    auto result=live_.emplace(user,block);
    inserted=result.second;
    if(inserted){
     live_bytes_+=n;
     stats_.live_allocations=live_.size();
     stats_.live_bytes=live_bytes_;
    }
   }
  }catch(...){
   upstream_.deallocate(raw,total,a);
   return nullptr;
  }
  if(evicted){
   upstream_.deallocate(retired.raw,retired.total,retired.alignment);
   continue;
  }
  if(!inserted){
   upstream_.deallocate(raw,total,a);
   return nullptr;
  }
  return user;
 }
}
void GuardedAllocator::deallocate(void* p,std::size_t,std::size_t)noexcept{
 if(!p)return;
 Block block{};
 bool releaseImmediately=false;
 {
  std::lock_guard lock(mutex_);
  auto it=live_.find(p);
  if(it==live_.end()){
   record_violation(freed_.contains(p)?MemoryViolation::DoubleFree:MemoryViolation::InvalidFree);
   return;
  }
  block=it->second;
  if(!guards_intact(block)){
   bool left=true;
   for(std::size_t i=0;i<GuardSize;++i)
    if(block.user[-static_cast<std::ptrdiff_t>(GuardSize)+static_cast<std::ptrdiff_t>(i)]!=kLeftGuard){left=false;break;}
   record_violation(left?MemoryViolation::BufferOverflow:MemoryViolation::BufferUnderflow);
  }
  std::fill(block.user,block.user+block.bytes,kFreedPattern);
  live_.erase(it);
  live_bytes_-=block.bytes;
  try{
   auto inserted=freed_.emplace(p,block);
   if(!inserted.second)releaseImmediately=true;
   else if(block.total>std::numeric_limits<std::size_t>::max()-quarantine_bytes_){
    freed_.erase(inserted.first);
    releaseImmediately=true;
   }else{
    try{
     quarantine_.push_back(block);
     quarantine_bytes_+=block.total;
    }catch(...){
     freed_.erase(inserted.first);
     releaseImmediately=true;
    }
   }
  }catch(...){releaseImmediately=true;}
  stats_.live_allocations=live_.size();
  stats_.live_bytes=live_bytes_;
  stats_.quarantined_allocations=quarantine_.size();
  stats_.quarantined_bytes=quarantine_bytes_;
 }
 if(releaseImmediately){
  upstream_.deallocate(block.raw,block.total,block.alignment);
  return;
 }
 for(;;){
  Block retired{};
  {
   std::lock_guard lock(mutex_);
   if(quarantine_.empty()||quarantine_bytes_<=quarantine_limit_)break;
   retired=take_oldest();
   stats_.quarantined_allocations=quarantine_.size();
   stats_.quarantined_bytes=quarantine_bytes_;
  }
  upstream_.deallocate(retired.raw,retired.total,retired.alignment);
 }
}
bool GuardedAllocator::validate()noexcept{std::lock_guard l(mutex_);bool ok=true;for(const auto& [_,b]:live_)if(!guards_intact(b)){ok=false;bool left=true;for(std::size_t i=0;i<GuardSize;++i)if(b.user[-static_cast<std::ptrdiff_t>(GuardSize)+static_cast<std::ptrdiff_t>(i)]!=kLeftGuard){left=false;break;}record_violation(left?MemoryViolation::BufferOverflow:MemoryViolation::BufferUnderflow);}for(const auto& b:quarantine_)if(!freed_pattern_intact(b)){ok=false;record_violation(MemoryViolation::UseAfterFree);}return ok;}
MemorySafetyStats GuardedAllocator::stats()const noexcept{std::lock_guard l(mutex_);auto s=stats_;s.live_allocations=live_.size();s.live_bytes=live_bytes_;s.quarantined_allocations=quarantine_.size();s.quarantined_bytes=quarantine_bytes_;return s;}
void GuardedAllocator::set_quarantine_limit(std::size_t n)noexcept{
 {
  std::lock_guard lock(mutex_);
  quarantine_limit_=n;
 }
 for(;;){
  Block retired{};
  {
   std::lock_guard lock(mutex_);
   if(quarantine_.empty()||quarantine_bytes_<=quarantine_limit_)break;
   retired=take_oldest();
   stats_.quarantined_allocations=quarantine_.size();
   stats_.quarantined_bytes=quarantine_bytes_;
  }
  upstream_.deallocate(retired.raw,retired.total,retired.alignment);
 }
}
void GuardedAllocator::drain_quarantine()noexcept{
 for(;;){
  Block retired{};
  {
   std::lock_guard lock(mutex_);
   if(quarantine_.empty()){
    stats_.quarantined_allocations=0;
    stats_.quarantined_bytes=0;
    break;
   }
   retired=take_oldest();
   stats_.quarantined_allocations=quarantine_.size();
   stats_.quarantined_bytes=quarantine_bytes_;
  }
  upstream_.deallocate(retired.raw,retired.total,retired.alignment);
 }
}

PoolAllocator::PoolAllocator(std::size_t block_size, std::size_t blocks)
    : upstream_(&owned_allocator_) {
    initialize(block_size, blocks);
}

PoolAllocator::PoolAllocator(std::size_t block_size, std::size_t blocks,
                             IAllocator& upstream)
    : upstream_(&upstream) {
    initialize(block_size, blocks);
}

void PoolAllocator::initialize(std::size_t block_size, std::size_t blocks) {
    constexpr auto alignment = alignof(std::max_align_t);
    block_size_ = std::max(block_size, sizeof(Node));
    if (block_size_ > std::numeric_limits<std::size_t>::max() - (alignment - 1))
        throw std::bad_alloc();
    block_size_ = (block_size_ + alignment - 1) & ~(alignment - 1);
    if (blocks && block_size_ > std::numeric_limits<std::size_t>::max() / blocks)
        throw std::bad_alloc();
    const auto bytes = block_size_ * blocks;
    if (blocks > std::numeric_limits<std::size_t>::max() - bytes)
        throw std::bad_alloc();

    capacity_ = blocks;
    available_ = blocks;
    metadata_bytes_ = blocks;
    if (!blocks) return;
    try {
        in_use_ = static_cast<std::uint8_t*>(
            upstream_->allocate(metadata_bytes_, alignof(std::uint8_t)));
        if (!in_use_) throw std::bad_alloc();
        std::fill(in_use_, in_use_ + metadata_bytes_, std::uint8_t{0});

        storage_ = static_cast<std::byte*>(upstream_->allocate(bytes, alignment));
        if (!storage_) throw std::bad_alloc();
    } catch (...) {
        if (storage_) {
            upstream_->deallocate(storage_, bytes, alignment);
            storage_ = nullptr;
        }
        if (in_use_) {
            upstream_->deallocate(in_use_, metadata_bytes_, alignof(std::uint8_t));
            in_use_ = nullptr;
        }
        throw;
    }

    for (std::size_t i = 0; i < blocks; ++i) {
        auto* node = reinterpret_cast<Node*>(storage_ + i * block_size_);
        node->next = free_;
        free_ = node;
    }
}

PoolAllocator::~PoolAllocator() {
    if (storage_) {
        upstream_->deallocate(storage_, block_size_ * capacity_,
                              alignof(std::max_align_t));
    }
    if (in_use_) {
        upstream_->deallocate(in_use_, metadata_bytes_, alignof(std::uint8_t));
    }
}

void* PoolAllocator::allocate(std::size_t bytes, std::size_t alignment) {
    if (!bytes || !alignment || bytes > block_size_ ||
        alignment > alignof(std::max_align_t) ||
        (alignment & (alignment - 1))) return nullptr;

    std::lock_guard lock(mutex_);
    if (!free_) {
        if (acquire_failures_ != std::numeric_limits<std::uint64_t>::max())
            ++acquire_failures_;
        return nullptr;
    }

    auto* node = free_;
    free_ = node->next;
    const auto index =
        (reinterpret_cast<std::byte*>(node) - storage_) / block_size_;
    in_use_[index] = 1;
    --available_;
    const auto used = capacity_ - available_;
    if (used > peak_used_) peak_used_ = used;
    return node;
}

void PoolAllocator::deallocate(void* pointer, std::size_t, std::size_t) noexcept {
    if (!pointer || !storage_) return;
    const auto base = reinterpret_cast<std::uintptr_t>(storage_);
    const auto value = reinterpret_cast<std::uintptr_t>(pointer);
    const auto bytes = block_size_ * capacity_;
    if (base > std::numeric_limits<std::uintptr_t>::max() - bytes ||
        value < base || value >= base + bytes ||
        (value - base) % block_size_) return;

    std::lock_guard lock(mutex_);
    const auto index = (value - base) / block_size_;
    if (!in_use_[index]) return;
    in_use_[index] = 0;
    auto* node = static_cast<Node*>(pointer);
    node->next = free_;
    free_ = node;
    ++available_;
}

std::size_t PoolAllocator::available() const noexcept {
    std::lock_guard lock(mutex_);
    return available_;
}

PoolAllocator::Snapshot PoolAllocator::snapshot() const noexcept {
    std::lock_guard lock(mutex_);
    return {block_size_, capacity_, available_, capacity_ - available_, peak_used_,
            acquire_failures_, block_size_ * capacity_ + metadata_bytes_, metadata_bytes_,
            block_size_ * (capacity_ - available_), block_size_ * peak_used_};
}
} // namespace Engine
