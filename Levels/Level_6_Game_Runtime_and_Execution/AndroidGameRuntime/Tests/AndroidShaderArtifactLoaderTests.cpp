#include <GPlatform/Runtime/Android/AndroidShaderArtifactLoader.hpp>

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

struct AssetStore {
    std::vector<std::byte> bytes;
    std::string lastPath;
    std::size_t offset{0};
    std::size_t maxRead{3};
    int opens{0};
    int closes{0};
    bool allowOpen{true};
    bool failRead{false};
};

void* OpenAsset(void* opaque, const char* path) {
    auto& store = *static_cast<AssetStore*>(opaque);
    ++store.opens;
    store.lastPath = path ? path : "";
    store.offset = 0;
    return store.allowOpen && path ? opaque : nullptr;
}
int64_t AssetSize(void* opaque) {
    return static_cast<int64_t>(static_cast<AssetStore*>(opaque)->bytes.size());
}
int64_t ReadAsset(void* opaque, void* destination, uint64_t requested) {
    auto& store = *static_cast<AssetStore*>(opaque);
    if (store.failRead || !destination || store.offset >= store.bytes.size()) return -1;
    const auto count = std::min<std::size_t>(
        {static_cast<std::size_t>(requested), store.maxRead, store.bytes.size() - store.offset});
    std::memcpy(destination, store.bytes.data() + store.offset, count);
    store.offset += count;
    return static_cast<int64_t>(count);
}
int64_t SeekAsset(void*, int64_t, int32_t) { return -1; }
void CloseAsset(void* opaque) { ++static_cast<AssetStore*>(opaque)->closes; }

struct MockDevice final : IAndroidVulkanShaderModuleDevice {
    bool accept{true};
    int creates{0};
    int destroys{0};
    std::uint32_t lastByteCount{0};
    std::string lastTarget;
    std::string lastSha;
    std::uint64_t nextHandle{41};
    bool CreateShaderModule(const void*, std::uint32_t byteCount, const char* target,
        const char* sha, std::uint64_t* handle, char* diagnostic,
        std::uint32_t capacity, std::uint32_t* required) noexcept override {
        ++creates;
        lastByteCount = byteCount;
        lastTarget = target ? target : "";
        lastSha = sha ? sha : "";
        if (required) *required = 0;
        if (handle) *handle = 0;
        if (!accept) {
            constexpr char message[] = "mock renderer rejected shader";
            if (diagnostic && capacity) {
                const auto count = std::min<std::size_t>(sizeof(message), capacity);
                std::memcpy(diagnostic, message, count);
                diagnostic[capacity - 1] = '\0';
            }
            return false;
        }
        if (handle) *handle = nextHandle++;
        return handle != nullptr;
    }
    void DestroyShaderModule(std::uint64_t) noexcept override { ++destroys; }
};

GpAndroidAssetApiV1 MakeAssetApi() {
    return {sizeof(GpAndroidAssetApiV1), GPLATFORM_ANDROID_ASSET_API_V1,
            &OpenAsset, &AssetSize, &ReadAsset, &SeekAsset, &CloseAsset};
}

AndroidShaderArtifactDescriptor MakeArtifact(
    std::string_view path = "shaders/basic.vert.spv",
    std::uint64_t size = 20,
    std::string_view backend = "vulkan") {
    return {"basic.vert", backend, path, "vulkan1.3", "spv1.6", "vert", "main",
            "abi-v1", kInterfaceHash, kArtifactHash,
            size, {}};
}

ShaderDeviceProfile MakeDevice(std::uint32_t major = 1, std::uint32_t minor = 3) {
    return {ShaderBackend::Vulkan, major, minor, "abi-v1",
            kInterfaceHash, {}};
}

bool Check(bool condition, const char* expression, int line) {
    if (!condition) std::cerr << "FAIL line " << line << ": " << expression << '\n';
    return condition;
}
#define CHECK(x) do { if (!Check((x), #x, __LINE__)) ++failures; } while (false)
}

int main() {
    int failures = 0;
    auto api = MakeAssetApi();
    AssetStore store;
    store.bytes.resize(20, std::byte{0x2a});
    MockDevice device;
    AndroidShaderLoadError error{};
    std::array<char, 256> diagnostic{};

    {
        LoadedAndroidShaderModule module;
        const auto artifact = MakeArtifact();
        CHECK(LoadAndroidVulkanShaderModule(api, &store, device, artifact, MakeDevice(),
                                             module, error, diagnostic.data(), diagnostic.size()));
        CHECK(error == AndroidShaderLoadError::None);
        CHECK(module.IsValid() && module.Handle() == 41);
        CHECK(store.lastPath == "shaders/basic.vert.spv");
        CHECK(store.offset == 20 && store.closes == 1);
        CHECK(device.creates == 1 && device.lastByteCount == 20);
        CHECK(device.lastTarget == "vulkan1.3" && device.lastSha == std::string(kArtifactHash));
        LoadedAndroidShaderModule moved(std::move(module));
        CHECK(moved.IsValid() && !module.IsValid());
        CHECK(device.destroys == 0);
    }
    CHECK(device.destroys == 1);

    {
        const auto artifact = MakeArtifact("shaders/../private.spv");
        LoadedAndroidShaderModule module;
        const int opensBefore = store.opens;
        CHECK(!LoadAndroidVulkanShaderModule(api, &store, device, artifact, MakeDevice(), module, error));
        CHECK(error == AndroidShaderLoadError::InvalidAssetPath);
        CHECK(store.opens == opensBefore);
    }

    {
        const auto artifact = MakeArtifact("shaders/basic.vert.spv", 24);
        LoadedAndroidShaderModule module;
        CHECK(!LoadAndroidVulkanShaderModule(api, &store, device, artifact, MakeDevice(), module, error));
        CHECK(error == AndroidShaderLoadError::AssetSizeMismatch);
        CHECK(store.closes == 2);
    }

    {
        store.allowOpen = false;
        LoadedAndroidShaderModule module;
        CHECK(!LoadAndroidVulkanShaderModule(api, &store, device, MakeArtifact(), MakeDevice(), module, error));
        CHECK(error == AndroidShaderLoadError::AssetOpenFailed);
        store.allowOpen = true;
    }

    {
        store.failRead = true;
        LoadedAndroidShaderModule module;
        CHECK(!LoadAndroidVulkanShaderModule(api, &store, device, MakeArtifact(), MakeDevice(), module, error));
        CHECK(error == AndroidShaderLoadError::AssetReadFailed);
        store.failRead = false;
    }

    {
        LoadedAndroidShaderModule module;
        CHECK(!LoadAndroidVulkanShaderModule(api, &store, device, MakeArtifact(), MakeDevice(1, 2), module, error));
        CHECK(error == AndroidShaderLoadError::DeviceIncompatible);
    }

    {
        LoadedAndroidShaderModule module;
        CHECK(!LoadAndroidVulkanShaderModule(api, &store, device,
            MakeArtifact("shaders/basic.vert.glsl", 20, "opengles"), MakeDevice(), module, error));
        CHECK(error == AndroidShaderLoadError::UnsupportedBackend);
    }

    {
        device.accept = false;
        LoadedAndroidShaderModule module;
        CHECK(!LoadAndroidVulkanShaderModule(api, &store, device, MakeArtifact(), MakeDevice(),
            module, error, diagnostic.data(), diagnostic.size()));
        CHECK(error == AndroidShaderLoadError::RendererRejectedModule);
        CHECK(std::string(diagnostic.data()).find("mock renderer rejected shader") != std::string::npos);
        device.accept = true;
    }

    {
        auto invalidApi = api;
        invalidApi.abi_version = 99;
        LoadedAndroidShaderModule module;
        CHECK(!LoadAndroidVulkanShaderModule(invalidApi, &store, device, MakeArtifact(),
            MakeDevice(), module, error));
        CHECK(error == AndroidShaderLoadError::InvalidAssetApi);
    }

    if (failures) {
        std::cerr << failures << " Android shader loader checks failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "Android shader asset loader checks passed\n";
    return EXIT_SUCCESS;
}
