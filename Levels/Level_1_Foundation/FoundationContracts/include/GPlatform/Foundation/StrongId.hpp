#pragma once

#include <compare>
#include <concepts>
#include <functional>
#include <type_traits>

namespace GPlatform::Foundation {

// Tag must be a distinct, forward-declared type for each semantic identifier.
// The wrapper never generates IDs and never claims persistence/uniqueness.
template <class Tag, std::integral Rep = unsigned long long>
class StrongId final {
    static_assert(!std::same_as<std::remove_cv_t<Rep>, bool>);
public:
    using tag_type = Tag;
    using rep_type = Rep;

    constexpr StrongId() noexcept = default;
    explicit constexpr StrongId(Rep value) noexcept : value_(value) {}

    [[nodiscard]] constexpr Rep value() const noexcept { return value_; }
    [[nodiscard]] constexpr bool valid() const noexcept { return value_ != Rep{}; }
    [[nodiscard]] explicit constexpr operator bool() const noexcept { return valid(); }
    friend constexpr auto operator<=>(const StrongId&, const StrongId&) noexcept = default;

private:
    Rep value_{};
};

} // namespace GPlatform::Foundation

namespace std {
template <class Tag, std::integral Rep>
struct hash<GPlatform::Foundation::StrongId<Tag, Rep>> {
    size_t operator()(GPlatform::Foundation::StrongId<Tag, Rep> id) const noexcept {
        return hash<Rep>{}(id.value());
    }
};
} // namespace std
