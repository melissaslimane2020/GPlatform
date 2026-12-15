#pragma once
#include "Engine/Core/Error.hpp"
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace Engine::Serialization {
struct Value {
    using Bytes = std::vector<std::byte>;
    using Array = std::vector<Value>;
    using Object = std::map<std::string, Value, std::less<>>;
    using Storage = std::variant<std::monostate, bool, std::int64_t, std::uint64_t, double,
                                 std::string, Bytes, Array, Object>;
    Storage data;
    Value() = default;
    template<class T> requires (!std::is_same_v<std::remove_cvref_t<T>, Value>)
    Value(T&& value) : data(std::forward<T>(value)) {}
};
struct Limits {
    std::size_t max_total_bytes{64u * 1024u * 1024u};
    std::size_t max_string_bytes{16u * 1024u * 1024u};
    std::size_t max_container_items{1u * 1024u * 1024u};
    std::size_t max_depth{128};
};
class UniversalSerializer {
public:
    // Deterministic canonical encoding: fixed tags, little-endian scalars, sorted object keys.
    static Result<std::vector<std::byte>> encode(const Value& value, const Limits& limits = {});
    static Result<Value> decode(std::span<const std::byte> bytes, const Limits& limits = {});
};
} // namespace Engine::Serialization
