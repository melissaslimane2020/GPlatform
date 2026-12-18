#include "GPlatform/Android/AndroidAssetProvider.h"
#include <android/asset_manager.h>
#include <algorithm>
#include <cstring>
#include <cstdio>
#include <new>
#include <string>
#include <string_view>

namespace {
struct AssetStore final { AAssetManager* manager{}; };
bool ValidPath(const char* path, std::string& normalized) {
    if (!path) return false;
    const std::string_view value(path);
    if (value.empty() || value.size() > 1024 || value.front() == '/' ||
        value.find('\\') != std::string_view::npos || value.find(':') != std::string_view::npos)
        return false;
    std::size_t begin = 0;
    while (begin <= value.size()) {
        const auto end = value.find('/', begin);
        const auto part = value.substr(begin, end == std::string_view::npos ? value.size() - begin : end - begin);
        if (part.empty() || part == "." || part == "..") return false;
        for (const unsigned char ch : part) if (ch < 0x20 || ch == 0x7f) return false;
        if (end == std::string_view::npos) break;
        begin = end + 1;
    }
    normalized = "gplatform/";
    normalized.append(value);
    return true;
}
}
extern "C" {
uint32_t gplatform_android_assets_abi_version(void) { return GPLATFORM_ANDROID_ASSET_PROVIDER_ABI_V1; }
GpAndroidAssetStore gplatform_android_asset_store_create(AAssetManager* manager) {
    if (!manager) return nullptr;
    return static_cast<GpAndroidAssetStore>(new (std::nothrow) AssetStore{manager});
}
void gplatform_android_asset_store_destroy(GpAndroidAssetStore store) {
    delete static_cast<AssetStore*>(store);
}
GpAndroidAsset gplatform_android_asset_open(GpAndroidAssetStore store, const char* relativePath) {
    auto* owner = static_cast<AssetStore*>(store);
    if (!owner || !owner->manager) return nullptr;
    std::string path;
    if (!ValidPath(relativePath, path)) return nullptr;
    return static_cast<GpAndroidAsset>(AAssetManager_open(owner->manager, path.c_str(), AASSET_MODE_STREAMING));
}
int64_t gplatform_android_asset_size(GpAndroidAsset asset) {
    auto* file = static_cast<AAsset*>(asset);
    return file ? AAsset_getLength64(file) : -1;
}
int64_t gplatform_android_asset_read(GpAndroidAsset asset, void* destination, uint64_t bytes) {
    auto* file = static_cast<AAsset*>(asset);
    if (!file || (!destination && bytes) || bytes > static_cast<uint64_t>(INT32_MAX)) return -1;
    return AAsset_read(file, destination, static_cast<size_t>(bytes));
}
int64_t gplatform_android_asset_seek(GpAndroidAsset asset, int64_t offset, int32_t whence) {
    auto* file = static_cast<AAsset*>(asset);
    if (!file || (whence != SEEK_SET && whence != SEEK_CUR && whence != SEEK_END)) return -1;
    return AAsset_seek64(file, offset, whence);
}
void gplatform_android_asset_close(GpAndroidAsset asset) {
    if (asset) AAsset_close(static_cast<AAsset*>(asset));
}
}
