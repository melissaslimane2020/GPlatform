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

typedef struct GpAndroidRuntimeHostV1 {
    uint32_t struct_size;
    uint32_t abi_version;
    void* android_app;       /* Borrowed GameActivity android_app; valid until destroy(). */
    void* asset_manager;     /* Borrowed AAssetManager; valid until destroy(). */
    void* asset_store;       /* Borrowed Level 2 asset store; valid until destroy(). */
    const GpAndroidAssetApiV1* asset_api; /* Borrowed versioned callbacks; valid until destroy(). */
    const char* runtime_manifest_asset_path; /* "gplatform-runtime-manifest.json", relative to the Level 2 provider prefix. */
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
} GpAndroidRuntimeApiV1;

typedef const GpAndroidRuntimeApiV1* (*GpAndroidRuntimeGetApiFn)(uint32_t requested_abi);

#ifdef __cplusplus
}
#endif

#endif /* GPLATFORM_ANDROID_GAME_SESSION_API_H */
