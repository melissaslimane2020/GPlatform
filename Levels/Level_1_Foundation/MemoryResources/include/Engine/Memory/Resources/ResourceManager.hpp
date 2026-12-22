#pragma once

#include "Engine/Memory/MemoryErrors.hpp"
#include "Engine/Memory/PmrMemoryResource.hpp"
#include "Engine/Memory/MemoryConfig.hpp"
#include "Engine/Memory/Ownership/ResourceHandle.hpp"
#include "Engine/Memory/Ownership/ResourceRef.hpp"

#include <memory>
#include <cstddef>
#include <memory_resource>
#include <new>
#include <limits>
#include <cstdint>
#include <mutex>
#include <typeindex>
#include <vector>
#include <utility>

namespace Engine {

template<class T>
class SharedMemoryResourceAllocator final {
    template<class> friend class SharedMemoryResourceAllocator;
    std::shared_ptr<std::pmr::memory_resource> resource_;

public:
    using value_type = T;

    explicit SharedMemoryResourceAllocator(
        std::shared_ptr<std::pmr::memory_resource> resource)
        : resource_(std::move(resource)) {
        if (!resource_)
            throw AllocationError("SharedMemoryResourceAllocator requires a non-null resource");
    }

    template<class U>
    SharedMemoryResourceAllocator(
        const SharedMemoryResourceAllocator<U>& other) noexcept
        : resource_(other.resource_) {}

    T* allocate(std::size_t count) {
        if (count > std::numeric_limits<std::size_t>::max() / sizeof(T))
            throw std::bad_array_new_length();
        return static_cast<T*>(resource_->allocate(count * sizeof(T), alignof(T)));
    }

    void deallocate(T* pointer, std::size_t count) noexcept {
        resource_->deallocate(pointer, count * sizeof(T), alignof(T));
    }

    template<class U>
    bool operator==(const SharedMemoryResourceAllocator<U>& other) const noexcept {
        return resource_.get() == other.resource_.get();
    }
};

class ResourceManager final {
public:
    static constexpr std::size_t DefaultMemoryBudgetBytes = 256u * 1024u * 1024u;

private:
    static constexpr std::uint32_t InvalidIndex = UINT32_MAX;

    struct Slot {
        std::shared_ptr<void> object;
        std::type_index type{typeid(void)};
        ResourceGeneration generation{1};
        std::uint32_t next_free{InvalidIndex};
    };

    struct DefaultResourceDomain final {
        HeapAllocator heap;
        EngineResourceGovernor governor;
        GovernedAllocator allocator;
        PmrMemoryResource resource;
        explicit DefaultResourceDomain(std::size_t budget)
            : governor(budget), allocator(heap,governor,"resource-registry"), resource(allocator) {
            if(!governor.set_category_limit("resource-registry",budget))
                throw AllocationError("ResourceManager could not configure its governed PMR budget");
        }
    };
    static std::shared_ptr<DefaultResourceDomain> default_resource_domain(){
        static auto domain=std::make_shared<DefaultResourceDomain>(DefaultMemoryBudgetBytes);
        return domain;
    }
    static std::shared_ptr<std::pmr::memory_resource> resource_for_budget(std::size_t budget){
        auto domain=std::make_shared<DefaultResourceDomain>(budget);
        return std::shared_ptr<std::pmr::memory_resource>(domain,&domain->resource);
    }
    static std::shared_ptr<std::pmr::memory_resource> resource_for_config(const MemoryConfig&config,std::shared_ptr<std::pmr::memory_resource> resource){
        if(!config.valid())throw AllocationError("invalid MemoryConfig for ResourceManager");
        return resource?std::move(resource):resource_for_budget(config.global_budget);
    }
    static std::shared_ptr<std::pmr::memory_resource> default_resource(){
        auto domain=default_resource_domain();
        return std::shared_ptr<std::pmr::memory_resource>(domain,&domain->resource);
    }

    const std::uint64_t registry_id_;
    const std::size_t max_resource_count_;
    std::shared_ptr<std::pmr::memory_resource> memory_resource_owner_;
    std::pmr::vector<Slot> slots_;
    std::uint32_t free_head_{InvalidIndex};
    std::size_t live_count_{};
    bool destroying_{};
    mutable std::mutex mutex_;

public:
    explicit ResourceManager(std::size_t max_resource_count =
        static_cast<std::size_t>(UINT32_MAX),
        std::shared_ptr<std::pmr::memory_resource> memory_resource = {})
        : registry_id_(NextResourceRegistryId()),
          max_resource_count_(max_resource_count),
          memory_resource_owner_(memory_resource ? std::move(memory_resource) : default_resource()),
          slots_(memory_resource_owner_.get()) {
        if (registry_id_ == 0) {
            throw AllocationError("resource registry identity space exhausted");
        }
        if (max_resource_count_ > static_cast<std::size_t>(UINT32_MAX)) {
            throw AllocationError("maximum resource count exceeds handle index capacity");
        }
    }

    explicit ResourceManager(const MemoryConfig& config,
        std::shared_ptr<std::pmr::memory_resource> memory_resource = {})
        : ResourceManager(config.max_resource_count, resource_for_config(config,std::move(memory_resource))) {}

    static EngineResourceGovernor::Snapshot default_resource_snapshot(){
        return default_resource_domain()->governor.snapshot();
    }

    ~ResourceManager() {
        // Destroy user resources before mutex_ and the PMR owner begin member
        // teardown. Resource destructors may re-enter read-only registry APIs.
        std::pmr::vector<Slot> retired(memory_resource_owner_.get());
        {
            std::lock_guard lock(mutex_);
            destroying_ = true;
            retired.swap(slots_);
            live_count_ = 0;
            free_head_ = InvalidIndex;
        }
    }

    std::uint64_t registry_id() const noexcept { return registry_id_; }
    ResourceManager(const ResourceManager&) = delete;
    ResourceManager& operator=(const ResourceManager&) = delete;

    template<class T, class... Args>
    ResourceHandle<T> create(Args&&... args) {
        auto object = std::allocate_shared<T>(
            SharedMemoryResourceAllocator<T>{memory_resource_owner_},
            std::forward<Args>(args)...);
        std::lock_guard lock(mutex_);
        if (destroying_) {
            throw AllocationError("resource registry is shutting down");
        }
        if (live_count_ >= max_resource_count_) {
            throw AllocationError("resource registry capacity exhausted");
        }

        std::uint32_t index;
        if (free_head_ == InvalidIndex) {
            if (slots_.size() >= UINT32_MAX) {
                throw AllocationError("resource index space exhausted");
            }
            index = static_cast<std::uint32_t>(slots_.size());
            slots_.emplace_back();
        } else {
            index = free_head_;
            free_head_ = slots_[index].next_free;
            slots_[index].next_free = InvalidIndex;
        }

        auto& slot = slots_[index];
        slot.object = std::move(object);
        slot.type = std::type_index(typeid(T));
        ++live_count_;
        if (slot.generation == InvalidResourceGeneration) {
            slot.generation = 1;
        }
        return {index, slot.generation, registry_id_};
    }

    template<class T>
    std::shared_ptr<T> get(ResourceHandle<T> handle) const {
        std::lock_guard lock(mutex_);
        if (!handle || handle.registry_id != registry_id_ || handle.index >= slots_.size())
            return {};

        const auto& slot = slots_[handle.index];
        if (!slot.object || slot.generation != handle.generation ||
            slot.type != std::type_index(typeid(T))) return {};
        return std::static_pointer_cast<T>(slot.object);
    }

    template<class T>
    ResourceRef<T> acquire(ResourceHandle<T> handle) const {
        return ResourceRef<T>(handle, get(handle));
    }

    template<class T>
    WeakResourceRef<T> weak(ResourceHandle<T> handle) const {
        return WeakResourceRef<T>(handle, get(handle));
    }

    template<class T>
    ResourceLease<T> lease(ResourceHandle<T> handle) const {
        return ResourceLease<T>(acquire(handle));
    }

    template<class T>
    bool destroy(ResourceHandle<T> handle) {
        std::shared_ptr<void> retired;
        {
            std::lock_guard lock(mutex_);
            if (!handle || handle.registry_id != registry_id_ || handle.index >= slots_.size())
                return false;

            auto& slot = slots_[handle.index];
            if (!slot.object || slot.generation != handle.generation ||
                slot.type != std::type_index(typeid(T))) return false;

            retired = std::move(slot.object);
            slot.type = std::type_index(typeid(void));
            --live_count_;
            if (slot.generation == std::numeric_limits<ResourceGeneration>::max()) {
                slot.generation = InvalidResourceGeneration;
                slot.next_free = InvalidIndex;
            } else {
                ++slot.generation;
                slot.next_free = free_head_;
                free_head_ = handle.index;
            }
        }
        return true;
    }

    std::size_t live_count() const noexcept {
        std::lock_guard lock(mutex_);
        return live_count_;
    }

    std::size_t max_resource_count() const noexcept { return max_resource_count_; }

    std::shared_ptr<std::pmr::memory_resource> memory_resource_owner() const noexcept {
        return memory_resource_owner_;
    }
};

} // namespace Engine
