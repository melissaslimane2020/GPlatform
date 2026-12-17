#pragma once

#include "Engine/Memory/Allocator.hpp"

#include <cstddef>
#include <mutex>
#include <new>

namespace Engine {

class LinearArena {
    HeapAllocator owned_allocator_;
    IAllocator* allocator_{};
    std::byte* storage_{};
    std::size_t capacity_{};
    std::size_t offset_{};
    mutable std::mutex mutex_;

public:
    explicit LinearArena(std::size_t bytes);
    LinearArena(std::size_t bytes, IAllocator& upstream);
    ~LinearArena();

    LinearArena(const LinearArena&) = delete;
    LinearArena& operator=(const LinearArena&) = delete;

    void* allocate(std::size_t bytes,
                   std::size_t alignment = alignof(std::max_align_t));

    template<class T, class... Args>
    T* create(Args&&... args) {
        void* storage = allocate(sizeof(T), alignof(T));
        return storage ? ::new (storage) T(static_cast<Args&&>(args)...) : nullptr;
    }

    void reset() noexcept;
    std::size_t capacity() const noexcept { return capacity_; }
    std::size_t used() const noexcept;
    std::size_t remaining() const noexcept;
};

} // namespace Engine
