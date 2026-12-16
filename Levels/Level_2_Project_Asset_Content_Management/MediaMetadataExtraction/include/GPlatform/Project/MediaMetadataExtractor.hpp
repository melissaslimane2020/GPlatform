#pragma once

#include "GPlatform/Project/AssetRegistry.hpp"
#include <filesystem>

namespace GPlatform::Project
{
    // Extract only properties exposed by the selected platform decoder.
    // Returns false when decoding fails or no relevant metadata is available.
    [[nodiscard]] bool ExtractAssetMetadata(const std::filesystem::path& path,
        AssetType type, AssetMetadata& metadata);
}
