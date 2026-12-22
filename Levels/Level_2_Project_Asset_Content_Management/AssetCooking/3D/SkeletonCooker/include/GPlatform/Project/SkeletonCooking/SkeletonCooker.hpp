#pragma once
#include "GPlatform/Project/AssetImport/CIR.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace GPlatform::Project::SkeletonCooking {
struct SkeletonJoint {
    std::string name;
    std::int32_t parentIndex = -1;
    std::array<float, 16> inverseBindMatrix{};
};
struct JointInfluence {
    std::array<std::uint32_t, 4> joints{};
    std::array<float, 4> weights{};
};
struct SkeletonArtifact {
    static constexpr std::uint32_t CurrentSchemaVersion = 1;
    std::uint32_t schemaVersion = CurrentSchemaVersion;
    std::string meshName;
    std::vector<SkeletonJoint> joints;
    std::vector<JointInfluence> vertexInfluences;
};
class SkeletonCooker final {
public:
    [[nodiscard]] static std::optional<SkeletonArtifact> Cook(
        const AssetImport::CIRDocument& source, std::uint32_t meshIndex,
        std::string* error = nullptr);
    [[nodiscard]] static bool Validate(const SkeletonArtifact& artifact,
        std::string* error = nullptr);
    [[nodiscard]] static std::optional<std::string> Serialize(
        const SkeletonArtifact& artifact, std::string* error = nullptr);
    [[nodiscard]] static std::optional<SkeletonArtifact> Deserialize(
        std::string_view json, std::string* error = nullptr);
};
}
