#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

namespace Engine {

// Only settings consumed by the current implementation belong here.
// Diagnostics switches are intentionally absent until their behavior is wired.
struct MemoryConfig final {
    std::size_t global_budget{256u * 1024u * 1024u};
    std::size_t default_arena_size{4u * 1024u * 1024u};
    std::size_t max_resource_count{1u << 20};

    constexpr bool valid() const noexcept {
        return max_resource_count <=
            static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max());
    }
};

} // namespace Engine
