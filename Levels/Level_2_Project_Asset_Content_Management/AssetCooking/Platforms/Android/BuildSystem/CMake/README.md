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
## Level 2 CMake Native Build Orchestrator

The repository now provides Exporter/python/gplatform_android_native_build.py. It is the Level 2 orchestration entry point for the existing root CMake Android mode. It does not maintain a second source list: the root CMake graph consumes the renderer, audio and AssetManager provider sources from their owning Levels.

Run it from a clean GPlatform checkout after installing the exact SDK/NDK/CMake lock and the miniaudio development header:

~~~sh
python Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_native_build.py \
  --output <android-export-workspace>/native \
  --abi arm64-v8a --abi x86_64 \
  --variant debug \
  --miniaudio-include <vcpkg-installed-android-triplet>/include
~~~

The tool resolves CMake and NDK through the Level 2 Toolchain Resolver, requires a clean Git worktree, verifies the locked NDK/CMake revisions, and invokes the official NDK toolchain file. Every ABI and variant receives an isolated CMake cache. It uses Ninja, passes the locked minSdk and the shared c++_shared policy, and never invokes global Gradle or Android Studio.

The output directory contains only the built shared libraries, full configure/build logs and gplatform-native-build-manifest.json. The manifest records source revision, toolchain, ABI, target ownership, SHA-256, ELF machine and 16 KiB PT_LOAD validation. Configure/build caches are discarded after successful artifact collection. The output directory must be absent or empty; failed builds leave it unchanged.

The CMake graph currently produces the Level 5 renderer and Level 7 audio shared libraries plus the Level 2 static AssetManager provider. Level 6 currently exposes lifecycle/coordinator interfaces and does not produce a concrete game-session runtime shared library. The manifest therefore reports runtimeArtifactStatus=not-produced; this is intentional and must not be interpreted as a playable runtime.

To connect the outputs to the Android export, set nativeBuild.enabled=true in the Android profile and point nativeArtifactsRoot at the orchestrator output directory. The manifest composer verifies the CMake build manifest and artifact hashes, replaces any stale profile renderer/audio records with the just-built outputs, and derives Level 5/7 artifact IDs. The Android project generator then imports these ABI-specific libraries into the generated GameActivity CMake target and copies them under app/src/main/jniLibs/<abi>/. AGP packages the imported libraries with the application. A missing Level 6 runtime remains a visible integration gate.

Do not report this cross-compile as device validation, 3D scene rendering, audio-bank playback or production readiness. Those require Gradle packaging and real Android device/runtime tests.
