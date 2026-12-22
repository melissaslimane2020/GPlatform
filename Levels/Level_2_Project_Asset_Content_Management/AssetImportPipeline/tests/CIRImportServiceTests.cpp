#include "GPlatform/Project/AssetImport/CIRBinarySerializer.hpp"

#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace
{
using namespace GPlatform::Project::AssetImport;

CIRDocument MakeFeatureCompleteFixture()
{
    CIRDocument document;
    document.sourcePath = "Assets/Models/feature-complete.gltf";

    CIRSceneNode root;
    root.name = "Root";
    root.parent = -1;
    root.children = {1};
    root.meshIndices = {};

    CIRSceneNode character;
    character.name = "Character";
    character.parent = 0;
    character.children = {2};
    character.meshIndices = {0};
    character.localTransform.matrix = {
        1.0f, 0.0f, 0.0f, 2.0f,
        0.0f, 1.0f, 0.0f, 3.0f,
        0.0f, 0.0f, 1.0f, 4.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };

    CIRSceneNode joint;
    joint.name = "Character_Joint";
    joint.parent = 1;
    joint.localTransform.matrix = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 1.25f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
    document.nodes = {root, character, joint};

    CIRPBRMaterial material;
    material.name = "PaintedMetal";
    material.baseColor = {0.25f, 0.5f, 0.75f, 0.9f};
    material.emissive = {0.02f, 0.03f, 0.04f};
    material.metallic = 0.82f;
    material.roughness = 0.27f;
    material.opacity = 0.9f;
    material.alphaCutoff = 0.42f;
    material.baseColorTexture = "Textures/character_basecolor.png";
    material.metallicRoughnessTexture = "Textures/character_metallic_roughness.png";
    material.normalTexture = "Textures/character_normal.png";
    material.occlusionTexture = "Textures/character_occlusion.png";
    material.emissiveTexture = "Textures/character_emissive.png";
    material.doubleSided = true;
    document.materials.push_back(material);

    CIRMesh mesh;
    mesh.name = "CharacterMesh";
    mesh.materialIndex = 0;
    CIRVertex first;
    first.position = {0.0f, 0.0f, 0.0f};
    first.normal = {0.0f, 0.0f, 1.0f};
    first.tangent = {1.0f, 0.0f, 0.0f};
    first.uv0 = {0.125f, 0.875f};
    first.joints = {0, 1, 0, 0};
    first.weights = {0.75f, 0.25f, 0.0f, 0.0f};

    CIRVertex second = first;
    second.position = {1.0f, 0.0f, 0.0f};
    second.uv0 = {1.0f, 0.0f};
    second.weights = {0.5f, 0.5f, 0.0f, 0.0f};

    CIRVertex third = first;
    third.position = {0.0f, 1.0f, 0.0f};
    third.uv0 = {0.0f, 1.0f};
    mesh.vertices = {first, second, third};
    mesh.indices = {0, 1, 2};

    CIRBone rootBone;
    rootBone.name = "RootBone";
    rootBone.inverseBind.matrix[3] = -2.0f;
    CIRBone childBone;
    childBone.name = "Character_Joint";
    childBone.inverseBind.matrix[7] = -1.25f;
    mesh.bones = {rootBone, childBone};

    CIRMorphTarget smile;
    smile.name = "Smile";
    smile.initialWeight = 0.35f;
    smile.positionDeltas = {{0.0f, 0.1f, 0.0f}, {0.0f, 0.2f, 0.0f}, {0.0f, 0.1f, 0.0f}};
    smile.normalDeltas = {{0.0f, 0.0f, 0.05f}, {0.0f, 0.0f, 0.05f}, {0.0f, 0.0f, 0.05f}};
    smile.tangentDeltas = {{0.0f, 0.02f, 0.0f}, {0.0f, 0.02f, 0.0f}, {0.0f, 0.02f, 0.0f}};
    mesh.morphTargets.push_back(smile);
    document.meshes.push_back(mesh);

    CIRAnimation animation;
    animation.name = "Character_Animation";
    animation.durationTicks = 48.0;
    animation.ticksPerSecond = 24.0;
    CIRAnimationChannel channel;
    channel.nodeName = "Character_Joint";
    channel.translations = {
        {0.0, {0.0f, 0.0f, 0.0f}},
        {24.0, {0.0f, 1.0f, 0.0f}},
        {48.0, {0.0f, 0.0f, 0.0f}}
    };
    channel.scales = {
        {0.0, {1.0f, 1.0f, 1.0f}},
        {48.0, {1.1f, 1.1f, 1.1f}}
    };
    channel.rotations = {
        {0.0, {0.0f, 0.0f, 0.0f, 1.0f}},
        {24.0, {0.0f, 0.0f, 0.38268343f, 0.9238795f}},
        {48.0, {0.0f, 0.0f, 0.0f, 1.0f}}
    };
    animation.channels.push_back(channel);
    document.animations.push_back(animation);
    return document;
}

void AssertVec3(const CIRVec3& actual, const CIRVec3& expected)
{
    assert(actual.x == expected.x);
    assert(actual.y == expected.y);
    assert(actual.z == expected.z);
}

void AssertRoundTripPreservesEveryFeature()
{
    const auto source = MakeFeatureCompleteFixture();
    const auto encoded = CIRBinarySerializer::Serialize(source);
    assert(encoded);

    const auto decoded = CIRBinarySerializer::Deserialize(*encoded.value);
    assert(decoded);

    const auto& result = *decoded.value;
    assert(result.schemaVersion == source.schemaVersion);
    assert(result.sourcePath == source.sourcePath);

    // Scene hierarchy and node-local transforms must survive without flattening.
    assert(result.nodes.size() == 3);
    assert(result.nodes[0].name == "Root");
    assert(result.nodes[0].parent == -1);
    assert(result.nodes[0].children == std::vector<std::uint32_t>{1});
    assert(result.nodes[1].name == "Character");
    assert(result.nodes[1].parent == 0);
    assert(result.nodes[1].children == std::vector<std::uint32_t>{2});
    assert(result.nodes[1].meshIndices == std::vector<std::uint32_t>{0});
    assert(result.nodes[2].name == "Character_Joint");
    assert(result.nodes[2].parent == 1);
    assert(result.nodes[1].localTransform.matrix == source.nodes[1].localTransform.matrix);
    assert(result.nodes[2].localTransform.matrix == source.nodes[2].localTransform.matrix);

    // All PBR factors, flags and texture slots are independently checked.
    assert(result.materials.size() == 1);
    const auto& material = result.materials[0];
    assert(material.name == "PaintedMetal");
    assert(material.baseColor == source.materials[0].baseColor);
    AssertVec3(material.emissive, source.materials[0].emissive);
    assert(material.metallic == 0.82f);
    assert(material.roughness == 0.27f);
    assert(material.opacity == 0.9f);
    assert(material.alphaCutoff == 0.42f);
    assert(material.baseColorTexture == "Textures/character_basecolor.png");
    assert(material.metallicRoughnessTexture == "Textures/character_metallic_roughness.png");
    assert(material.normalTexture == "Textures/character_normal.png");
    assert(material.occlusionTexture == "Textures/character_occlusion.png");
    assert(material.emissiveTexture == "Textures/character_emissive.png");
    assert(material.doubleSided);

    assert(result.meshes.size() == 1);
    const auto& mesh = result.meshes[0];
    assert(mesh.name == "CharacterMesh");
    assert(mesh.materialIndex == 0);
    assert(mesh.indices == std::vector<std::uint32_t>({0, 1, 2}));
    assert(mesh.vertices.size() == 3);
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i)
    {
        AssertVec3(mesh.vertices[i].position, source.meshes[0].vertices[i].position);
        AssertVec3(mesh.vertices[i].normal, source.meshes[0].vertices[i].normal);
        AssertVec3(mesh.vertices[i].tangent, source.meshes[0].vertices[i].tangent);
        assert(mesh.vertices[i].uv0 == source.meshes[0].vertices[i].uv0);
        assert(mesh.vertices[i].joints == source.meshes[0].vertices[i].joints);
        assert(mesh.vertices[i].weights == source.meshes[0].vertices[i].weights);
    }

    // Skinning includes bone names, inverse-bind matrices, joint indices and weights.
    assert(mesh.bones.size() == 2);
    assert(mesh.bones[0].name == "RootBone");
    assert(mesh.bones[1].name == "Character_Joint");
    assert(mesh.bones[0].inverseBind.matrix == source.meshes[0].bones[0].inverseBind.matrix);
    assert(mesh.bones[1].inverseBind.matrix == source.meshes[0].bones[1].inverseBind.matrix);
    assert(mesh.vertices[0].joints[0] == 0 && mesh.vertices[0].joints[1] == 1);
    assert(mesh.vertices[0].weights[0] == 0.75f && mesh.vertices[0].weights[1] == 0.25f);

    // Morph target identity, initial weight and all supported delta streams.
    assert(mesh.morphTargets.size() == 1);
    const auto& morph = mesh.morphTargets[0];
    assert(morph.name == "Smile");
    assert(morph.initialWeight == 0.35f);
    assert(morph.positionDeltas.size() == 3);
    assert(morph.normalDeltas.size() == 3);
    assert(morph.tangentDeltas.size() == 3);
    for (std::size_t i = 0; i < 3; ++i)
    {
        AssertVec3(morph.positionDeltas[i], source.meshes[0].morphTargets[0].positionDeltas[i]);
        AssertVec3(morph.normalDeltas[i], source.meshes[0].morphTargets[0].normalDeltas[i]);
        AssertVec3(morph.tangentDeltas[i], source.meshes[0].morphTargets[0].tangentDeltas[i]);
    }

    // Animation channels retain node binding, times and translation/scale/rotation data.
    assert(result.animations.size() == 1);
    const auto& animation = result.animations[0];
    assert(animation.name == "Character_Animation");
    assert(animation.durationTicks == 48.0);
    assert(animation.ticksPerSecond == 24.0);
    assert(animation.channels.size() == 1);
    const auto& channel = animation.channels[0];
    assert(channel.nodeName == "Character_Joint");
    assert(channel.translations.size() == 3);
    assert(channel.scales.size() == 2);
    assert(channel.rotations.size() == 3);
    for (std::size_t i = 0; i < channel.translations.size(); ++i)
    {
        assert(channel.translations[i].time == source.animations[0].channels[0].translations[i].time);
        AssertVec3(channel.translations[i].value, source.animations[0].channels[0].translations[i].value);
    }
    for (std::size_t i = 0; i < channel.scales.size(); ++i)
    {
        assert(channel.scales[i].time == source.animations[0].channels[0].scales[i].time);
        AssertVec3(channel.scales[i].value, source.animations[0].channels[0].scales[i].value);
    }
    for (std::size_t i = 0; i < channel.rotations.size(); ++i)
    {
        assert(channel.rotations[i].time == source.animations[0].channels[0].rotations[i].time);
        const auto& actual = channel.rotations[i].value;
        const auto& expected = source.animations[0].channels[0].rotations[i].value;
        assert(actual.x == expected.x && actual.y == expected.y &&
               actual.z == expected.z && actual.w == expected.w);
    }

    // Re-encoding the decoded object is deterministic and byte-for-byte stable.
    const auto encodedAgain = CIRBinarySerializer::Serialize(result);
    assert(encodedAgain);
    assert(*encodedAgain.value == *encoded.value);
}
}

int main()
{
    AssertRoundTripPreservesEveryFeature();
    return 0;
}
