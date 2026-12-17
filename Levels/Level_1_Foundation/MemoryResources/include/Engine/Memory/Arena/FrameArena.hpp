#pragma once

#include "Engine/Memory/LinearArena.hpp"

#include <cstdint>
#include <limits>
#include <mutex>
#include <new>
#include <utility>

namespace Engine {

// A monotonic allocator whose storage is reclaimed at the next frame boundary.
// Objects with non-trivial destructors must be destroyed by the caller before
// begin_frame() invalidates their storage.
class FrameArena final {
    LinearArena arena_;
    mutable std::mutex mutex_;
    std::uint64_t frame_index_{};

public:
    explicit FrameArena(std::size_t capacity) : arena_(capacity) {}
    FrameArena(std::size_t capacity, IAllocator& upstream)
        : arena_(capacity, upstream) {}
    FrameArena(const FrameArena&) = delete;
    FrameArena& operator=(const FrameArena&) = delete;

    void begin_frame() noexcept {
        std::lock_guard lock(mutex_);
        arena_.reset();
        if (frame_index_ == std::numeric_limits<std::uint64_t>::max()) {
            frame_index_ = 1;
        } else {
            ++frame_index_;
        }
    }

    void* allocate(std::size_t bytes,
                   std::size_t alignment = alignof(std::max_align_t)) {
        std::lock_guard lock(mutex_);
        return arena_.allocate(bytes, alignment);
    }

    template<class T, class... Args>
    T* create(Args&&... args) {
        std::lock_guard lock(mutex_);
        void* storage = arena_.allocate(sizeof(T), alignof(T));
        return storage ? ::new (storage) T(std::forward<Args>(args)...) : nullptr;
    }

    std::uint64_t frame_index() const noexcept {
        std::lock_guard lock(mutex_);
        return frame_index_;
    }

    std::size_t used() const noexcept { return arena_.used(); }
    std::size_t capacity() const noexcept { return arena_.capacity(); }
};

} // namespace Engine
