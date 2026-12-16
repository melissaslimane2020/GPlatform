#pragma once
#include <compare>
#include <cstdint>
#include <limits>
#include <span>

namespace Engine {

// Signed Q16.16 arithmetic. Operations use only fixed-width integer math,
// explicit truncation toward zero, and saturation; no host libm or FP mode.
class DeterministicFixed16 final {
public:
    static constexpr std::int32_t FractionalBits = 16;
    static constexpr std::int32_t Scale = 1 << FractionalBits;
    constexpr DeterministicFixed16() noexcept = default;
    static constexpr DeterministicFixed16 from_raw(std::int32_t raw) noexcept {
        DeterministicFixed16 v; v.raw_ = raw; return v;
    }
    static constexpr DeterministicFixed16 from_integer(std::int32_t value) noexcept {
        const auto scaled = static_cast<std::int64_t>(value) * Scale;
        return from_raw(saturate(scaled));
    }
    static constexpr bool from_ratio(std::int32_t numerator, std::int32_t denominator,
                                     DeterministicFixed16& output) noexcept {
        if (denominator == 0) return false;
        const auto scaled = static_cast<std::int64_t>(numerator) * Scale;
        output = from_raw(saturate(scaled / denominator));
        return true;
    }
    constexpr std::int32_t raw() const noexcept { return raw_; }

    friend constexpr DeterministicFixed16 operator+(DeterministicFixed16 a,
                                                     DeterministicFixed16 b) noexcept {
        return from_raw(saturate(static_cast<std::int64_t>(a.raw_) + b.raw_));
    }
    friend constexpr DeterministicFixed16 operator-(DeterministicFixed16 a,
                                                     DeterministicFixed16 b) noexcept {
        return from_raw(saturate(static_cast<std::int64_t>(a.raw_) - b.raw_));
    }
    friend constexpr DeterministicFixed16 operator*(DeterministicFixed16 a,
                                                     DeterministicFixed16 b) noexcept {
        const auto product = static_cast<std::int64_t>(a.raw_) * b.raw_;
        return from_raw(saturate(product / Scale));
    }
    static constexpr bool try_divide(DeterministicFixed16 numerator,
                                     DeterministicFixed16 denominator,
                                     DeterministicFixed16& output) noexcept {
        if (denominator.raw_ == 0) return false;
        const auto scaled = static_cast<std::int64_t>(numerator.raw_) * Scale;
        output = from_raw(saturate(scaled / denominator.raw_));
        return true;
    }
    friend constexpr bool operator==(DeterministicFixed16, DeterministicFixed16) noexcept = default;
    friend constexpr auto operator<=>(DeterministicFixed16, DeterministicFixed16) noexcept = default;

    // Stable FNV-1a over each raw value encoded explicitly as four little-endian bytes.
    static constexpr std::uint64_t canonical_hash(std::span<const DeterministicFixed16> values) noexcept {
        std::uint64_t hash = 14695981039346656037ull;
        for (const auto value : values) {
            const auto bits = static_cast<std::uint32_t>(value.raw_);
            for (unsigned shift = 0; shift < 32; shift += 8) {
                hash ^= static_cast<std::uint8_t>(bits >> shift);
                hash *= 1099511628211ull;
            }
        }
        return hash;
    }

private:
    std::int32_t raw_{};
    static constexpr std::int32_t saturate(std::int64_t value) noexcept {
        return value > std::numeric_limits<std::int32_t>::max()
            ? std::numeric_limits<std::int32_t>::max()
            : value < std::numeric_limits<std::int32_t>::min()
                ? std::numeric_limits<std::int32_t>::min()
                : static_cast<std::int32_t>(value);
    }
};

} // namespace Engine
