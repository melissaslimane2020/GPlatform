#pragma once

#include "GPlatform/Project/AssetImport/ImportContracts.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <stop_token>
#include <vector>

namespace GPlatform::Project::AssetImport
{
    struct CIRVec3 { float x=0, y=0, z=0; };
    struct CIRQuat { float x=0, y=0, z=0, w=1; };
    struct CIRTransform { std::array<float,16> matrix{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}; };

    struct CIRVertex
    {
        CIRVec3 position, normal, tangent;
        std::array<float,2> uv0{};
        std::array<std::uint32_t,4> joints{};
        std::array<float,4> weights{};
    };
    struct CIRPBRMaterial
    {
        std::string name;
        std::array<float,4> baseColor{1,1,1,1};
        CIRVec3 emissive{};
        float metallic=0.0f, roughness=1.0f, opacity=1.0f, alphaCutoff=0.5f;
        std::string baseColorTexture, metallicRoughnessTexture, normalTexture, occlusionTexture, emissiveTexture;
        bool doubleSided=false;
    };
    struct CIRMorphTarget
    {
        std::string name;
        std::vector<CIRVec3> positionDeltas, normalDeltas, tangentDeltas;
        float initialWeight=0.0f;
    };
    struct CIRBone
    {
        std::string name;
        CIRTransform inverseBind;
    };
    struct CIRMesh
    {
        std::string name;
        std::vector<CIRVertex> vertices;
        std::vector<std::uint32_t> indices;
        std::vector<CIRMorphTarget> morphTargets;
        std::vector<CIRBone> bones;
        std::uint32_t materialIndex=0;
    };
    struct CIRSceneNode
    {
        std::string name;
        std::int32_t parent=-1;
        CIRTransform localTransform;
        std::vector<std::uint32_t> meshIndices;
        std::vector<std::uint32_t> children;
    };
    struct CIRVectorKey { double time=0; CIRVec3 value; };
    struct CIRRotationKey { double time=0; CIRQuat value; };
    struct CIRAnimationChannel
    {
        std::string nodeName;
        std::vector<CIRVectorKey> translations, scales;
        std::vector<CIRRotationKey> rotations;
    };
    struct CIRAnimation
    {
        std::string name;
        double durationTicks=0, ticksPerSecond=0;
        std::vector<CIRAnimationChannel> channels;
    };
    struct CIRDocument
    {
        std::uint32_t schemaVersion=1;
        std::filesystem::path sourcePath;
        std::vector<CIRSceneNode> nodes;
        std::vector<CIRMesh> meshes;
        std::vector<CIRPBRMaterial> materials;
        std::vector<CIRAnimation> animations;
    };

    class CIRInterchangeImporter final
    {
    public:
        [[nodiscard]] static ImportResult<CIRDocument> ImportAssimp(
            const std::filesystem::path& source,
            const std::filesystem::path& projectRoot,
            const ImportLimits& limits = {}, std::stop_token cancellation = {});
    };
}
