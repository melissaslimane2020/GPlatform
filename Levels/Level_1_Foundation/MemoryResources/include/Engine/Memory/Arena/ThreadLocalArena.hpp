#pragma once

#include "Engine/Memory/LinearArena.hpp"

#include <new>
#include <thread>
#include <utility>

namespace Engine {

// A LinearArena instance permanently owned by the thread that constructs it.
// Use one instance per worker (commonly as a thread_local variable). Cross-thread
// allocation and reset are rejected instead of racing on frame-local storage.
class ThreadLocalArena final {
    LinearArena arena_;
    const std::thread::id owner_;

public:
    explicit ThreadLocalArena(std::size_t capacity)
        : arena_(capacity), owner_(std::this_thread::get_id()) {}

    ThreadLocalArena(std::size_t capacity, IAllocator& upstream)
        : arena_(capacity, upstream), owner_(std::this_thread::get_id()) {}

    ThreadLocalArena(const ThreadLocalArena&) = delete;
    ThreadLocalArena& operator=(const ThreadLocalArena&) = delete;

    bool is_owner_thread() const noexcept {
        return std::this_thread::get_id() == owner_;
    }

    void* allocate(std::size_t bytes,
                   std::size_t alignment = alignof(std::max_align_t)) {
        if (!is_owner_thread()) {
            return nullptr;
        }
        return arena_.allocate(bytes, alignment);
    }

    template<class T, class... Args>
    T* create(Args&&... args) {
        if (!is_owner_thread()) {
            return nullptr;
        }
        void* storage = arena_.allocate(sizeof(T), alignof(T));
        return storage ? ::new (storage) T(std::forward<Args>(args)...) : nullptr;
    }

    bool reset() noexcept {
        if (!is_owner_thread()) {
            return false;
        }
        arena_.reset();
        return true;
    }

    std::size_t used() const noexcept { return arena_.used(); }
    std::size_t capacity() const noexcept { return arena_.capacity(); }
};

} // namespace Engine
