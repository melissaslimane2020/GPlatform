#pragma once

#include <GPlatform/Android/AndroidAssetProvider.h>
#include <GPlatform/Runtime/Android/AndroidGameSessionApi.h>
#include <cstdint>

namespace GPlatform::Runtime::Android::AssetApiAdapter {

inline void* Open(void* store, const char* relativePath) {
    return gplatform_android_asset_open(static_cast<GpAndroidAssetStore>(store), relativePath);
}

inline std::int64_t Size(void* asset) {
    return gplatform_android_asset_size(static_cast<GpAndroidAsset>(asset));
}

inline std::int64_t Read(void* asset, void* destination, std::uint64_t bytes) {
    return gplatform_android_asset_read(static_cast<GpAndroidAsset>(asset), destination, bytes);
}

inline std::int64_t Seek(void* asset, std::int64_t offset, std::int32_t whence) {
    return gplatform_android_asset_seek(static_cast<GpAndroidAsset>(asset), offset, whence);
}

inline void Close(void* asset) {
    gplatform_android_asset_close(static_cast<GpAndroidAsset>(asset));
}

// The returned table is value-only; it does not own the Level 2 asset store.
// Destroy the store only after the runtime has released every open asset.
[[nodiscard]] inline GpAndroidAssetApiV1 CreateAndroidAssetApiV1() noexcept {
    const auto providerVersion = gplatform_android_assets_abi_version();
    return {
        static_cast<std::uint32_t>(sizeof(GpAndroidAssetApiV1)),
        providerVersion == GPLATFORM_ANDROID_ASSET_PROVIDER_ABI_V1
            ? GPLATFORM_ANDROID_ASSET_API_V1 : 0u,
        &Open,
        &Size,
        &Read,
        &Seek,
        &Close
    };
}

} // namespace GPlatform::Runtime::Android::AssetApiAdapter
