# AssetCooking is the sole owner of project cooking, package assembly,
include(GNUInstallDirs)

# extraction, export orchestration, and the GPlatformCooker CLI.
if(NOT TARGET GPlatformRuntime)
    message(FATAL_ERROR "AssetCooking must be added after GPlatformRuntime is defined.")
endif()

add_library(GPlatformAssetCookingObjects OBJECT
    src/AssetCooker.cpp
    src/ProjectExportService.cpp
)

# 3D material, skeleton and LOD artifacts are cooked by Level 2-owned modules.
add_subdirectory(3D/MaterialCooker)
add_subdirectory(3D/SkeletonCooker)
add_subdirectory(3D/LODCooker)
gplatform_configure_runtime_object(GPlatformAssetCookingObjects)
target_include_directories(GPlatformAssetCookingObjects PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformAssetCookingObjects>)
target_include_directories(GPlatformRuntime PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)

add_executable(GPlatformCooker tools/CookerMain.cpp)
target_include_directories(GPlatformCooker PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_definitions(GPlatformCooker PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformCooker PRIVATE GPlatformRuntime ole32 windowscodecs)
if(MSVC)
    set_property(TARGET GPlatformCooker PROPERTY MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
    target_compile_options(GPlatformCooker PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformCooker PRIVATE /WX)
    endif()
endif()

# All unit, integration, and host-side Android exporter tests follow the same
# repository-wide opt-in switch. Production targets remain available with tests OFF.
if(GPLATFORM_BUILD_TESTS)
    add_subdirectory(tests)

    # Android export is a host-side Python tool. Register its deterministic
    # contract suite only when the repository test policy is enabled.
    find_package(Python3 3.10 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
    add_test(NAME GPlatform.AndroidExporterContract
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_exporter.py")
    set_tests_properties(GPlatform.AndroidExporterContract PROPERTIES
        LABELS "android;export;manifest;generator" TIMEOUT 60)
    add_test(NAME GPlatform.AndroidToolchainResolver
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_toolchain.py")
    set_tests_properties(GPlatform.AndroidToolchainResolver PROPERTIES
        LABELS "android;toolchain;compatibility" TIMEOUT 60)
    add_test(NAME GPlatform.AndroidShaderPipeline
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_shader_pipeline.py")
    set_tests_properties(GPlatform.AndroidShaderPipeline PROPERTIES
        LABELS "android;shader;vulkan;spirv;asset-pipeline" TIMEOUT 120)
    add_test(NAME GPlatform.AndroidGlesShaderPipeline
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_gles_shader_pipeline.py")
    set_tests_properties(GPlatform.AndroidGlesShaderPipeline PROPERTIES
        LABELS "android;shader;opengles;glsl-es;asset-pipeline" TIMEOUT 60)
    add_test(NAME GPlatform.AndroidBuildArtifacts
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_build.py")
    set_tests_properties(GPlatform.AndroidBuildArtifacts PROPERTIES
        LABELS "android;build;artifact;symbols" TIMEOUT 60)
    add_test(NAME GPlatform.AndroidVulkanValidation
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_vulkan_validation.py")
    set_tests_properties(GPlatform.AndroidVulkanValidation PROPERTIES
        LABELS "android;vulkan;validation;layer;adb;release-gate" TIMEOUT 90)
    add_test(NAME GPlatform.AndroidNativeBuild
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_native_build.py")
    set_tests_properties(GPlatform.AndroidNativeBuild PROPERTIES
        LABELS "android;ndk;cmake;native" TIMEOUT 60)
    add_test(NAME GPlatform.AndroidNativeSymbols
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_symbols.py")
    set_tests_properties(GPlatform.AndroidNativeSymbols PROPERTIES
        LABELS "android;lldb;symbols;elf" TIMEOUT 60)
    add_test(NAME GPlatform.AndroidBuildJdk
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_build_jdk.py")
    set_tests_properties(GPlatform.AndroidBuildJdk PROPERTIES
        LABELS "android;gradle;jdk" TIMEOUT 60)
    add_test(NAME GPlatform.AndroidAdbOrchestrator
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_adb.py")
    set_tests_properties(GPlatform.AndroidAdbOrchestrator PROPERTIES
        LABELS "android;adb;deployment;device" TIMEOUT 60)
    add_test(NAME GPlatform.AndroidEmulatorOrchestrator
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_emulator.py")
    set_tests_properties(GPlatform.AndroidEmulatorOrchestrator PROPERTIES
        LABELS "android;emulator;avd;boot;device" TIMEOUT 60)
    add_test(NAME GPlatform.AndroidGPUProfiling
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_gpu_profiling.py")
    set_tests_properties(GPlatform.AndroidGPUProfiling PROPERTIES
        LABELS "android;agi;gpu;profiling;device" TIMEOUT 60)
    add_test(NAME GPlatform.AndroidAPAProvider
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_apa_provider.py")
    set_tests_properties(GPlatform.AndroidAPAProvider PROPERTIES
        LABELS "android;apa;perfetto;gpu;cpu;memory;thermal" TIMEOUT 60)
    add_test(NAME GPlatform.AndroidVisualBaseline
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_visual_baseline.py")
    set_tests_properties(GPlatform.AndroidVisualBaseline PROPERTIES
        LABELS "android;visual;png;baseline;regression" TIMEOUT 60)
    add_test(NAME GPlatform.AndroidGradleContract
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_gradle_contract.py")
    set_tests_properties(GPlatform.AndroidGradleContract PROPERTIES
        LABELS "android;gradle;profile;manifest;variant" TIMEOUT 60)
    add_test(NAME GPlatform.AndroidDiagnostics
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_diagnostics.py")
    set_tests_properties(GPlatform.AndroidDiagnostics PROPERTIES
        LABELS "android;profiler;trace;privacy;instrumentation" TIMEOUT 60)
    add_test(NAME GPlatform.AndroidStudioProfiler
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Tests/test_android_studio_profiler.py")
    set_tests_properties(GPlatform.AndroidStudioProfiler PROPERTIES
        LABELS "android;profiler;session;symbols;trace;power" TIMEOUT 60)
    endif()
endif()

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/gplatform_android_exporter.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/gplatform_android_toolchain.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/gplatform_android_shader_pipeline.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/gplatform_android_gles_shader_pipeline.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/gplatform_android_build.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/gplatform_android_native_build.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/gplatform_android_symbols.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/gplatform_android_adb.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/gplatform_android_emulator.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/gplatform_android_gpu_profiling.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/gplatform_android_apa_provider.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/gplatform_android_studio_profiler.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/gplatform_android_vulkan_validation.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/compare_android_visual_baseline.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/python/compose_android_export_manifest.py"
    DESTINATION "${CMAKE_INSTALL_BINDIR}/GPlatform/AndroidExporter")
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/toolchain/android-toolchain.lock.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/toolchain/android-shader-toolchain.lock.json"
    DESTINATION "${CMAKE_INSTALL_BINDIR}/GPlatform/toolchain")
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-export-manifest.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-runtime-manifest.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-profile.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-toolchain-lock.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-toolchain-report.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-shader-toolchain-lock.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-shader-build.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-gles-shader-build.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-native-symbol-manifest.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-emulator-profiles.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-emulator-session.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-gpu-profile-session.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-apa-session.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-apa-metrics.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-studio-profiler-session.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-visual-comparison.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-screenshot.v1.schema.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/schema/gplatform-android-vulkan-validation-lock.v1.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/GPlatform/Android")
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/profiles/android-emulator-profiles.v1.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/profiles/android-studio-profiler-scenarios.v1.json"
    DESTINATION "${CMAKE_INSTALL_BINDIR}/GPlatform/profiles")
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/ANDROID_EMULATOR.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/ANDROID_GPU_PROFILING.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/Exporter/ANDROID_VULKAN_VALIDATION.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/IDE/AndroidStudio/DOC/22_Android_Studio_Profiler_CPU_Memory_Power_Production_Guide.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/Android/IDE/AndroidStudio/DOC/24_Android_Shader_Compiler_Production_Integration_Guide.md"
    DESTINATION "${CMAKE_INSTALL_DOCDIR}/GPlatform/Android")

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform"
)

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../Levels/Level_5_Rendering_and_3D_Engine/ShaderPipeline/schema/gplatform-shader-interface-contract.v1.schema.json"
    DESTINATION "share/GPlatform/ShaderPipeline/schema")
