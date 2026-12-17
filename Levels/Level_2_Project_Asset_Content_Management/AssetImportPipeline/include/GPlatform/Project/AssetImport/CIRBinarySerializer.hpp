#pragma once
#include "GPlatform/Project/AssetImport/CIR.hpp"
#include <cstddef>
#include <span>
#include <vector>
namespace GPlatform::Project::AssetImport {
class CIRBinarySerializer final {
public:
 static constexpr std::uint32_t CurrentSchemaVersion = 1;
 [[nodiscard]] static ImportResult<std::vector<std::byte>> Serialize(
     const CIRDocument& document, const ImportLimits& limits = {});
 [[nodiscard]] static ImportResult<CIRDocument> Deserialize(
     std::span<const std::byte> bytes, const ImportLimits& limits = {});
};
}
