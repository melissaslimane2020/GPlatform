#include <GPlatform/Runtime/Android/AndroidRuntimeShaderManifest.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using namespace GPlatform::Runtime::Android;
using namespace GPlatform::Renderer::Shaders::Android;

namespace {
constexpr std::string_view kInterfaceHash = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
constexpr std::string_view kArtifactHash = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
constexpr std::string_view kManifest = R"json({
  "schema":"gplatform.android-runtime-manifest.v1",
  "exportId":"export-test",
  "project":{"id":"project-test","name":"Runtime Shader Test","version":"1.0.0"},
  "entrySceneId":"scene-main",
  "runtimeApiVersion":"1.0",
  "android":{"applicationId":"com.example.shader_test","abis":["arm64-v8a"]},
  "androidHost":{"abiVersion":1,"assetProviderApiVersion":1,"runtimeLibrary":"libgplatform_runtime.so","gameActivityVersion":"4.4.2","runtimeManifestProviderPath":"gplatform-runtime-manifest.json"},
  "nativeLibraries":{},
  "assets":{"dependencyClosureSha256":"1111111111111111111111111111111111111111111111111111111111111111","dependencies":[]},
  "contentDocuments":[],
  "integration":{
    "level2":{"exporterVersion":"1.0.0"},
    "level5":{"rendererBackend":"vulkan","rendererArtifactIds":[]},
    "level6":{"runtimeApiVersion":"1.0","hostContractVersion":"1.0","runtimeArtifactIds":[]},
    "level7":{"audioArtifactIds":[]},
    "level10":{"requestId":"test-request"}
  },
  "renderer":{"backend":"vulkan","requiredCapabilities":[]},
  "shaderArtifacts":[{
    "id":"basic.vert",
    "backend":"vulkan",
    "path":"shaders/basic.vert.spv",
    "target":"vulkan1.3",
    "targetEnvironment":"vulkan1.3",
    "spirvVersion":"spv1.6",
    "stage":"vert",
    "entryPoint":"main",
    "sourceHash":"cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc",
    "compiler":"glslc",
    "compilerVersion":"test-1.0",
    "compilerBinarySha256":"dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd",
    "validatorBinarySha256":"eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee",
    "reflectorBinarySha256":"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff",
    "interfaceContractSchema":"gplatform.shader-interface-contract.v1",
    "interfaceContractSha256":"1111111111111111111111111111111111111111111111111111111111111111",
    "reflection":{},
    "engineShaderAbiVersion":"abi-v1",
    "interfaceHash":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
    "sha256":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",
    "sizeBytes":20,
    "requiredCapabilities":[]
  }]
})json";

struct AssetStore {
    std::string manifest{ kManifest };
    std::vector<std::byte> shaderBytes = std::vector<std::byte>(20, std::byte{0x2a});
    std::string lastPath;
    std::size_t offset{0};
    int opens{0};
    int closes{0};
};

void* OpenAsset(void* opaque, const char* path) {
    auto& store = *static_cast<AssetStore*>(opaque);
    ++store.opens;
    store.lastPath = path ? path : "";
    store.offset = 0;
    if (store.lastPath != AndroidRuntimeShaderManifest::kAssetPath &&
        store.lastPath != "shaders/basic.vert.spv") return nullptr;
    return opaque;
}
int64_t AssetSize(void* opaque) {
    auto& store = *static_cast<AssetStore*>(opaque);
    if (store.lastPath == AndroidRuntimeShaderManifest::kAssetPath)
        return static_cast<int64_t>(store.manifest.size());
    return static_cast<int64_t>(store.shaderBytes.size());
}
int64_t ReadAsset(void* opaque, void* destination, uint64_t requested) {
    auto& store = *static_cast<AssetStore*>(opaque);
    const auto* source = store.lastPath == AndroidRuntimeShaderManifest::kAssetPath
        ? reinterpret_cast<const std::byte*>(store.manifest.data())
        : store.shaderBytes.data();
    const auto sourceSize = store.lastPath == AndroidRuntimeShaderManifest::kAssetPath
        ? store.manifest.size() : store.shaderBytes.size();
    if (!destination || store.offset >= sourceSize) return -1;
    const auto count = std::min<std::size_t>(
        {static_cast<std::size_t>(requested), 5u, sourceSize - store.offset});
    std::memcpy(destination, source + store.offset, count);
    store.offset += count;
    return static_cast<int64_t>(count);
}
int64_t SeekAsset(void*, int64_t, int32_t) { return -1; }
void CloseAsset(void* opaque) { ++static_cast<AssetStore*>(opaque)->closes; }

GpAndroidAssetApiV1 MakeAssetApi() {
    return {sizeof(GpAndroidAssetApiV1), GPLATFORM_ANDROID_ASSET_API_V1,
            &OpenAsset, &AssetSize, &ReadAsset, &SeekAsset, &CloseAsset};
}

struct MockDevice final : IAndroidVulkanShaderModuleDevice {
    int creates{0};
    int destroys{0};
    std::uint32_t lastByteCount{0};
    std::string lastTarget;
    std::string lastHash;
    bool accept{true};
    bool CreateShaderModule(const void*, std::uint32_t bytes, const char* target,
        const char* hash, std::uint64_t* handle, char*, std::uint32_t,
        std::uint32_t* required) noexcept override {
        ++creates;
        lastByteCount = bytes;
        lastTarget = target ? target : "";
        lastHash = hash ? hash : "";
        if (required) *required = 0;
        if (!accept || !handle) return false;
        *handle = 900u + static_cast<std::uint64_t>(creates);
        return true;
    }
    void DestroyShaderModule(std::uint64_t) noexcept override { ++destroys; }
};

ShaderDeviceProfile MakeDevice() {
    return {ShaderBackend::Vulkan, 1, 3, "abi-v1", kInterfaceHash, {}};
}

bool Check(bool condition, const char* expression, int line) {
    if (!condition) std::cerr << "FAIL line " << line << ": " << expression << '\n';
    return condition;
}
#define CHECK(x) do { if (!Check((x), #x, __LINE__)) ++failures; } while (false)
}

int main() {
    int failures = 0;
    std::string error;
    AndroidRuntimeShaderManifest parsed;
    CHECK(AndroidRuntimeShaderManifest::Parse(kManifest, parsed, error));
    CHECK(error.empty());
    CHECK(parsed.Backend() == "vulkan");
    CHECK(parsed.ArtifactCount() == 1);
    const auto* artifact = parsed.Find("BASIC.VERT");
    CHECK(artifact != nullptr);
    if (artifact) {
        CHECK(artifact->assetPath == "shaders/basic.vert.spv");
        CHECK(artifact->sizeBytes == 20);
        CHECK(artifact->Descriptor().requiredCapabilities.empty());
    }

    {
        auto duplicateKey = std::string(kManifest);
        const auto insertion = duplicateKey.find("\"schema\":");
        duplicateKey.insert(insertion, "\"schema\":\"gplatform.android-runtime-manifest.v1\",");
        CHECK(!AndroidRuntimeShaderManifest::Parse(duplicateKey, parsed, error));
        CHECK(error.find("Duplicate JSON object key") != std::string::npos);
    }

    {
        auto unsafe = std::string(kManifest);
        const auto pathAt = unsafe.find("shaders/basic.vert.spv");
        unsafe.replace(pathAt, std::strlen("shaders/basic.vert.spv"), "shaders/../private.spv");
        CHECK(!AndroidRuntimeShaderManifest::Parse(unsafe, parsed, error));
        CHECK(error.find("unsafe identity") != std::string::npos);
    }

    {
        auto targetMismatch = std::string(kManifest);
        const auto targetAt = targetMismatch.find("\"targetEnvironment\":\"vulkan1.3\"");
        targetMismatch.replace(targetAt, std::strlen("\"targetEnvironment\":\"vulkan1.3\""),
                               "\"targetEnvironment\":\"vulkan1.2\"");
        CHECK(!AndroidRuntimeShaderManifest::Parse(targetMismatch, parsed, error));
        CHECK(error.find("target and targetEnvironment disagree") != std::string::npos);
    }

    {
        auto duplicateId = std::string(kManifest);
        const auto artifactAt = duplicateId.find("\"shaderArtifacts\":[");
        auto object = duplicateId.substr(duplicateId.find('{', artifactAt + 19),
                                         duplicateId.find("}]", artifactAt) - duplicateId.find('{', artifactAt + 19) + 1);
        duplicateId.insert(duplicateId.find("}]", artifactAt) + 1, "," + object);
        CHECK(!AndroidRuntimeShaderManifest::Parse(duplicateId, parsed, error));
        CHECK(error.find("duplicate artifact IDs") != std::string::npos);
    }

    {
        const std::string gles = R"json({
          "schema":"gplatform.android-runtime-manifest.v1",
  "exportId":"export-test",
  "project":{"id":"project-test","name":"Runtime Shader Test","version":"1.0.0"},
  "entrySceneId":"scene-main",
  "runtimeApiVersion":"1.0",
  "android":{"applicationId":"com.example.shader_test","abis":["arm64-v8a"]},
  "androidHost":{"abiVersion":1,"assetProviderApiVersion":1,"runtimeLibrary":"libgplatform_runtime.so","gameActivityVersion":"4.4.2","runtimeManifestProviderPath":"gplatform-runtime-manifest.json"},
  "nativeLibraries":{},
  "assets":{"dependencyClosureSha256":"1111111111111111111111111111111111111111111111111111111111111111","dependencies":[]},
  "contentDocuments":[],
  "integration":{
    "level2":{"exporterVersion":"1.0.0"},
    "level5":{"rendererBackend":"opengles","rendererArtifactIds":[]},
    "level6":{"runtimeApiVersion":"1.0","hostContractVersion":"1.0","runtimeArtifactIds":[]},
    "level7":{"audioArtifactIds":[]},
    "level10":{"requestId":"test-request"}
  },
          "renderer":{"backend":"opengles","requiredCapabilities":[]},
          "shaderArtifacts":[{
            "id":"basic.vert","backend":"opengles","path":"shaders/basic.vert.glsl",
            "target":"opengles3.0","targetEnvironment":"opengles3.0",
            "stage":"vert","entryPoint":"main","sha256":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",
            "sourceHash":"cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc","compiler":"GPlatform GLES source cooker","compilerVersion":"1.0.0",
            "sizeBytes":128,"language":"glsl-es","languageVersion":"300 es",
            "validationLevel":"source-policy-only","runtimeCompilationRequired":true,
            "requiredCapabilities":[]
          }]
        })json";
        CHECK(AndroidRuntimeShaderManifest::Parse(gles, parsed, error));
        CHECK(parsed.Backend() == "opengles" && parsed.ArtifactCount() == 1);
        LoadedAndroidShaderModule module;
        auto api = MakeAssetApi();
        AssetStore store;
        MockDevice device;
        AndroidShaderLoadError loadError{};
        CHECK(!parsed.LoadVulkanShaderModule("basic.vert", api, &store, device,
            MakeDevice(), module, loadError));
        CHECK(loadError == AndroidShaderLoadError::UnsupportedBackend);
    }

    {
        auto api = MakeAssetApi();
        AssetStore store;
        AndroidRuntimeShaderManifest runtimeManifest;
        GpAndroidRuntimeHostV1 host{};
        host.struct_size = sizeof(host);
        host.abi_version = GPLATFORM_ANDROID_RUNTIME_ABI_V1;
        host.asset_store = &store;
        host.asset_api = &api;
        host.runtime_manifest_asset_path = AndroidRuntimeShaderManifest::kAssetPath.data();
        CHECK(AndroidRuntimeShaderManifest::LoadFromHost(host, runtimeManifest, error));
        CHECK(store.lastPath == AndroidRuntimeShaderManifest::kAssetPath);
        CHECK(store.closes == 1);
        MockDevice device;
        AndroidShaderLoadError loadError{};
        std::array<char, 256> diagnostic{};
        {
            LoadedAndroidShaderModule module;
            CHECK(runtimeManifest.LoadVulkanShaderModule("basic.vert", api, &store,
                device, MakeDevice(), module, loadError, diagnostic.data(), diagnostic.size()));
            CHECK(module.IsValid());
            CHECK(device.creates == 1 && device.lastByteCount == 20);
            CHECK(device.lastTarget == "vulkan1.3" && device.lastHash == kArtifactHash);
            CHECK(store.lastPath == "shaders/basic.vert.spv");
            CHECK(store.closes == 2);
        }
        CHECK(device.destroys == 1);
    }

    {
        auto api = MakeAssetApi();
        AssetStore store;
        GpAndroidRuntimeHostV1 host{};
        host.struct_size = sizeof(host);
        host.abi_version = GPLATFORM_ANDROID_RUNTIME_ABI_V1 + 1u;
        host.asset_store = &store;
        host.asset_api = &api;
        host.runtime_manifest_asset_path = AndroidRuntimeShaderManifest::kAssetPath.data();
        AndroidRuntimeShaderManifest runtimeManifest;
        CHECK(!AndroidRuntimeShaderManifest::LoadFromHost(host, runtimeManifest, error));
        CHECK(error.find("unsupported manifest path/ABI") != std::string::npos);
        CHECK(store.opens == 0);
    }

    {
        auto api = MakeAssetApi();
        AssetStore store;
        GpAndroidRuntimeHostV1 host{};
        host.struct_size = sizeof(host);
        host.abi_version = GPLATFORM_ANDROID_RUNTIME_ABI_V1;
        host.asset_store = &store;
        host.asset_api = &api;
        host.runtime_manifest_asset_path = "gplatform/incorrect-path.json";
        AndroidRuntimeShaderManifest runtimeManifest;
        CHECK(!AndroidRuntimeShaderManifest::LoadFromHost(host, runtimeManifest, error));
        CHECK(error.find("unsupported manifest path/ABI") != std::string::npos);
        CHECK(store.opens == 0);
    }

    {
        auto api = MakeAssetApi();
        api.abi_version = 77;
        AssetStore store;
        AndroidRuntimeShaderManifest runtimeManifest;
        CHECK(!AndroidRuntimeShaderManifest::LoadFromAssets(api, &store, runtimeManifest, error));
        CHECK(error.find("unsupported ABI") != std::string::npos);
        CHECK(store.opens == 0);
    }

    {
        std::string tooDeep = "{\"schema\":\"gplatform.android-runtime-manifest.v1\",\"renderer\":{\"backend\":\"vulkan\"},\"shaderArtifacts\":[]}";
        for (int i = 0; i < 70; ++i) tooDeep.insert(0, "[");
        CHECK(!AndroidRuntimeShaderManifest::Parse(tooDeep, parsed, error));
    }

    if (failures) {
        std::cerr << failures << " Android runtime shader manifest checks failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "Android runtime shader manifest checks passed\n";
    return EXIT_SUCCESS;
}
