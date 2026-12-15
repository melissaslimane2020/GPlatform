#pragma once
#include "Engine/Core/Error.hpp"
#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <vector>
namespace Engine {
class SchemaRegistry{using Migration=std::function<Result<std::vector<std::byte>>(std::span<const std::byte>)>;struct Schema{std::uint32_t latest{};std::map<std::uint32_t,Migration> migrations;};std::map<std::string,Schema,std::less<>> schemas_;
public:Result<void> register_schema(std::string id,std::uint32_t latest);Result<void> register_migration(std::string_view id,std::uint32_t from,Migration);Result<std::vector<std::byte>> migrate(std::string_view id,std::uint32_t from,std::span<const std::byte> data)const;std::uint32_t latest_version(std::string_view id)const;};
struct VersionedPayload{std::string schema;std::uint32_t version{};std::vector<std::byte> payload;};
class VersionedArchive{public:static std::vector<std::byte> encode(const VersionedPayload&);static Result<VersionedPayload> decode(std::span<const std::byte>,const SchemaRegistry&,std::size_t maximum=64*1024*1024);};
}
