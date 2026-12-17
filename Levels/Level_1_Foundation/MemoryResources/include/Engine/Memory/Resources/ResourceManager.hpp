#pragma once

#include "Engine/Memory/MemoryErrors.hpp"
#include "Engine/Memory/Ownership/ResourceHandle.hpp"
#include "Engine/Memory/Ownership/ResourceRef.hpp"

#include <memory>
#include <limits>
#include <cstdint>
#include <mutex>
#include <typeindex>
#include <vector>
#include <utility>

namespace Engine {

class ResourceManager final {
    struct Slot {
        std::shared_ptr<void> object;
        std::type_index type{typeid(void)};
        ResourceGeneration generation{1};
    };

    const std::uint64_t registry_id_;
    mutable std::mutex mutex_;
    std::vector<Slot> slots_;
    std::vector<std::uint32_t> free_;

public:
    ResourceManager() : registry_id_(NextResourceRegistryId()) {
        if (registry_id_ == 0) {
            throw AllocationError("resource registry identity space exhausted");
        }
    }

    std::uint64_t registry_id() const noexcept { return registry_id_; }
    ResourceManager(const ResourceManager&) = delete;
    ResourceManager& operator=(const ResourceManager&) = delete;

    template<class T, class... Args>
    ResourceHandle<T> create(Args&&... args) {
        auto object = std::make_shared<T>(std::forward<Args>(args)...);
        std::lock_guard lock(mutex_);

        std::uint32_t index;
        if (free_.empty()) {
            if (slots_.size() >= UINT32_MAX) {
                throw AllocationError("resource index space exhausted");
            }
            index = static_cast<std::uint32_t>(slots_.size());
            slots_.emplace_back();
        } else {
            index = free_.back();
            free_.pop_back();
        }

        auto& slot = slots_[index];
        slot.object = std::move(object);
        slot.type = std::type_index(typeid(T));
        if (slot.generation == InvalidResourceGeneration) {
            slot.generation = 1;
        }
        return {index, slot.generation, registry_id_};
    }

    template<class T>
    std::shared_ptr<T> get(ResourceHandle<T> handle) const {
        std::lock_guard lock(mutex_);
        if (!handle || handle.registry_id != registry_id_ || handle.index >= slots_.size()) {
            return {};
        }

        const auto& slot = slots_[handle.index];
        if (!slot.object ||
            slot.generation != handle.generation ||
            slot.type != std::type_index(typeid(T))) {
            return {};
        }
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
        // Keep the final strong reference outside the critical section so a
        // user-defined destructor can safely call back into ResourceManager.
        std::shared_ptr<void> retired;
        {
            std::lock_guard lock(mutex_);
            if (!handle || handle.registry_id != registry_id_ || handle.index >= slots_.size()) {
                return false;
            }

            auto& slot = slots_[handle.index];
            if (!slot.object ||
                slot.generation != handle.generation ||
                slot.type != std::type_index(typeid(T))) {
                return false;
            }

            retired = std::move(slot.object);
            slot.type = std::type_index(typeid(void));
            // Never wrap a generation back to an earlier value: a slot reaching
            // UINT32_MAX is retired permanently to prevent stale-handle ABA reuse.
            if (slot.generation == std::numeric_limits<ResourceGeneration>::max()) {
                slot.generation = InvalidResourceGeneration;
            } else {
                ++slot.generation;

                // If vector growth fails, the slot remains safely invalidated but
                // is not recycled. Do not let allocation failure corrupt the registry.
                try {
                    free_.push_back(handle.index);
                } catch (...) {
                }
            }
        }
        return true;
    }

    std::size_t live_count() const noexcept {
        std::lock_guard lock(mutex_);
        std::size_t count = 0;
        for (const auto& slot : slots_) {
            if (slot.object) {
                ++count;
            }
        }
        return count;
    }
};

} // namespace Engine
