#pragma once
#include "Engine/Core/Error.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
namespace Engine {
struct CrashRecoveryOptions {
 std::size_t maximum_journal_bytes{256u*1024u*1024u};
 std::size_t maximum_record_bytes{16u*1024u*1024u};
 std::size_t maximum_key_bytes{4096};
 std::size_t maximum_value_bytes{8u*1024u*1024u};
 std::function<Result<void>(const std::filesystem::path&,std::span<const std::byte>)> append_override{};
 std::function<Result<void>(const std::filesystem::path&)> sync_override{};
};
struct CrashRecoveryReport {std::uint64_t recovered_records{},last_sequence{},discarded_incomplete_bytes{};bool repaired_tail{};};
class CrashRecoveryStore {
 std::filesystem::path path_;CrashRecoveryOptions options_;mutable std::mutex mutex_;std::map<std::string,std::vector<std::byte>,std::less<>> state_;std::uint64_t sequence_{};bool opened_{};
 static std::uint32_t checksum(std::span<const std::byte>) noexcept;
 Result<void> append_record(std::uint8_t,std::string_view,std::span<const std::byte>);
public:
 explicit CrashRecoveryStore(std::filesystem::path,CrashRecoveryOptions={});
 Result<CrashRecoveryReport> recover();
 Result<void> put(std::string_view,std::span<const std::byte>);
 Result<void> erase(std::string_view);
 Result<std::optional<std::vector<std::byte>>> get(std::string_view)const;
 std::map<std::string,std::vector<std::byte>,std::less<>> snapshot()const;
 std::uint64_t last_sequence()const;bool is_open()const;
};
}
