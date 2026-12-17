#pragma once

#include "Engine/Memory/Allocator.hpp"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <new>

namespace Engine {

class StackArena final {
    HeapAllocator owned_allocator_;
    IAllocator* allocator_{};
    std::byte* storage_{};
    std::size_t capacity_{};
    std::size_t offset_{};
    mutable std::mutex mutex_;

public:
    struct Marker { std::size_t offset{}; };

    explicit StackArena(std::size_t bytes)
        : allocator_(&owned_allocator_), capacity_(bytes) {
        if (bytes != 0) {
            storage_ = static_cast<std::byte*>(
                allocator_->allocate(bytes, alignof(std::max_align_t)));
            if (!storage_) throw std::bad_alloc();
        }
    }

    StackArena(std::size_t bytes, IAllocator& upstream)
        : allocator_(&upstream), capacity_(bytes) {
        if (bytes != 0) {
            storage_ = static_cast<std::byte*>(
                allocator_->allocate(bytes, alignof(std::max_align_t)));
            if (!storage_) throw std::bad_alloc();
        }
    }

    ~StackArena() {
        if (storage_) allocator_->deallocate(storage_, capacity_, alignof(std::max_align_t));
    }

    StackArena(const StackArena&) = delete;
    StackArena& operator=(const StackArena&) = delete;

    void* allocate(std::size_t bytes,
                   std::size_t alignment = alignof(std::max_align_t)) noexcept {
        if (!bytes || !alignment || (alignment & (alignment - 1))) return nullptr;
        std::lock_guard lock(mutex_);
        const auto base = reinterpret_cast<std::uintptr_t>(storage_);
        if (!storage_ || offset_ > capacity_ ||
            base > UINTPTR_MAX - offset_) return nullptr;
        const auto current = base + offset_;
        if (current > UINTPTR_MAX - (alignment - 1)) return nullptr;
        const auto aligned = (current + alignment - 1) &
            ~(static_cast<std::uintptr_t>(alignment) - 1);
        const auto padding = static_cast<std::size_t>(aligned - current);
        if (padding > capacity_ - offset_ ||
            bytes > capacity_ - offset_ - padding) return nullptr;
        offset_ += padding + bytes;
        return reinterpret_cast<void*>(aligned);
    }

    Marker mark() const noexcept {
        std::lock_guard lock(mutex_);
        return {offset_};
    }

    bool rewind(Marker marker) noexcept {
        std::lock_guard lock(mutex_);
        if (marker.offset > offset_) return false;
        offset_ = marker.offset;
        return true;
    }

    void reset() noexcept {
        std::lock_guard lock(mutex_);
        offset_ = 0;
    }

    std::size_t used() const noexcept {
        std::lock_guard lock(mutex_);
        return offset_;
    }

    std::size_t capacity() const noexcept { return capacity_; }
};

} // namespace Engine
