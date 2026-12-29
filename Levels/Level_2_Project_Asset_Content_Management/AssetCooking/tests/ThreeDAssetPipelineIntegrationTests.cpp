#include "GPlatform/Renderer/D3D11SceneRenderer.hpp"
#include "GPlatform/Project/AssetCooker.hpp"
#include "GPlatform/Project/AssetPipeline.hpp"
#include "GPlatform/Project/ProjectManifest.hpp"
#include "GPlatform/Renderer/D3D11RenderCore.hpp"
#include "GPlatform/Scene/Scene.hpp"

#include <Windows.h>
#include <DirectXMath.h>

#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace GPlatform::Renderer
{
    // Read back the first uploaded vertex so this test proves that the cooked
    // model reached a real D3D11 resource, not merely a renderer-side pointer.
    struct D3D11SceneRendererTestAccess
    {
        struct VertexProbe
        {
            float position[3];
            float color[3];
            float normal[3];
            float tangent[4];
            float texcoord[2];
        };

        static bool ReadFirstVertex(D3D11SceneRenderer& renderer, D3D11RenderCore& core,
            const std::string& assetId, std::array<float, 3>& position) noexcept
        {
            const auto found = renderer.m_gpuModels.find(assetId);
            if (found == renderer.m_gpuModels.end() || !found->second.vertexBuffer ||
                !core.Device() || !core.Context())
                return false;

            D3D11_BUFFER_DESC description{};
            description.ByteWidth = sizeof(VertexProbe);
            description.Usage = D3D11_USAGE_STAGING;
            description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

            Microsoft::WRL::ComPtr<ID3D11Buffer> staging;
            if (FAILED(core.Device()->CreateBuffer(&description, nullptr, &staging)))
                return false;

            const D3D11_BOX firstVertex{0, 0, 0, sizeof(VertexProbe), 1, 1};
            core.Context()->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0,
                found->second.vertexBuffer.Get(), 0, &firstVertex);

            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (FAILED(core.Context()->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
                return false;

            const auto* vertex = static_cast<const VertexProbe*>(mapped.pData);
            position = {vertex->position[0], vertex->position[1], vertex->position[2]};
            core.Context()->Unmap(staging.Get(), 0);
            return true;
        }
    };
}

namespace
{
    void Require(const bool condition, const char* message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    std::string EncodeBase64(const std::vector<std::uint8_t>& bytes)
    {
        static constexpr char alphabet[] =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string encoded;
        encoded.reserve(((bytes.size() + 2) / 3) * 4);
        for (std::size_t offset = 0; offset < bytes.size(); offset += 3)
        {
            const std::uint32_t a = bytes[offset];
            const std::uint32_t b = offset + 1 < bytes.size() ? bytes[offset + 1] : 0;
            const std::uint32_t c = offset + 2 < bytes.size() ? bytes[offset + 2] : 0;
            const std::uint32_t value = (a << 16) | (b << 8) | c;
            encoded.push_back(alphabet[(value >> 18) & 0x3f]);
            encoded.push_back(alphabet[(value >> 12) & 0x3f]);
            encoded.push_back(offset + 1 < bytes.size() ? alphabet[(value >> 6) & 0x3f] : '=');
            encoded.push_back(offset + 2 < bytes.size() ? alphabet[value & 0x3f] : '=');
        }
        return encoded;
    }

    template<class T>
    void AppendLittleEndian(std::vector<std::uint8_t>& bytes, const T& value)
    {
        const auto* first = reinterpret_cast<const std::uint8_t*>(&value);
        bytes.insert(bytes.end(), first, first + sizeof(T));
    }

    std::string MakeTriangleGltf()
    {
        std::vector<std::uint8_t> binary;
        const std::array<float, 9> positions{
            0.25f, -0.5f, 0.0f,
            1.25f, -0.5f, 0.0f,
            0.25f,  0.5f, 0.0f
        };
        for (const float value : positions)
            AppendLittleEndian(binary, value);
        AppendLittleEndian(binary, std::uint16_t{0});
        AppendLittleEndian(binary, std::uint16_t{1});
        AppendLittleEndian(binary, std::uint16_t{2});

        return std::string(R"({
          "asset":{"version":"2.0","generator":"GPlatform ThreeDAssetPipelineIntegrationTests"},
          "scene":0,
          "scenes":[{"nodes":[0]}],
          "nodes":[{"mesh":0,"name":"PipelineTriangle"}],
          "meshes":[{"name":"PipelineTriangleMesh","primitives":[
            {"attributes":{"POSITION":0},"indices":1,"mode":4}
          ]}],
          "buffers":[{"byteLength":42,"uri":"data:application/octet-stream;base64,)") +
            EncodeBase64(binary) + R"("}],
          "bufferViews":[
            {"buffer":0,"byteOffset":0,"byteLength":36,"target":34962},
            {"buffer":0,"byteOffset":36,"byteLength":6,"target":34963}
          ],
          "accessors":[
            {"bufferView":0,"componentType":5126,"count":3,"type":"VEC3",
             "min":[0.25,-0.5,0.0],"max":[1.25,0.5,0.0]},
            {"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}
          ]
        })";
    }

    struct TemporaryDirectory
    {
        std::filesystem::path path;
        ~TemporaryDirectory()
        {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
    };

    struct Window final
    {
        static constexpr wchar_t ClassName[] = L"GPlatformThreeDAssetPipelineIntegrationWindow";
        HWND handle = nullptr;
        HINSTANCE instance = GetModuleHandleW(nullptr);
        bool registered = false;

        bool Create()
        {
            WNDCLASSW windowClass{};
            windowClass.lpfnWndProc = DefWindowProcW;
            windowClass.hInstance = instance;
            windowClass.lpszClassName = ClassName;
            const ATOM atom = RegisterClassW(&windowClass);
            registered = atom != 0;
            if (!registered && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
                return false;

            handle = CreateWindowExW(0, ClassName, L"GPlatform asset pipeline integration",
                WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, nullptr, nullptr, instance, nullptr);
            return handle != nullptr;
        }

        ~Window()
        {
            if (handle) DestroyWindow(handle);
            if (registered) UnregisterClassW(ClassName, instance);
        }
    };
}

int main()
{
    using namespace GPlatform;
    using namespace GPlatform::Project;

    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    TemporaryDirectory temporary{
        std::filesystem::temp_directory_path() /
            ("gplatform-3d-asset-pipeline-" + std::to_string(nonce))
    };
    const auto projectRoot = temporary.path / "source-project";
    const auto manifestPath = projectRoot / "Project.gproj";
    const auto sourceModelPath = projectRoot / "Assets" / "Models" / "triangle.gltf";
    const auto packagePath = temporary.path / "cooked-project.gpack";
    const auto resolvedRoot = temporary.path / "resolved-project";

    std::error_code filesystemError;
    std::filesystem::create_directories(sourceModelPath.parent_path(), filesystemError);
    Require(!filesystemError, "Could not create the source project asset directory.");

    ProjectManifest manifest;
    manifest.id = "1c4f6c32-4d7e-4d6d-9b4c-2d6b1b7a9f31";
    manifest.name = L"3D asset pipeline integration";
    Require(manifest.Save(manifestPath), "Could not save the integration project manifest.");

    {
        std::ofstream modelFile(sourceModelPath, std::ios::binary | std::ios::trunc);
        modelFile << MakeTriangleGltf();
        Require(static_cast<bool>(modelFile), "Could not write the glTF source fixture.");
    }

    // Import from the source project and prove that the fixture is real geometry.
    AssetRegistry sourceRegistry;
    Require(sourceRegistry.Scan(projectRoot, L"Assets"),
        "Could not index the source glTF asset.");
    const auto* sourceRecord = sourceRegistry.FindByPath(L"Assets/Models/triangle.gltf");
    Require(sourceRecord && sourceRecord->type == AssetType::Model,
        "The glTF fixture was not classified as a model asset.");

    Core::ResourceManager sourceResources;
    AssetPipeline sourcePipeline(sourceRegistry, sourceResources, projectRoot);
    const auto imported = sourcePipeline.LoadModelWithDiagnostics(sourceRecord->id);
    Require(imported.Succeeded() && *imported.value,
        "The glTF importer did not produce a mesh.");
    Require((*imported.value)->vertices.size() == 3 &&
        (*imported.value)->indices == std::vector<std::uint32_t>{0, 1, 2},
        "The imported glTF geometry does not match the source fixture.");
    Require(std::abs((*imported.value)->vertices.front().position[0] - 0.25f) < 1.0e-5f,
        "The importer changed the source vertex coordinates.");

    // Cook the project, extract it elsewhere, and resolve the model only from
    // the extracted copy. The original source directory is not used afterwards.
    std::string cookError;
    Require(AssetCooker::CookProject(manifestPath, packagePath, &cookError),
        cookError.empty() ? "Project cooking failed." : cookError.c_str());
    std::string extractError;
    Require(AssetCooker::ExtractPackage(packagePath, resolvedRoot, &extractError),
        extractError.empty() ? "Cooked project extraction failed." : extractError.c_str());

    AssetRegistry resolvedRegistry;
    Require(resolvedRegistry.Scan(resolvedRoot, L"Assets"),
        "Could not rebuild the asset registry from the extracted package.");
    const auto* resolvedRecord = resolvedRegistry.FindByPath(L"Assets/Models/triangle.gltf");
    Require(resolvedRecord && resolvedRecord->id == sourceRecord->id,
        "The cooked project did not preserve the model's stable asset identity.");

    Core::ResourceManager resolvedResources;
    AssetPipeline resolvedPipeline(resolvedRegistry, resolvedResources, resolvedRoot);
    const auto resolved = resolvedPipeline.LoadModelWithDiagnostics(resolvedRecord->id);
    Require(resolved.Succeeded() && *resolved.value,
        "The extracted model could not be resolved by the runtime asset pipeline.");
    const auto& mesh = *resolved.value;
    Require(mesh->vertices.size() == 3 && mesh->indices.size() == 3,
        "Resolved mesh geometry is incomplete.");
    Require(std::abs(mesh->vertices.front().position[0] - 0.25f) < 1.0e-5f &&
        std::abs(mesh->vertices[1].position[0] - 1.25f) < 1.0e-5f,
        "Cooking or resolution changed model vertex data.");

    // Upload the resolved mesh into the Level 5 renderer and submit a real scene.
    Window window;
    Require(window.Create(), "Could not create the D3D11 integration-test window.");

    Renderer::D3D11RenderCore renderCore;
    Require(renderCore.Initialize(window.handle, 160, 120),
        "Could not initialize the D3D11 render core.");
    Renderer::D3D11SceneRenderer renderer(renderCore);
    Require(renderer.Initialize(), "Could not initialize the D3D11 scene renderer.");
    Require(renderer.SetModelAsset(resolvedRecord->id, mesh),
        "The renderer rejected the resolved cooked model.");

    Scene::Scene scene;
    const auto entity = scene.world.CreateEntity("Cooked glTF model");
    Scene::ModelComponent model;
    model.assetGuid = resolvedRecord->id;
    scene.world.AddComponent<Scene::ModelComponent>(entity, model);

    const float clearColor[]{0.02f, 0.03f, 0.04f, 1.0f};
    Require(renderCore.BeginFrame(clearColor), "Could not begin the D3D11 integration frame.");
    renderer.RenderScene(&scene, DirectX::XMMatrixIdentity(),
        DirectX::XMMatrixIdentity(), false, 0.0f);
    renderCore.Present(false);

    std::array<float, 3> uploadedPosition{};
    Require(Renderer::D3D11SceneRendererTestAccess::ReadFirstVertex(
        renderer, renderCore, resolvedRecord->id, uploadedPosition),
        "RenderScene did not retain an uploaded GPU mesh for the resolved asset.");
    Require(std::abs(uploadedPosition[0] - 0.25f) < 1.0e-5f &&
        std::abs(uploadedPosition[1] + 0.5f) < 1.0e-5f,
        "GPU vertex data differs from the glTF fixture after import, cooking and resolution.");

    renderer.Shutdown();
    renderCore.Shutdown();
    return 0;
}
