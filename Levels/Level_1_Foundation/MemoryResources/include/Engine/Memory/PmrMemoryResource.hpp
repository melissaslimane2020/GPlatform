#pragma once

#include "Engine/Memory/Allocator.hpp"

#include <memory>
#include <memory_resource>
#include <new>
#include <stdexcept>
#include <utility>

namespace Engine {

// Adapts an Engine allocator to standard C++ PMR containers. The reference
// constructor requires the allocator to outlive this resource; the shared
// constructor retains allocator ownership.
class PmrMemoryResource final : public std::pmr::memory_resource {
    std::shared_ptr<IAllocator> owned_allocator_;
    IAllocator* allocator_{};

    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        if (void* pointer = allocator_->allocate(bytes, alignment)) return pointer;
        throw std::bad_alloc{};
    }

    void do_deallocate(void* pointer, std::size_t bytes,
                       std::size_t alignment) override {
        allocator_->deallocate(pointer, bytes, alignment);
    }

    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        if(this==&other)return true;
        const auto* peer=dynamic_cast<const PmrMemoryResource*>(&other);
        return peer&&allocator_==peer->allocator_;
    }

public:
    explicit PmrMemoryResource(IAllocator& allocator) noexcept
        : allocator_(&allocator) {}

    explicit PmrMemoryResource(std::shared_ptr<IAllocator> allocator)
        : owned_allocator_(std::move(allocator)), allocator_(owned_allocator_.get()) {
        if (!allocator_) {
            throw std::invalid_argument("PMR allocator owner must not be null");
        }
    }
};

} // namespace Engine
