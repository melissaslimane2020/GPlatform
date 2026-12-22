#pragma once

#include <string_view>

namespace GPlatform::FoundationSDK {

// Stable SDK identity. Consumers link GPlatform::FoundationSDK to receive the
// complete Level 1 public target graph and its transitive include/link contracts.
inline constexpr std::string_view Name = "GPlatform Foundation SDK";
inline constexpr unsigned VersionMajor = 1;
inline constexpr unsigned VersionMinor = 0;
inline constexpr unsigned VersionPatch = 0;
inline constexpr std::string_view Version = "1.0.0";

} // namespace GPlatform::FoundationSDK
