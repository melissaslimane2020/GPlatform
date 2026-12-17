#pragma once

#include <cstddef>

namespace Engine {

class IAllocator {
public:
    virtual ~IAllocator() = default;
    virtual void* allocate(std::size_t bytes,
        std::size_t alignment = alignof(std::max_align_t)) = 0;
    virtual void deallocate(void* pointer, std::size_t bytes = 0,
        std::size_t alignment = alignof(std::max_align_t)) noexcept = 0;
};

} // namespace Engine
