#include <GPlatform/Runtime/Android/AndroidAssetApiAdapter.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string_view>

namespace {
struct FakeAsset {
    const char* bytes{"abcdef"};
    std::int64_t length{6};
    std::int64_t position{0};
};
FakeAsset asset;
std::uint32_t providerVersion = GPLATFORM_ANDROID_ASSET_PROVIDER_ABI_V1;
std::string_view lastPath;
int closes = 0;
int failures = 0;
#define CHECK(x) do { if (!(x)) { std::cerr << "FAIL line " << __LINE__ << ": " #x "\n"; ++failures; } } while (false)
}

extern "C" std::uint32_t gplatform_android_assets_abi_version(void) {
    return providerVersion;
}
extern "C" GpAndroidAsset gplatform_android_asset_open(GpAndroidAssetStore store, const char* path) {
    if (!store || !path) return nullptr;
    lastPath = path;
    asset.position = 0;
    return &asset;
}
extern "C" std::int64_t gplatform_android_asset_size(GpAndroidAsset value) {
    return value ? static_cast<FakeAsset*>(value)->length : -1;
}
extern "C" std::int64_t gplatform_android_asset_read(GpAndroidAsset value, void* destination, std::uint64_t bytes) {
    if (!value || !destination || bytes == 0) return -1;
    auto& current = *static_cast<FakeAsset*>(value);
    if (current.position >= current.length) return 0;
    const auto count = std::min<std::int64_t>(static_cast<std::int64_t>(bytes),
        current.length - current.position);
    std::memcpy(destination, current.bytes + current.position, static_cast<std::size_t>(count));
    current.position += count;
    return count;
}
extern "C" std::int64_t gplatform_android_asset_seek(GpAndroidAsset value, std::int64_t offset, std::int32_t whence) {
    if (!value || whence != SEEK_SET || offset < 0 || offset > asset.length) return -1;
    auto& current = *static_cast<FakeAsset*>(value);
    current.position = offset;
    return current.position;
}
extern "C" void gplatform_android_asset_close(GpAndroidAsset value) {
    if (value) ++closes;
}

int main() {
    using namespace GPlatform::Runtime::Android::AssetApiAdapter;
    const auto api = CreateAndroidAssetApiV1();
    CHECK(api.struct_size == sizeof(GpAndroidAssetApiV1));
    CHECK(api.abi_version == GPLATFORM_ANDROID_ASSET_API_V1);
    CHECK(api.open && api.size && api.read && api.seek && api.close);

    void* store = reinterpret_cast<void*>(1);
    void* opened = api.open(store, "shaders/basic.vert.spv");
    CHECK(opened == &asset);
    CHECK(lastPath == "shaders/basic.vert.spv");
    CHECK(api.size(opened) == 6);
    std::array<char, 4> buffer{};
    CHECK(api.read(opened, buffer.data(), 3) == 3);
    CHECK(std::string_view(buffer.data(), 3) == "abc");
    CHECK(api.seek(opened, 1, SEEK_SET) == 1);
    CHECK(api.read(opened, buffer.data(), 3) == 3);
    CHECK(std::string_view(buffer.data(), 3) == "bcd");
    api.close(opened);
    CHECK(closes == 1);

    providerVersion = GPLATFORM_ANDROID_ASSET_PROVIDER_ABI_V1 + 1u;
    const auto incompatible = CreateAndroidAssetApiV1();
    CHECK(incompatible.abi_version == 0u);
    if (failures) return EXIT_FAILURE;
    std::cout << "Level 2 to Level 6 Android asset API adapter checks passed\n";
    return EXIT_SUCCESS;
}
