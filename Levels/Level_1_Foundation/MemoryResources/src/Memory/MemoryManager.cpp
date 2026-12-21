#include "Engine/Memory/MemoryManager.hpp"
#include <exception>
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <new>
#include <bit>
#include <chrono>
namespace Engine {
void MemoryManager::LatencyHistogram::observe(std::uint64_t nanoseconds) noexcept {
 const auto raw_bucket = nanoseconds == 0 ? 0u : std::bit_width(nanoseconds);
 const auto bucket = static_cast<std::size_t>(raw_bucket >= 64 ? 63 : raw_bucket);
 auto increment = [](std::atomic<std::uint64_t>& value) noexcept {
  auto current = value.load(std::memory_order_relaxed);
  while(current != std::numeric_limits<std::uint64_t>::max() &&
        !value.compare_exchange_weak(current,current+1,
         std::memory_order_relaxed,std::memory_order_relaxed)) {}
 };
 increment(buckets[bucket]);
 increment(samples);
 auto current = total_nanoseconds.load(std::memory_order_relaxed);
 while(nanoseconds <= std::numeric_limits<std::uint64_t>::max()-current &&
       !total_nanoseconds.compare_exchange_weak(current,current+nanoseconds,
        std::memory_order_relaxed,std::memory_order_relaxed)) {}
 if(nanoseconds > std::numeric_limits<std::uint64_t>::max()-current)
  total_nanoseconds.store(std::numeric_limits<std::uint64_t>::max(),std::memory_order_relaxed);
}

MemoryManager::LatencyPercentiles
MemoryManager::LatencyHistogram::snapshot() const noexcept {
 LatencyPercentiles result;
 result.samples = samples.load(std::memory_order_relaxed);
 result.total_nanoseconds = total_nanoseconds.load(std::memory_order_relaxed);
 auto percentile = [this,result](std::uint64_t percent) noexcept {
  if(result.samples == 0) return std::uint64_t{0};
  const auto target = (result.samples / 100) * percent +
      ((result.samples % 100) * percent + 99) / 100;
  std::uint64_t accumulated = 0;
  for(std::size_t i=0;i<buckets.size();++i) {
   const auto count = buckets[i].load(std::memory_order_relaxed);
   if(count > std::numeric_limits<std::uint64_t>::max()-accumulated)
    accumulated = std::numeric_limits<std::uint64_t>::max();
   else accumulated += count;
   if(accumulated >= target)
    return i >= 63 ? std::numeric_limits<std::uint64_t>::max()
                   : (std::uint64_t{1} << i);
  }
  return std::numeric_limits<std::uint64_t>::max();
 };
 result.p50_nanoseconds = percentile(50);
 result.p95_nanoseconds = percentile(95);
 result.p99_nanoseconds = percentile(99);
 return result;
}
MemoryManager::MemoryManager(std::size_t limit)
 :MemoryManager(MemoryConfig{limit}){}

MemoryManager::MemoryManager(const MemoryConfig& config)
 :governor_(config.global_budget),governed_(heap_,governor_,"general"),
  tracked_(governed_),default_arena_size_(config.default_arena_size){
 if(!config.valid())throw std::invalid_argument("MemoryConfig exceeds the ResourceHandle index capacity");
 if(!governor_.set_category_limit("general",config.global_budget))
  throw std::logic_error("Failed to initialize general memory quota");
}
bool MemoryManager::begin_operation() noexcept {
 if(state_.load(std::memory_order_acquire)!=State::Running)return false;
 auto active=active_operations_.load(std::memory_order_relaxed);
 for(;;){
  if(active==std::numeric_limits<std::uint64_t>::max())return false;
  if(active_operations_.compare_exchange_weak(active,active+1,
      std::memory_order_acq_rel,std::memory_order_relaxed))break;
 }
 if(state_.load(std::memory_order_acquire)==State::Running)return true;
 end_operation();
 return false;
}
bool MemoryManager::begin_cleanup_operation() noexcept {
 if(state_.load(std::memory_order_acquire)==State::Stopped)return false;
 auto active=active_operations_.load(std::memory_order_relaxed);
 for(;;){
  if(active==std::numeric_limits<std::uint64_t>::max())return false;
  if(active_operations_.compare_exchange_weak(active,active+1,
      std::memory_order_acq_rel,std::memory_order_relaxed))break;
 }
 if(state_.load(std::memory_order_acquire)!=State::Stopped)return true;
 end_operation();
 return false;
}
void MemoryManager::end_operation() noexcept {
 if(active_operations_.fetch_sub(1,std::memory_order_acq_rel)==1){
  std::lock_guard lock(lifecycle_mutex_);
  lifecycle_cv_.notify_all();
 }
}
bool MemoryManager::Shutdown() noexcept {
 State expected=State::Running;
 if(state_.compare_exchange_strong(expected,State::Stopping,
      std::memory_order_acq_rel,std::memory_order_acquire)){
  std::unique_lock lock(lifecycle_mutex_);
  lifecycle_cv_.wait(lock,[this]{
   return active_operations_.load(std::memory_order_acquire)==0;
  });
  state_.store(State::Stopped,std::memory_order_release);
  lock.unlock();
  lifecycle_cv_.notify_all();
  return true;
 }
 if(expected==State::Stopped)return true;
 std::unique_lock lock(lifecycle_mutex_);
 lifecycle_cv_.wait(lock,[this]{
  return state_.load(std::memory_order_acquire)==State::Stopped;
 });
 return true;
}
MemoryManager::~MemoryManager(){
 Shutdown();
 for(const auto& [name,entry]:pools_){
  (void)name;
  if(entry.allocator && entry.allocator->snapshot().in_use_blocks!=0)std::terminate();
 }
 std::unordered_map<void*,CategorizedAllocation> retired;
 {
  std::lock_guard l(categorized_mutex_);
  retired.swap(categorized_live_);
 }
 for(const auto& [p,a]:retired)heap_.deallocate(p,a.record.bytes,a.record.alignment);
}
void* MemoryManager::allocate(std::size_t bytes,std::size_t alignment){
 const bool measure=diagnostics_enabled();
 const auto started=measure?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
 OperationGuard operation(*this);
 void* result=operation?tracked_.allocate(bytes,alignment):nullptr;
 if(!result){auto current=allocation_failures_.load(std::memory_order_relaxed);while(current!=std::numeric_limits<std::uint64_t>::max()&&!allocation_failures_.compare_exchange_weak(current,current+1,std::memory_order_relaxed)){} }
 if(measure){const auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-started).count();allocation_latency_.observe(elapsed<0?0:static_cast<std::uint64_t>(elapsed));}
 return result;
}
bool MemoryManager::set_global_limit(std::size_t bytes)noexcept{
 OperationGuard operation(*this);
 if(!operation||!governor_.set_global_limit(bytes))return false;
 return governor_.set_category_limit("general",bytes);
}
bool MemoryManager::set_category_limit(std::string category,std::size_t bytes){
 OperationGuard operation(*this);
 return operation&&governor_.set_category_limit(std::move(category),bytes);
}
bool MemoryManager::set_category_reserved_quota(std::string category,std::size_t bytes){
 OperationGuard operation(*this);
 return operation&&governor_.set_category_reserved_quota(std::move(category),bytes);
}
MemoryResult MemoryManager::create_pool(std::string name,std::size_t block,std::size_t count){
 OperationGuard operation(*this);
 if(!operation)return MemoryResult::failure(MemoryErrorCode::ShuttingDown,"MemoryManager is not accepting new resources",name);
 if(name.empty()||!block||!count)return MemoryResult::failure(MemoryErrorCode::InvalidArgument,"Pool name, block size and capacity must be non-zero");
 {std::lock_guard l(mutex_);if(pools_.contains(name))return MemoryResult::failure(MemoryErrorCode::AlreadyExists,"Pool already exists",name);}
 const std::size_t alignment=alignof(std::max_align_t);
 std::size_t normalized=std::max(block,sizeof(void*));
 if(normalized>std::numeric_limits<std::size_t>::max()-(alignment-1))return MemoryResult::failure(MemoryErrorCode::InvalidArgument,"Pool block alignment overflows size_t",name);
 normalized=(normalized+alignment-1)&~(alignment-1);
 if(normalized>std::numeric_limits<std::size_t>::max()/count)return MemoryResult::failure(MemoryErrorCode::InvalidArgument,"Pool capacity overflows size_t",name);
 const std::size_t backing_bytes=normalized*count;
 if (count > std::numeric_limits<std::size_t>::max() - backing_bytes)
  return MemoryResult::failure(MemoryErrorCode::InvalidArgument,"Pool metadata size overflows size_t",name);
 const std::size_t bytes=backing_bytes+count;
 const std::string category="pool:"+name;
 if(!governor_.set_category_limit(category,bytes))return MemoryResult::failure(MemoryErrorCode::InvalidArgument,"Pool quota cannot be reduced below active usage",name);
 auto reservation=governor_.try_reserve(category,bytes);
 if(!reservation)return MemoryResult::failure(MemoryErrorCode::BudgetExceeded,"Resource quota rejected pool backing storage",name);
 std::unique_ptr<PoolAllocator> p;
 try {
  p = std::make_unique<PoolAllocator>(block, count, heap_);
 } catch (const std::bad_alloc& error) {
  return MemoryResult::failure(MemoryErrorCode::OutOfMemory, error.what(), name);
 } catch (const std::exception& error) {
  return MemoryResult::failure(MemoryErrorCode::Internal, error.what(), name);
 }
 std::lock_guard l(mutex_);
 if(pools_.contains(name))return MemoryResult::failure(MemoryErrorCode::AlreadyExists,"Pool already exists",name);
 try {
  pools_.emplace(std::move(name),PoolEntry{std::move(reservation),std::move(p)});
 } catch (const std::bad_alloc& error) {
  return MemoryResult::failure(MemoryErrorCode::OutOfMemory, error.what(), name);
 } catch (const std::exception& error) {
  return MemoryResult::failure(MemoryErrorCode::Internal, error.what(), name);
 }
 return MemoryResult::success();
}
MemoryResult MemoryManager::create_arena(std::string name, std::size_t bytes) {
 OperationGuard operation(*this);
 if(!operation)return MemoryResult::failure(MemoryErrorCode::ShuttingDown,"MemoryManager is not accepting new resources",name);
 if (name.empty())
  return MemoryResult::failure(MemoryErrorCode::InvalidArgument, "Arena name must not be empty");
 if (bytes == 0) bytes = default_arena_size_;
 if (bytes == 0)
  return MemoryResult::failure(MemoryErrorCode::InvalidArgument, "Arena capacity must be non-zero");
 {
  std::lock_guard lock(mutex_);
  if (arenas_.contains(name))
   return MemoryResult::failure(MemoryErrorCode::AlreadyExists, "Arena already exists", name);
 }
 std::unique_ptr<LinearArena> created;
 try {
  created = std::make_unique<LinearArena>(bytes, tracked_);
 } catch (const std::bad_alloc& error) {
  return MemoryResult::failure(MemoryErrorCode::OutOfMemory, error.what(), name);
 } catch (const std::exception& error) {
  return MemoryResult::failure(MemoryErrorCode::Internal, error.what(), name);
 }
 std::lock_guard lock(mutex_);
 if (arenas_.contains(name))
  return MemoryResult::failure(MemoryErrorCode::AlreadyExists, "Arena already exists", name);
 try {
  arenas_.emplace(std::move(name), std::move(created));
 } catch (const std::bad_alloc& error) {
  return MemoryResult::failure(MemoryErrorCode::OutOfMemory, error.what(), name);
 } catch (const std::exception& error) {
  return MemoryResult::failure(MemoryErrorCode::Internal, error.what(), name);
 }
 return MemoryResult::success();
}

MemoryManager::ArenaLease MemoryManager::lease_arena(std::string_view name) noexcept {
 if(!begin_operation())return {};
 LinearArena* resource=nullptr;
 {
  std::lock_guard lock(mutex_);
  const auto it=arenas_.find(name);
  if(it!=arenas_.end())resource=it->second.get();
 }
 if(!resource){end_operation();return {};}
 return ArenaLease(this,resource);
}

MemoryManager::PoolLease MemoryManager::lease_pool(std::string_view name) noexcept {
 if(!begin_operation())return {};
 PoolAllocator* resource=nullptr;
 {
  std::lock_guard lock(mutex_);
  const auto it=pools_.find(name);
  if(it!=pools_.end())resource=it->second.allocator.get();
 }
 if(!resource){end_operation();return {};}
 return PoolLease(this,resource);
}

LinearArena* MemoryManager::arena(std::string_view name) noexcept {
 OperationGuard operation(*this);
 if(!operation)return nullptr;
 std::lock_guard lock(mutex_);
 auto it = arenas_.find(name);
 return it == arenas_.end() ? nullptr : it->second.get();
}

void* MemoryManager::allocate(std::string_view category,std::size_t bytes,std::size_t alignment){
 const bool measure=diagnostics_enabled();
 const auto started=measure?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
 auto record_latency=[&]() noexcept {
  if(measure){const auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-started).count();allocation_latency_.observe(elapsed<0?0:static_cast<std::uint64_t>(elapsed));}
 };
 auto fail=[&]() noexcept -> void* {
  auto current=allocation_failures_.load(std::memory_order_relaxed);
  while(current!=std::numeric_limits<std::uint64_t>::max() &&
        !allocation_failures_.compare_exchange_weak(current,current+1,std::memory_order_relaxed)) {}
  record_latency();
  return nullptr;
 };
 OperationGuard operation(*this);
 if(!operation||category.empty()||category=="general"||!bytes)return fail();
 auto reservation=governor_.try_reserve(category,bytes);
 if(!reservation)return fail();
 void* p=heap_.allocate(bytes,alignment);
 if(!p)return fail();
 bool inserted=false;
 try{
  std::lock_guard l(categorized_mutex_);
  auto result=categorized_live_.emplace(p,CategorizedAllocation{
   AllocationRecord{bytes,alignment},std::move(reservation)});
  inserted=result.second;
 }catch(...){heap_.deallocate(p,bytes,alignment);return fail();}
 if(!inserted){heap_.deallocate(p,bytes,alignment);return fail();}
 record_latency();
 return p;
}
void MemoryManager::deallocate(void* p)noexcept{
 if(!p)return;
 const bool measure=diagnostics_enabled();
 const auto started=measure?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
 const bool guarded=begin_cleanup_operation();
 CategorizedAllocation allocation;
 {std::lock_guard l(categorized_mutex_);auto i=categorized_live_.find(p);if(i!=categorized_live_.end()){allocation=std::move(i->second);categorized_live_.erase(i);}}
 if(allocation.reservation){heap_.deallocate(p,allocation.record.bytes,allocation.record.alignment);allocation.reservation.reset();}
 else tracked_.deallocate(p);
 if(guarded)end_operation();
 if(measure){const auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-started).count();deallocation_latency_.observe(elapsed<0?0:static_cast<std::uint64_t>(elapsed));}
}
MemoryManager::DiagnosticsSnapshot MemoryManager::diagnostics_snapshot() const {
 return {allocation_latency_.snapshot(),deallocation_latency_.snapshot(),
  allocation_failures_.load(std::memory_order_relaxed),live_allocations(),live_bytes(),
  peak_bytes(),governor_.snapshot()};
}
std::size_t MemoryManager::live_allocations()const{
 const auto tracked_count=tracked_.live_allocations();std::lock_guard l(categorized_mutex_);return tracked_count+categorized_live_.size();
}
std::size_t MemoryManager::live_bytes()const{
 std::size_t bytes=tracked_.live_bytes();std::lock_guard l(categorized_mutex_);for(const auto& [_,a]:categorized_live_)bytes+=a.record.bytes;return bytes;
}
std::vector<std::pair<void*,AllocationRecord>> MemoryManager::leaks()const{
 auto result=tracked_.leaks();std::lock_guard l(categorized_mutex_);result.reserve(result.size()+categorized_live_.size());for(const auto& [p,a]:categorized_live_)result.emplace_back(p,a.record);return result;
}
std::optional<MemoryManager::PoolSnapshot>
MemoryManager::pool_snapshot(std::string_view name) const {
 std::lock_guard lock(mutex_);
 auto it = pools_.find(name);
 if (it == pools_.end()) return std::nullopt;
 const auto stats = it->second.allocator->snapshot();
 return PoolSnapshot{it->first, stats.backing_bytes, stats.metadata_bytes,
  stats.capacity_blocks, stats.available_blocks, stats.in_use_blocks,
  stats.peak_in_use_blocks, stats.in_use_bytes, stats.peak_in_use_bytes,
  stats.acquire_failures};
}
PoolAllocator* MemoryManager::pool(std::string_view name)noexcept{
 OperationGuard operation(*this);
 if(!operation)return nullptr;
 std::lock_guard l(mutex_);
 auto i=pools_.find(name);
 return i==pools_.end()?nullptr:i->second.allocator.get();
}
void* MemoryManager::allocate_from_pool(std::string_view name,std::size_t n,std::size_t a)noexcept{
 OperationGuard operation(*this);
 if(!operation)return nullptr;
 PoolAllocator* allocator=nullptr;
 {std::lock_guard l(mutex_);auto i=pools_.find(name);if(i!=pools_.end())allocator=i->second.allocator.get();}
 return allocator?allocator->allocate(n,a):nullptr;
}
void MemoryManager::deallocate_to_pool(std::string_view name,void* p)noexcept{
 const bool guarded=begin_cleanup_operation();
 PoolAllocator* allocator=nullptr;
 {std::lock_guard l(mutex_);auto i=pools_.find(name);if(i!=pools_.end())allocator=i->second.allocator.get();}
 if(allocator)allocator->deallocate(p);
 if(guarded)end_operation();
}
}
