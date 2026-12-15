#pragma once
#include "Engine/Core/Error.hpp"
#include <cstddef>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>
namespace Engine {
class SchemaRegistry {
public:
    using Migration = std::function<Result<std::vector<std::byte>>(std::span<const std::byte>)>;
private:
    struct Schema {
        std::uint32_t latest{};
        std::map<std::uint32_t,std::map<std::uint32_t,Migration>> migrations;
    };
    mutable std::shared_mutex mutex_;
    std::map<std::string,Schema,std::less<>> schemas_;
public:
    Result<void> register_schema(std::string id,std::uint32_t latest);
    // Compatibility overload: registers the adjacent from -> from+1 upgrade.
    Result<void> register_migration(std::string_view id,std::uint32_t from,Migration migration);
    // Explicit monotonic version edge. Multiple paths to the same target are rejected at migration time.
    Result<void> register_migration(std::string_view id,std::uint32_t from,std::uint32_t to,Migration migration);
    Result<std::vector<std::byte>> migrate(std::string_view id,std::uint32_t from,std::span<const std::byte> data,
                                           std::size_t maximum_bytes=64u*1024u*1024u) const;
    Result<std::vector<std::byte>> migrate(std::string_view id,std::uint32_t from,std::uint32_t to,
                                           std::span<const std::byte> data,
                                           std::size_t maximum_bytes=64u*1024u*1024u) const;
    std::uint32_t latest_version(std::string_view id) const;
    bool supports_version(std::string_view id,std::uint32_t version) const;
};
struct VersionedPayload { std::string schema; std::uint32_t version{}; std::vector<std::byte> payload; };
class VersionedArchive {
public:
    static std::vector<std::byte> encode(const VersionedPayload&);
    static Result<VersionedPayload> decode(std::span<const std::byte>,const SchemaRegistry&,
                                            std::size_t maximum=64u*1024u*1024u);
};
}
