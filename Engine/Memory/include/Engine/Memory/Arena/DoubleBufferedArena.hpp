#pragma once

#include "Engine/Memory/LinearArena.hpp"

#include <cstdint>
#include <limits>
#include <mutex>
#include <utility>

namespace Engine {

// Alternates allocations between two frame regions. begin_frame() resets the
// region being reused. The caller must ensure that the previous use of that
// region (for example, GPU work referencing it) has completed before reuse.
class DoubleBufferedArena final {
    LinearArena buffers_[2];
    mutable std::mutex mutex_;
    unsigned active_{};
    std::uint64_t frame_index_{};

public:
    explicit DoubleBufferedArena(std::size_t capacity_per_buffer)
        : buffers_{LinearArena(capacity_per_buffer), LinearArena(capacity_per_buffer)} {}
    DoubleBufferedArena(const DoubleBufferedArena&) = delete;
    DoubleBufferedArena& operator=(const DoubleBufferedArena&) = delete;

    void begin_frame() noexcept {
        std::lock_guard lock(mutex_);
        active_ ^= 1u;
        buffers_[active_].reset();
        if (frame_index_ == std::numeric_limits<std::uint64_t>::max()) {
            frame_index_ = 1;
        } else {
            ++frame_index_;
        }
    }

    void* allocate(std::size_t bytes,
                   std::size_t alignment = alignof(std::max_align_t)) {
        std::lock_guard lock(mutex_);
        return buffers_[active_].allocate(bytes, alignment);
    }

    template<class T, class... Args>
    T* create(Args&&... args) {
        void* storage = allocate(sizeof(T), alignof(T));
        return storage ? ::new (storage) T(std::forward<Args>(args)...) : nullptr;
    }

    std::uint64_t frame_index() const noexcept {
        std::lock_guard lock(mutex_);
        return frame_index_;
    }

    std::size_t used() const noexcept {
        std::lock_guard lock(mutex_);
        return buffers_[active_].used();
    }

    std::size_t capacity_per_buffer() const noexcept {
        return buffers_[0].capacity();
    }
};

} // namespace Engine
