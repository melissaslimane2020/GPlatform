# Android NDK native build integration

The repository root exposes a dedicated `GPLATFORM_ANDROID_NATIVE_BUILD` mode. It configures the game-side native modules without entering the Windows-only Studio/player build graph. It uses the existing Level-owned targets rather than defining replacement renderer/audio implementations.

## What the native graph builds

| Owner | CMake target | Output / contract |
|---|---|---|
| Level 5 | `GPlatformAndroidGraphicsBackend` | `libgplatform_renderer.so` (Vulkan with capability-checked GLES3 fallback) |
| Level 6 | `GPlatformAndroidHostCoordinator` | Lifecycle/session/renderer/audio coordination interface and host tests |
| Level 7 | `GPlatformAndroidAudio` | `libgplatform_audio.so`, backed by the existing AudioEngine/miniaudio backend |
| Level 2 | `GPlatformAndroidAssetProvider` | NDK-compiled Android AssetManager provider |

`GPlatformAndroidNativeArtifacts` is the aggregate build target. Level 6's coordinator is currently an interface contract, not a concrete engine-session shared library. The aggregate target intentionally does not invent `libgplatform_runtime.so`; Level 6 session composition remains a separate integration gate.

## Configure one ABI per build directory

Use the NDK's official `build/cmake/android.toolchain.cmake`. The locked NDK and CMake versions are read from the Level 2 Toolchain Lock and checked during configure. Keep the build directory isolated per ABI and configuration.

Direct NDK invocation (provide the installed miniaudio header directory if it is not already discoverable):

```bash
cmake -S . -B build/android-arm64 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 \
  -DGPLATFORM_ANDROID_NATIVE_BUILD=ON \
  -DGPLATFORM_MINIAUDIO_INCLUDE_DIR=/path/to/miniaudio/include \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build/android-arm64 --target GPlatformAndroidNativeArtifacts
```

For `x86_64`, use a different build directory and change only `ANDROID_ABI`. Never reuse a CMake cache across ABIs.

When using vcpkg for Android dependencies, configure vcpkg with the Android NDK toolchain as its chainload toolchain and the matching Android triplet. `CMAKE_ANDROID_NDK` must resolve to the same NDK selected by the repository lock.

## Contract and limits

- The Android native mode must be enabled explicitly with `GPLATFORM_ANDROID_NATIVE_BUILD=ON`; it is not the default Windows editor build.
- `CMAKE_ANDROID_NDK`, the official NDK toolchain file, locked NDK revision, locked CMake version, NDK Clang and a supported ABI are mandatory.
- Both `ANDROID_STL` and `CMAKE_ANDROID_STL_TYPE` are set to `c++_shared` before the first `project()` call; this is required because the NDK r28 legacy toolchain reads `ANDROID_STL` and exports it to `CMAKE_ANDROID_STL_TYPE`.
- Renderer, audio and AssetManager provider sources are compiled from their owning Level directories.
- This build does not prove Gradle packaging, GameActivity installation, a playable 3D scene, runtime input mapping, audio-bank playback, 16 KB device operation or device smoke tests.
- Do not claim Android native build success until configure and build have run with an installed SDK/NDK and dependency set for each ABI.
