#ifndef GPLATFORM_ANDROID_GAME_SESSION_API_H
#define GPLATFORM_ANDROID_GAME_SESSION_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GPLATFORM_ANDROID_RUNTIME_ABI_V1 1u
#define GPLATFORM_ANDROID_ASSET_API_V1 1u
#define GPLATFORM_ANDROID_RUNTIME_MAX_POINTERS 16u
#define GPLATFORM_ANDROID_RUNTIME_AXIS_COUNT 48u

typedef struct GpAndroidAssetApiV1 {
    uint32_t struct_size;
    uint32_t abi_version;
    void* (*open)(void* asset_store, const char* relative_path);
    int64_t (*size)(void* asset);
    int64_t (*read)(void* asset, void* destination, uint64_t bytes);
    int64_t (*seek)(void* asset, int64_t offset, int32_t whence);
    void (*close)(void* asset);
} GpAndroidAssetApiV1;

#define GPLATFORM_ANDROID_ADS_API_V1 1u

typedef enum GpAndroidAdEventTypeV1 {
    GP_ANDROID_AD_LOADED = 1,
    GP_ANDROID_AD_LOAD_FAILED = 2,
    GP_ANDROID_AD_SHOWN = 3,
    GP_ANDROID_AD_IMPRESSION = 4,
    GP_ANDROID_AD_CLICKED = 5,
    GP_ANDROID_AD_DISMISSED = 6,
    GP_ANDROID_AD_SHOW_FAILED = 7,
    GP_ANDROID_AD_REWARD_EARNED = 8,
    GP_ANDROID_ADS_SDK_INIT_STARTED = 9,
    GP_ANDROID_ADS_SDK_INIT_COMPLETED = 10,
    GP_ANDROID_ADS_SDK_INIT_FAILED = 11,
    GP_ANDROID_ADS_SDK_RETRY_SCHEDULED = 12,
    GP_ANDROID_ADS_ADAPTER_STATUS = 13,
    GP_ANDROID_ADS_PRIVACY_OPTIONS_COMPLETED = 14,
    GP_ANDROID_ADS_PRIVACY_OPTIONS_FAILED = 15
} GpAndroidAdEventTypeV1;

/*
 * Event types 9-12 use unit_key="__gplatform_sdk__"; type 13 uses unit_key
 * for the adapter/component identifier. For all diagnostic types request_id
 * is the initialization attempt, reward_amount is latency in milliseconds,
 * reward_item is the lifecycle component (types 9-12), and message carries
 * the SDK-provided detail / retry_after_ms prefix. Types 14-15 report the
 * completion/failure of a Level 6 privacy-options request; unit_key is
 * __gplatform_privacy__ and message carries a failure detail when present.
 */

typedef struct GpAndroidAdEventV1 {
    uint32_t struct_size;
    uint32_t event_type;
    uint64_t request_id; /* Ad request generation, or SDK initialization attempt for diagnostic types. */
    int32_t error_code;
    int32_t reward_amount; /* Reward amount for ad events; latency in ms for diagnostic events. */
    char unit_key[97];
    char reward_item[65];
    char message[256];
} GpAndroidAdEventV1;

typedef struct GpAndroidAdsApiV1 {
    uint32_t struct_size;
    uint32_t abi_version;
    void* user_data;
    int32_t (*is_ready)(void* user_data);
    int32_t (*load)(void* user_data, const char* unit_key, uint64_t request_id);
    int32_t (*show)(void* user_data, const char* unit_key, uint64_t request_id);
    int32_t (*destroy)(void* user_data, const char* unit_key);
    int32_t (*set_visible)(void* user_data, const char* unit_key, int32_t visible);
    int32_t (*set_foreground)(void* user_data, int32_t foreground);
    int32_t (*poll_event)(void* user_data, GpAndroidAdEventV1* event_out);
    void (*shutdown)(void* user_data);
    /* Optional tail extension: request the UMP privacy form on the Activity main thread. */
    int32_t (*request_privacy_options)(void* user_data);
    /* Optional tail extension: notify the banner manager when the active game scene changes. */
    int32_t (*set_game_screen)(void* user_data, const char* screen_id);
    /* Optional tail extension: expose whether UMP currently requires a game-menu privacy entry. */
    int32_t (*privacy_options_available)(void* user_data);
} GpAndroidAdsApiV1;

typedef struct GpAndroidRuntimeHostV1 {
    uint32_t struct_size;
    uint32_t abi_version;
    void* android_app;       /* Borrowed GameActivity android_app; valid until destroy(). */
    void* asset_manager;     /* Borrowed AAssetManager; valid until destroy(). */
    void* asset_store;       /* Borrowed Level 2 asset store; valid until destroy(). */
    const GpAndroidAssetApiV1* asset_api; /* Borrowed versioned callbacks; valid until destroy(). */
    const char* runtime_manifest_asset_path;
    const GpAndroidAdsApiV1* ads_api;
    void* ads_user_data;
} GpAndroidRuntimeHostV1;

typedef struct GpAndroidInputPointerV1 {
    int32_t id;
    float x;
    float y;
    float pressure;
    float size;
    float axis_x;
    float axis_y;
    float axis_hat_x;
    float axis_hat_y;
    float axis_z;
    float axis_rz;
    float axis_vscroll;
    float axis_hscroll;
    float axes[GPLATFORM_ANDROID_RUNTIME_AXIS_COUNT]; /* Full Android motion-axis set, indexed by AMOTION_EVENT_AXIS_*. */
} GpAndroidInputPointerV1;

typedef struct GpAndroidInputEventV1 {
    uint32_t struct_size;
    uint32_t kind;           /* 1 = key, 2 = motion. */
    int32_t action;          /* Android NDK action value, preserved without lossy remapping. */
    int32_t source;
    int32_t device_id;
    int32_t key_code;
    int32_t meta_state;
    int32_t repeat_count;
    int32_t flags;
    int32_t edge_flags;
    int32_t modifiers;
    int32_t button_state;
    int32_t action_button;
    int32_t classification;
    float precision_x;
    float precision_y;
    int64_t down_time_nanos;
    int64_t event_time_nanos;
    uint32_t pointer_count;
    GpAndroidInputPointerV1 pointers[GPLATFORM_ANDROID_RUNTIME_MAX_POINTERS];
} GpAndroidInputEventV1;

typedef struct GpAndroidDisplayMetricsV1 {
    uint32_t struct_size;
    uint64_t surface_generation;
    int32_t pixel_width;
    int32_t pixel_height;
    int32_t density_dpi;
    int32_t orientation;     /* AConfiguration orientation constant. */
    int32_t rotation;        /* 0 when the host API cannot report display rotation. */
    float refresh_rate_hz;   /* 0 when unavailable. */
} GpAndroidDisplayMetricsV1;

typedef struct GpAndroidRuntimeApiV1 {
    uint32_t struct_size;
    uint32_t abi_version;
    int32_t (*create)(const GpAndroidRuntimeHostV1* host, void** runtime_out);
    void (*destroy)(void* runtime);
    int32_t (*start)(void* runtime);
    void (*pause)(void* runtime);
    void (*resume)(void* runtime);
    void (*stop)(void* runtime);
    /* Return non-zero when the frame update was accepted, including while loading. */
    int32_t (*advance_frame)(void* runtime, double delta_seconds);
    /* Return non-zero only after the game runtime and its required startup content are ready. */
    int32_t (*is_ready)(void* runtime);
    /* Copy/queue the event before returning; do not retain the supplied pointer. */
    int32_t (*on_input_event)(void* runtime, const GpAndroidInputEventV1* event);
    /* Must be non-blocking. Metrics are valid only for the supplied surface generation. */
    void (*on_display_metrics)(void* runtime, const GpAndroidDisplayMetricsV1* metrics);
    void (*on_ad_event)(void* runtime, const GpAndroidAdEventV1* event);
} GpAndroidRuntimeApiV1;

typedef const GpAndroidRuntimeApiV1* (*GpAndroidRuntimeGetApiFn)(uint32_t requested_abi);

#ifdef __cplusplus
}
#endif

#endif /* GPLATFORM_ANDROID_GAME_SESSION_API_H */
