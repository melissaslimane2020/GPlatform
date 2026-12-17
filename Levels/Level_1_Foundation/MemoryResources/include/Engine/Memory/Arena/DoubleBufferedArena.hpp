#pragma once

#include "Engine/Memory/LinearArena.hpp"

#include <cstdint>
#include <limits>
#include <mutex>
#include <new>
#include <utility>

namespace Engine {

// Alternates allocations between two frame regions. begin_frame() resets the
// region being reused. The caller must ensure that the previous use of that
// region (for example, GPU work referencing it) has completed before reuse.
class DoubleBufferedArena final {
    LinearArena first_;
    LinearArena second_;
    mutable std::mutex mutex_;
    unsigned active_{};
    std::uint64_t frame_index_{};

    LinearArena& active_buffer() noexcept {
        return active_ == 0 ? first_ : second_;
    }

    const LinearArena& active_buffer() const noexcept {
        return active_ == 0 ? first_ : second_;
    }

public:
    explicit DoubleBufferedArena(std::size_t capacity_per_buffer)
        : first_(capacity_per_buffer), second_(capacity_per_buffer) {}

    DoubleBufferedArena(std::size_t capacity_per_buffer, IAllocator& upstream)
        : first_(capacity_per_buffer, upstream), second_(capacity_per_buffer, upstream) {}
    DoubleBufferedArena(const DoubleBufferedArena&) = delete;
    DoubleBufferedArena& operator=(const DoubleBufferedArena&) = delete;

    void begin_frame() noexcept {
        std::lock_guard lock(mutex_);
        active_ ^= 1u;
        active_buffer().reset();
        if (frame_index_ == std::numeric_limits<std::uint64_t>::max()) {
            frame_index_ = 1;
        } else {
            ++frame_index_;
        }
    }

    void* allocate(std::size_t bytes,
                   std::size_t alignment = alignof(std::max_align_t)) {
        std::lock_guard lock(mutex_);
        return active_buffer().allocate(bytes, alignment);
    }

    template<class T, class... Args>
    T* create(Args&&... args) {
        std::lock_guard lock(mutex_);
        void* storage = active_buffer().allocate(sizeof(T), alignof(T));
        return storage ? ::new (storage) T(std::forward<Args>(args)...) : nullptr;
    }

    std::uint64_t frame_index() const noexcept {
        std::lock_guard lock(mutex_);
        return frame_index_;
    }

    std::size_t used() const noexcept {
        std::lock_guard lock(mutex_);
        return active_buffer().used();
    }

    std::size_t capacity_per_buffer() const noexcept {
        return first_.capacity();
    }
};

} // namespace Engine
