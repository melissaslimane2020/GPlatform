#pragma once

#include "Engine/Memory/Allocator.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <limits>
#include <stdexcept>
#include <new>

namespace Engine {

class StackArena final {
    HeapAllocator owned_allocator_;
    IAllocator* allocator_{};
    std::byte* storage_{};
    std::size_t capacity_{};
    std::size_t offset_{};
    const std::uint64_t identity_{NextIdentity()};
    std::uint64_t generation_{1};
    inline static std::atomic<std::uint64_t> next_identity_{1};
    mutable std::mutex mutex_;

    static std::uint64_t NextIdentity() {
        auto identity = next_identity_.load(std::memory_order_relaxed);
        for (;;) {
            if (identity == 0)
                throw std::overflow_error("StackArena identity space exhausted");
            const auto next = identity == std::numeric_limits<std::uint64_t>::max()
                ? 0 : identity + 1;
            if (next_identity_.compare_exchange_weak(identity, next,
                std::memory_order_relaxed, std::memory_order_relaxed))
                return identity;
        }
    }

public:
    struct Marker { std::size_t offset{}; std::uint64_t arena_identity{}; std::uint64_t generation{}; };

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
        return {offset_, identity_, generation_};
    }

    bool rewind(Marker marker) noexcept {
        std::lock_guard lock(mutex_);
        if (marker.arena_identity != identity_ || marker.generation == 0 ||
            marker.generation != generation_ || marker.offset > offset_) return false;
        offset_ = marker.offset;
        return true;
    }

    void reset() noexcept {
        std::lock_guard lock(mutex_);
        offset_ = 0;
        if (generation_ != std::numeric_limits<std::uint64_t>::max()) ++generation_;
        else generation_ = 0;
    }

    std::size_t used() const noexcept {
        std::lock_guard lock(mutex_);
        return offset_;
    }

    std::size_t capacity() const noexcept { return capacity_; }
};

} // namespace Engine
