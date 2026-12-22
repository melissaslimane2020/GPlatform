#pragma once

#include <compare>
#include <cstdint>

namespace GPlatform::Foundation {

// Numeric compatibility version; parsing/formatting and compatibility policy
// belong to the format or subsystem that owns a particular version.
struct Version final {
    std::uint32_t major{0};
    std::uint32_t minor{0};
    std::uint32_t patch{0};

    friend constexpr auto operator<=>(const Version&, const Version&) noexcept = default;
};

} // namespace GPlatform::Foundation
