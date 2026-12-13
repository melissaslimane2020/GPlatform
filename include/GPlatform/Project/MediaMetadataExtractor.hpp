#pragma once
#include "GPlatform/Project/AssetRegistry.hpp"

namespace GPlatform::Project
{
    // Extracts only decoder-reported properties. Returns false when the file
    // could not be decoded or no relevant metadata was exposed by the decoder.
    [[nodiscard]] bool ExtractAssetMetadata(const std::filesystem::path& path,
        AssetType type, AssetMetadata& metadata);
}
