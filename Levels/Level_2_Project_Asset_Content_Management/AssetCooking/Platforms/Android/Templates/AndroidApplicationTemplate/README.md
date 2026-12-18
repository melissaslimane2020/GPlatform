# Android Application Template

Template for the generated Android application shell. The launcher Activity subclasses AndroidX `GameActivity`; Gradle enables Prefab and pins `androidx.games:games-activity:4.4.2`; CMake links the AAR-provided `game-activity::game-activity_static` target.

The native glue must come from the GameActivity AAR. Do not compile or link the NDK copy of `android_native_app_glue` into this application. The Java class, manifest native-library metadata, and CMake target must all use the same native library name: `gplatform_android_game`.

The template contains no prebuilt SDK/NDK, signing secrets, local machine paths, or user game assets. Its current native entry point handles lifecycle delivery only and is not a playable game until the Level 6 session, Level 5 renderer, Level 7 audio, and Level 2 runtime asset provider are integrated.
