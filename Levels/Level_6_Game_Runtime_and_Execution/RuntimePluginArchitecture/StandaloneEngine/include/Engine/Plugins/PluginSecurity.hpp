#pragma once
#include "Engine/Core/Error.hpp"
#include <cstddef>
#include <filesystem>
#include <set>
#include <string>
namespace Engine {
struct PluginSecurityPolicy {std::set<std::filesystem::path> trusted_roots;std::set<std::string,std::less<>> trusted_sha256;std::set<std::string,std::less<>> granted_capabilities;std::size_t maximum_binary_bytes{64u*1024u*1024u};bool reject_group_or_world_writable{true};bool allow_in_process_execution{false};};
struct PluginSecurityReport {std::filesystem::path canonical_path;std::string sha256;std::size_t binary_bytes{};};
Result<std::string> sha256_file(const std::filesystem::path&,std::size_t maximum_bytes=64u*1024u*1024u);
Result<PluginSecurityReport> validate_plugin_file(const std::filesystem::path&,const PluginSecurityPolicy&);
}
