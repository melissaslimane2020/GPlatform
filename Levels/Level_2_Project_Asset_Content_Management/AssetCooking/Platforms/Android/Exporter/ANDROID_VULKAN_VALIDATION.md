# Android Vulkan Validation Layers

Level 2 owns the pinned Khronos binary archive, ABI/integrity/provenance verification,
per-app Android provisioning, reversible device settings, and the Release
artifact denylist. Level 5 owns runtime layer enumeration, instance activation,
debug-utils callbacks, and renderer-side diagnostic status. Level 10 must show
the distinction between requested, enumerated, enabled, and callback-observed
states; a UI selection or ADB setting is not proof that a layer loaded.

## Runtime integration in Level 5

The Android Vulkan backend exposes an additive version-1 C ABI:

- `gplatform_android_renderer_configure_validation` configures the profile
  before `attach_window`.
- `gplatform_android_renderer_get_validation_status` reports the requested
  mode, whether the Khronos layer was enumerated/enabled, debug-utils state,
  configured validation features, and error/warning/dropped-message counters.
- `gplatform_android_renderer_pop_validation_message` drains owned diagnostic
  text from a fixed-capacity queue.

The profile mode bits are Core (bit 0), Best Practices (bit 1),
Synchronization Validation (bit 2), and GPU-Assisted (bit 3). The default mode
is Disabled and debug-utils is off by default. Required layer/feature requests
fail Vulkan initialization rather than silently downgrading. Optional missing
layers/features remain explicitly unavailable. GPU-Assisted status means the
feature was configured in the instance create chain; it is not a universal
proof that every device/driver can instrument every shader workload.

The callback subscribes to warning/error severities, copies message IDs and
text into a bounded 64-entry queue, never performs file/network/UI work, and
counts messages dropped when the queue is contended or full. The debug
messenger is destroyed before the Vulkan instance. The renderer must be
configured before attaching a window. Surface fallback to GLES does not count
as a Vulkan validation session.

## Pin and verify the Khronos Android binary archive

Do not use an unpinned `latest` asset or copy a host desktop layer into an
Android ABI directory. Obtain the Khronos Android binary ZIP from a reviewed
release, independently verify the upstream release asset and license, then
create a reviewed lock file using
schema/`gplatform-android-vulkan-validation-lock.v1.schema.json`.

The lock pins:

- Immutable Khronos release tag, official Android binary ZIP URL, and whole-archive SHA-256.
- Per-ABI shared-library paths, SHA-256 digests, and ELF machine values.
- A separately retained official LICENSE.txt URL, SHA-256, and SPDX identifier.

No release tag, archive hash, per-ABI binary hash, or license digest is invented or committed by GPlatform. The verifier rejects a lock with an unresolved/latest release, wrong upstream, unsafe paths, missing ABI records, or malformed digests.

Run from the installed/source Android Exporter Python directory:

```powershell
python gplatform_android_vulkan_validation.py --project-dir <generated-android-project> verify --lock <reviewed-validation-lock.json> --layer-archive <android-binaries.zip> --license-file <LICENSE.txt>
```

Verification checks the whole archive hash, ZIP integrity, each locked ABI binary hash, ELF type and machine, and the separately retained license hash/text. Android does not use the desktop JSON layer manifest for this loading path. The verifier does not download the layer or treat a filename as provenance.

## Begin and restore a per-app local-storage session

The target app must already be installed, debuggable, and stopped (not running). Select one explicit,
authorized ADB serial. The tool rejects unsupported Android versions, devices
without a matching locked ABI, non-debuggable targets, and a pre-existing
`libVkLayer_khronos_validation.so` in the app's private directory (it will not
overwrite app data).

```powershell
python gplatform_android_vulkan_validation.py --project-dir <generated-android-project> begin --serial <adb-serial> --package com.example.game.debug --lock <reviewed-validation-lock.json> --layer-archive <android-binaries.zip> --license-file <LICENSE.txt> --session <outside-project>/vulkan-validation-session.json

# Run the deterministic renderer test workload and collect the Level 5
# validation status/callback messages before ending the session.

python gplatform_android_vulkan_validation.py --project-dir <generated-android-project> end --serial <same-adb-serial> --session <outside-project>/vulkan-validation-session.json
```

Before changing settings, begin snapshots all four existing GPU debug global
settings. It extracts only the locked ABI library, pushes it to a temporary
ADB location, copies it into the debuggable target app's private storage using
`run-as`, verifies the file, enables the Khronos layer for that exact app, reads
settings back, and records a device-bound session sidecar. The temporary ADB
copy is removed after staging. The raw device serial is not stored; the sidecar
contains a SHA-256 serial reference. Session files are rejected inside the
generated project/source tree.

Close the target app before End. End restores each previous value (or deletes keys that were previously unset),
verifies the read-back state, and removes only the private layer library copied
by that session. If provisioning or restoration is interrupted, the session
remains marked for cleanup; retry `end` with the same physical device serial.
Do not manually delete an incomplete session record before device state has
been restored.

The ADB settings only request loader injection. They do not prove the process
enumerated or loaded `VK_LAYER_KHRONOS_validation`. Runtime proof must come
from the Level 5 status API after Vulkan instance creation. Distinguish:

1. Requested profile.
2. Layer enumerated by the Android Vulkan loader.
3. Layer enabled in successful `vkCreateInstance`.
4. Debug messenger created.
5. Callback messages observed (or zero observed after a defined workload).

A zero-message run is meaningful only when layer-enabled evidence and the
workload/test duration are recorded. Emulator-only evidence does not qualify
a physical GPU/driver.

## Release artifact exclusion

The Android build artifact inspector now rejects, for non-debuggable Release
APK/AAB artifacts:

- Khronos validation layer shared libraries.
- Khronos validation layer manifest files or JSON entries identifying
  `VK_LAYER_KHRONOS_validation`.
- `com.android.graphics.injectLayers.enable` development injection metadata
  in the packaged Android manifest.

The audit inspects the final APK/AAB contents and manifest, not a Gradle
property. APK manifests are decoded with aapt2; AAB protobuf manifests are
decoded for every module with the pinned bundletool version. A missing or
mismatched bundletool pin fails the AAB Release audit closed. A failed audit
blocks the build report from becoming verified. Debug/Profile diagnostic
variants remain separate from Release.

## Current acceptance boundary

The Level 5 Android backend currently performs Vulkan surface/swapchain
bring-up and clear/present, with a capability-checked GLES fallback. It is not
yet the complete 3D renderer: scene/model submission, graphics pipelines,
descriptor/resource binding, swapchain recreation, and device-loss recovery
remain separate implementation gates. The validation C ABI and package/session
tooling do not turn the clear/present backend into a playable 3D runtime.

The current Level 10 panel provisions/restores the external layer session but
does not yet select the Level 5 validation mode or stream live severity counts
and VUID/object/frame-grouped diagnostics into the editor. The C++ adapter
exposes the runtime status/message API to the game host, but the generated
GameActivity host has not yet connected that stream to the editor report UI.
The resolver verifies a locally supplied official archive against a reviewed
lock; it does not yet download/cache releases automatically. No real release
lock is committed until an exact Android archive, per-ABI binaries, and
license digest have been independently pinned.

Before production acceptance, run the Vulkan backend C++ contract test with
the Android NDK, run the Level 2 Python contract tests, build both supported
ABIs with the pinned NDK, exercise actual validation-layer activation and
controlled callback output on physical devices, verify synchronization/GPU-AV
capability behavior, connect runtime status and diagnostics to Level 10, and
inspect final Release APK/AAB outputs. Do not claim these device/build checks
from source registration alone.
