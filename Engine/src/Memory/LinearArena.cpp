#include "Engine/Memory/LinearArena.hpp"

#include <cstdint>
#include <limits>

namespace Engine {

LinearArena::LinearArena(std::size_t bytes)
    : storage_(bytes ? std::make_unique<std::byte[]>(bytes) : nullptr),
      capacity_(bytes) {}

void* LinearArena::allocate(std::size_t bytes, std::size_t alignment) {
    if (bytes == 0 || alignment == 0 || (alignment & (alignment - 1)) != 0) {
        return nullptr;
    }

    std::lock_guard lock(mutex_);
    if (!storage_ || offset_ > capacity_) {
        return nullptr;
    }

    const auto base = reinterpret_cast<std::uintptr_t>(storage_.get());
    if (base > std::numeric_limits<std::uintptr_t>::max() - offset_) {
        return nullptr;
    }

    const auto current = base + offset_;
    const auto alignment_mask = static_cast<std::uintptr_t>(alignment - 1);
    if (current > std::numeric_limits<std::uintptr_t>::max() - alignment_mask) {
        return nullptr;
    }

    const auto aligned = (current + alignment_mask) & ~alignment_mask;
    const auto padding = static_cast<std::size_t>(aligned - current);
    const auto remaining = capacity_ - offset_;

    if (padding > remaining || bytes > remaining - padding) {
        return nullptr;
    }

    offset_ += padding + bytes;
    return reinterpret_cast<void*>(aligned);
}

void LinearArena::reset() noexcept {
    std::lock_guard lock(mutex_);
    offset_ = 0;
}

std::size_t LinearArena::used() const noexcept {
    std::lock_guard lock(mutex_);
    return offset_;
}

std::size_t LinearArena::remaining() const noexcept {
    std::lock_guard lock(mutex_);
    return capacity_ - offset_;
}

} // namespace Engine
