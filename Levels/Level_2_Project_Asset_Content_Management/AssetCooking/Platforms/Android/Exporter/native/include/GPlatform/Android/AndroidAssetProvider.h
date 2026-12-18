#pragma once
#include <stdint.h>
#ifdef __ANDROID__
#include <android/asset_manager.h>
#else
struct AAssetManager;
#endif
#define GPLATFORM_ANDROID_ASSET_PROVIDER_ABI_V1 1u
#ifdef __cplusplus
extern "C" {
#endif
typedef void* GpAndroidAssetStore;
typedef void* GpAndroidAsset;
uint32_t gplatform_android_assets_abi_version(void);
GpAndroidAssetStore gplatform_android_asset_store_create(AAssetManager* manager);
void gplatform_android_asset_store_destroy(GpAndroidAssetStore store);
GpAndroidAsset gplatform_android_asset_open(GpAndroidAssetStore store, const char* relative_path);
int64_t gplatform_android_asset_size(GpAndroidAsset asset);
int64_t gplatform_android_asset_read(GpAndroidAsset asset, void* destination, uint64_t bytes);
int64_t gplatform_android_asset_seek(GpAndroidAsset asset, int64_t offset, int32_t whence);
void gplatform_android_asset_close(GpAndroidAsset asset);
#ifdef __cplusplus
}
#endif
