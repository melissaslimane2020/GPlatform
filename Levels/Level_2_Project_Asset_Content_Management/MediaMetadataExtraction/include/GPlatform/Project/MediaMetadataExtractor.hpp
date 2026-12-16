#pragma once

#include "GPlatform/Project/MediaMetadata.hpp"
#include <cstdint>
#include <filesystem>

namespace GPlatform::Project
{
    enum class AssetType : std::uint8_t;

    // Extract only properties exposed by the selected platform decoder.
    // Returns false when decoding fails or no relevant metadata is available.
    [[nodiscard]] bool ExtractAssetMetadata(const std::filesystem::path& path,
        AssetType type, AssetMetadata& metadata);
}
