#pragma once

#include <type_traits>
#include <optional>
#include <utility>
#include <variant>

namespace GPlatform::Foundation {

struct UnexpectedTag final { explicit constexpr UnexpectedTag() = default; };
inline constexpr UnexpectedTag Unexpected{};

template <class E>
class UnexpectedValue final {
public:
    constexpr explicit UnexpectedValue(E error) : error_(std::move(error)) {}
    [[nodiscard]] constexpr const E& error() const& noexcept { return error_; }
    [[nodiscard]] constexpr E& error() & noexcept { return error_; }
    [[nodiscard]] constexpr E&& error() && noexcept { return std::move(error_); }
private:
    E error_;
};

template <class E>
[[nodiscard]] constexpr auto unexpected(E&& error) {
    return UnexpectedValue<std::decay_t<E>>(std::forward<E>(error));
}

// A small C++20 expected-like value. It deliberately has no implicit conversion
// from E: callers must make the success/error branch explicit.
template <class T, class E>
class [[nodiscard]] Result final {
    static_assert(!std::is_reference_v<T>, "Result<T,E> cannot hold references");
    static_assert(!std::is_reference_v<E>, "Result<T,E> cannot hold error references");
public:
    using value_type = T;
    using error_type = E;

    [[nodiscard]] static constexpr Result success(T value) {
        return Result(std::in_place_index<0>, std::move(value));
    }
    [[nodiscard]] static constexpr Result failure(E error) {
        return Result(std::in_place_index<1>, std::move(error));
    }

    [[nodiscard]] constexpr bool has_value() const noexcept { return data_.index() == 0; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return has_value(); }

    [[nodiscard]] constexpr T& value() & { return std::get<0>(data_); }
    [[nodiscard]] constexpr const T& value() const& { return std::get<0>(data_); }
    [[nodiscard]] constexpr T&& value() && { return std::get<0>(std::move(data_)); }
    [[nodiscard]] constexpr E& error() & { return std::get<1>(data_); }
    [[nodiscard]] constexpr const E& error() const& { return std::get<1>(data_); }
    [[nodiscard]] constexpr E&& error() && { return std::get<1>(std::move(data_)); }

private:
    template <std::size_t I, class V>
    constexpr explicit Result(std::in_place_index_t<I> index, V&& value)
        : data_(index, std::forward<V>(value)) {}
    std::variant<T, E> data_;
};

template <class E>
class [[nodiscard]] Result<void, E> final {
public:
    using value_type = void;
    using error_type = E;

    [[nodiscard]] static constexpr Result success() { return Result(); }
    [[nodiscard]] static constexpr Result failure(E error) {
        return Result(unexpected(std::move(error)));
    }
    [[nodiscard]] constexpr bool has_value() const noexcept { return !error_.has_value(); }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return has_value(); }
    constexpr void value() const noexcept {}
    [[nodiscard]] constexpr E& error() & { return error_.value(); }
    [[nodiscard]] constexpr const E& error() const& { return error_.value(); }
    [[nodiscard]] constexpr E&& error() && { return std::move(error_.value()); }

private:
    constexpr Result() = default;
    constexpr explicit Result(UnexpectedValue<E> error) : error_(std::move(error).error()) {}
    std::optional<E> error_;
};

} // namespace GPlatform::Foundation
