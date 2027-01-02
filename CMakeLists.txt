cmake_minimum_required(VERSION 3.25)

# Android native builds use one shared C++ runtime across the renderer/audio/host
# shared-library boundary. This must be selected before project() loads the Android toolchain.
option(GPLATFORM_ANDROID_NATIVE_BUILD
    "Build GPlatform's Android native runtime dependencies with the official NDK toolchain"
    OFF)
if(GPLATFORM_ANDROID_NATIVE_BUILD)
    # NDK r28's recommended legacy toolchain reads ANDROID_STL first and then
    # exports it to CMAKE_ANDROID_STL_TYPE during toolchain initialization.
    set(ANDROID_STL "c++_shared" CACHE STRING
        "GPlatform Android native libraries share the NDK libc++ runtime" FORCE)
    set(CMAKE_ANDROID_STL_TYPE "c++_shared" CACHE STRING
        "GPlatform Android native libraries share the NDK libc++ runtime" FORCE)
endif()

# Enable modern MSVC runtime selection before the first project() call.
cmake_policy(SET CMP0091 NEW)

project(GPlatform VERSION 0.1.0 LANGUAGES CXX)

# One repository-wide test switch. BUILD_TESTING is kept as a CTest
# compatibility alias and remains OFF unless tests are explicitly requested.
if(DEFINED BUILD_TESTING AND BUILD_TESTING)
    set(GPLATFORM_BUILD_TESTS ON CACHE BOOL "Build GPlatform unit and integration tests" FORCE)
else()
    option(GPLATFORM_BUILD_TESTS "Build GPlatform unit and integration tests" OFF)
endif()
option(BUILD_TESTING "Compatibility switch consumed by CTest-based subprojects" ${GPLATFORM_BUILD_TESTS})
if(GPLATFORM_BUILD_TESTS AND NOT BUILD_TESTING)
    set(BUILD_TESTING ON CACHE BOOL "Compatibility switch consumed by CTest-based subprojects" FORCE)
endif()

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
    message(FATAL_ERROR
        "GPlatform requires an out-of-source build; generated files must never create a repository-root Config directory.")
endif()

# Enforce the repository layout before any product target is configured.
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DREPOSITORY_ROOT=${PROJECT_SOURCE_DIR}"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyRepositoryLayout.cmake"
    RESULT_VARIABLE _gplatform_layout_result)
if(NOT _gplatform_layout_result EQUAL 0)
    message(FATAL_ERROR "GPlatform repository layout/ownership verification failed.")
endif()

# Android builds compile only the native game-side modules. The Windows editor/player
# remains a separate product and must never be pulled into the Android NDK build graph.
if(GPLATFORM_ANDROID_NATIVE_BUILD)
    if(NOT ANDROID)
        message(FATAL_ERROR
            "GPLATFORM_ANDROID_NATIVE_BUILD requires the official Android NDK CMake toolchain.")
    endif()
    # Android returns before the desktop test setup below. Enable CTest at the
    # repository root so EGL-backed renderer tests are discoverable by ctest.
    if(GPLATFORM_BUILD_TESTS)
        enable_testing()
    endif()
    add_subdirectory(
        Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/BuildSystem/CMake/GPlatformAndroidNative)
    return()
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GPLATFORM_AUDIO_ONLY_BUILD "Configure only the platform-independent GPlatform audio library" OFF)
option(GPLATFORM_AUDIO_BUILD_TESTS "Build standalone, device-independent audio tests" ${GPLATFORM_BUILD_TESTS})
option(ENGINE_BUILD_TESTS "Build Level 6 EngineRuntime tests" ${GPLATFORM_BUILD_TESTS})
option(ENGINE_BUILD_EXAMPLES "Build standalone EngineRuntime examples" OFF)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "GPlatform requires a 64-bit (x64/arm64) toolchain.")
endif()

# Audio is deliberately buildable without the Windows editor, renderer, or runtime.
# This mode is suitable for independent desktop/mobile toolchain builds.
if(GPLATFORM_AUDIO_ONLY_BUILD)
    if(GPLATFORM_BUILD_TESTS OR GPLATFORM_AUDIO_BUILD_TESTS)
        enable_testing()
    endif()

    add_subdirectory(Levels/Level_7_Audio_Engine_and_Audio_Workstation)

    # Treat audio independence as an enforced build-graph contract, not just a
    # convention. The standalone profile must configure Level 7 without adding
    # the renderer, game runtime, or Studio/editor trees as root subdirectories.
    get_property(_gplatform_audio_only_subdirectories DIRECTORY PROPERTY SUBDIRECTORIES)
    foreach(_forbidden_directory IN ITEMS
        "Levels/Level_5_Rendering_and_3D_Engine"
        "Levels/Level_6_Game_Runtime_and_Execution"
        "Levels/Level_10_Studio_Interface_and_User_Experience")
        list(FIND _gplatform_audio_only_subdirectories
            "${PROJECT_SOURCE_DIR}/${_forbidden_directory}" _forbidden_directory_index)
        if(NOT _forbidden_directory_index EQUAL -1)
            message(FATAL_ERROR
                "GPLATFORM_AUDIO_ONLY_BUILD must not configure ${_forbidden_directory}.")
        endif()
    endforeach()

    # Fail configuration if a future Level 7 change introduces a direct
    # dependency on one of the forbidden product/runtime targets.
    foreach(_forbidden_target IN ITEMS
        GPlatformRuntime
        GPlatformRuntimeExecution
        GPlatformRuntimeBuild
        GPlatformRuntimeRenderer
        GPlatformWindowsEditorHost)
        if(TARGET ${_forbidden_target})
            message(FATAL_ERROR
                "GPLATFORM_AUDIO_ONLY_BUILD unexpectedly created forbidden target '${_forbidden_target}'.")
        endif()
    endforeach()

    # Level 7 owns the complete relocatable audio install/export package.
    return()
endif()

if(NOT WIN32)
    message(FATAL_ERROR "The GPlatform editor/player application currently requires Windows 10/11 x64. Use -DGPLATFORM_AUDIO_ONLY_BUILD=ON to build the cross-platform audio library independently.")
endif()

# Level 5 publishes a shared backend contract plus API-specific D3D11 and D3D12 implementations.
# Keep every engine, tool, and test target on the same CRT as static vcpkg libraries.
if(MSVC)
    set(GPLATFORM_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    set(CMAKE_MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
endif()

option(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(GPLATFORM_BUILD_STRESS_TESTS "Build opt-in runtime stress and lifecycle tests" OFF)
set(GPLATFORM_SANITIZER "NONE" CACHE STRING "Sanitizer profile: NONE or ADDRESS")
set_property(CACHE GPLATFORM_SANITIZER PROPERTY STRINGS NONE ADDRESS)
string(TOUPPER "${GPLATFORM_SANITIZER}" GPLATFORM_SANITIZER)

if(NOT GPLATFORM_SANITIZER STREQUAL "NONE" AND NOT GPLATFORM_SANITIZER STREQUAL "ADDRESS")
    message(FATAL_ERROR "Unsupported GPLATFORM_SANITIZER='${GPLATFORM_SANITIZER}'. Supported values: NONE, ADDRESS.")
endif()

if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
    if(NOT MSVC)
        message(FATAL_ERROR "The ADDRESS profile currently requires the supported MSVC toolchain.")
    endif()
    # MSVC AddressSanitizer requires the dynamic CRT; the default build remains /MT.
    set(GPLATFORM_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    set(CMAKE_MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
endif()

# Create CommandHistoryStore only after the final CRT policy has been selected.
# Its tests (when enabled) must inherit the same MSVC runtime as every later target.
add_subdirectory(Levels/Level_11_Control_Commands_and_Automation/CommandHistoryStore)

if(GPLATFORM_BUILD_TESTS OR GPLATFORM_AUDIO_BUILD_TESTS)
    enable_testing()
endif()

if(GPLATFORM_BUILD_TESTS)
    add_test(NAME GPlatform.ConfigurationProfileSourceOfTruth
        COMMAND ${CMAKE_COMMAND}
            "-DPROFILE_DIRECTORY=${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/Configuration/Profiles"
            "-DREPOSITORY_ROOT=${PROJECT_SOURCE_DIR}"
            "-DBINARY_ROOT=${PROJECT_BINARY_DIR}"
            -P "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/Configuration/Tests/VerifyProfileSourceOfTruth.cmake")

    add_test(NAME GPlatform.DomainPublicInterfaceOwnership
        COMMAND ${CMAKE_COMMAND}
            "-DREPOSITORY_ROOT=${PROJECT_SOURCE_DIR}"
            -P "${PROJECT_SOURCE_DIR}/cmake/VerifyDomainPublicInterfaceOwnership.cmake")

    add_test(NAME GPlatform.Phase7RegressionGuards
        COMMAND ${CMAKE_COMMAND}
            "-DREPOSITORY_ROOT=${PROJECT_SOURCE_DIR}"
            -P "${PROJECT_SOURCE_DIR}/cmake/VerifyPhase7RegressionGuards.cmake")
endif()

# The audio library is a first-class target, not a private source file of Runtime.
add_subdirectory(Levels/Level_7_Audio_Engine_and_Audio_Workstation)
add_subdirectory(Levels/Level_8_Video_Editing_Studio/AudioVideoSynchronization)
add_subdirectory(Levels/Level_1_Foundation/EventBus)

# Foundation owns the diagnostics target before Runtime consumes it.
add_subdirectory(Levels/Level_1_Foundation/MemoryResources)
add_subdirectory(Levels/Level_1_Foundation)

# Level 6 is the sole owner of EngineRuntime. Build its standalone support package
# before CoreEngineRuntime, then expose the canonical engine lifecycle target.
add_subdirectory(Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/StandaloneEngine)
add_subdirectory(Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/CoreEngineRuntime)
# Standalone Engine tests exercise the canonical CoreEngineRuntime implementation;
# attach the runtime library after both targets have been declared.
foreach(_engine_runtime_test IN ITEMS
    engine_resource_governance_tests
    engine_tests
    engine_production_integration_tests
    engine_concurrency_tests
    engine_recovery_tests
    engine_fault_isolation_tests
    engine_deterministic_runtime_tests
    engine_snapshot_tests
    engine_runtime_observability_tests
    engine_lifecycle_orchestration_tests)
    if(TARGET ${_engine_runtime_test})
        target_link_libraries(${_engine_runtime_test} PRIVATE GPlatformCoreEngineRuntime)
    endif()
endforeach()
if(GPLATFORM_BUILD_TESTS)
    enable_testing()
endif()
add_subdirectory(Levels/Level_11_Control_Commands_and_Automation/CommandDependencyGraph)
add_subdirectory(Levels/Level_11_Control_Commands_and_Automation/TransactionalCommandExecution)
if(GPLATFORM_BUILD_TESTS)
    enable_testing()
endif()
add_subdirectory(Levels/Level_8_Video_Editing_Studio/KeyframesAndTemporalAutomation)
add_subdirectory(Levels/Level_3_3D_World_and_Scenes/TransactionalSceneSave)
add_subdirectory(Levels/Level_4_3D_Content_Creation_and_Editing/MeshEditing)
add_subdirectory(Levels/Level_4_3D_Content_Creation_and_Editing/PrimitiveFactory)
add_subdirectory(Levels/Level_4_3D_Content_Creation_and_Editing/MeshSerialization)
add_subdirectory(Levels/Level_4_3D_Content_Creation_and_Editing/MeshOperations)
add_subdirectory(Levels/Level_4_3D_Content_Creation_and_Editing/GeometryUndoRedo)
add_subdirectory(Levels/Level_8_Video_Editing_Studio/ColorCorrection)
add_subdirectory(Levels/Level_8_Video_Editing_Studio/ColorGrading)
add_subdirectory(Levels/Level_9_Screen_Recording_and_Content_Creation)
# The platform D3D11 device target is independent of GameRuntime and must exist
# before Level 10 WindowsEditorHost creates the editor executable that consumes it.
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/Direct3D11RenderCore)
# The common backend contract and D3D12 implementation consume the established D3D11 adapter.
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/Direct3D12Backend)
add_subdirectory(Levels/Level_6_Game_Runtime_and_Execution/RuntimeBuild)
# Canonical public runtime and world contracts are provided by their owning levels.
add_subdirectory(Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution)
# Runtime audio spatialization consumes the Level 3 world-transform implementation.
target_sources(GPlatformRuntime PRIVATE
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/src/TransformSystem.cpp"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/src/Scene/SceneManager.cpp"
)
target_include_directories(GPlatformRuntime BEFORE PUBLIC
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/TracingProfiling/include>")
target_link_libraries(GPlatformRuntime PUBLIC GPlatformRuntimeExecution GPlatformLevel1EventBus GPlatformMeshSerialization)
# Localization runtime is shared by games, Studio, and engine tools.
add_subdirectory(Levels/Level_6_Game_Runtime_and_Execution/LocalizationRuntime)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformLocalizationRuntime)
# Studio owns authoring and human review for optional machine translations.
add_subdirectory(Levels/Level_10_Studio_Interface_and_User_Experience/LocalizationEditor)
add_subdirectory(Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformLevel1TracingProfiling)
# Level 3 publishes immutable render snapshots before Level 5 consumes them.
add_subdirectory(Levels/Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization)
# Shader reflection contracts and the PBR material runtime are configured before renderer consumers.
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/ShaderPipeline)
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/Materials)
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/Lighting)
# Backend-neutral extraction is configured before any graphics-specific renderer.
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/SceneRendering)
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/LOD)
# Instancing consumes backend-neutral render items and publishes packed instance draw groups.
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/Instancing)
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/Visibility)
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/RenderGraph)
# Backend-neutral GPU residency policy is owned by Level 5 and shared by renderer backends.
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/ResourceStreaming)
# Level 5 runtime rendering consumes the runtime and D3D11 core established above.
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/ModelRendering)
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/Viewport3D)
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/RuntimeRenderer)
add_subdirectory(Levels/Level_5_Rendering_and_3D_Engine/Tests/BackendParity)
# Compile the real domain adapters only after Runtime and PlayerHost targets exist.
add_subdirectory(Levels/Level_1_Foundation/DependencyGraph/Subsystems/integrations)
# Player targets consume the adapters from their Level 1 owner. Linking the adapter
# target propagates the canonical integration include directory and implementation.
if(TARGET GPlatformPlayer)
    target_link_libraries(GPlatformPlayer PRIVATE GPlatformSubsystemAdapters)
endif()
if(TARGET GPlatformPlayerHostLifecycleTests)
    target_link_libraries(GPlatformPlayerHostLifecycleTests PRIVATE GPlatformSubsystemAdapters)
endif()
# Runtime-bound adapters are opt-in: linking them back into Foundation would create a Runtime -> Foundation -> Adapter -> Runtime cycle.
add_library(GPlatformLevel1DependencyGraphAdapters INTERFACE)
add_library(GPlatform::Level1::DependencyGraphAdapters ALIAS GPlatformLevel1DependencyGraphAdapters)
target_link_libraries(GPlatformLevel1DependencyGraphAdapters INTERFACE GPlatformSubsystemAdapters)
add_subdirectory(Levels/Level_11_Control_Commands_and_Automation/CommandPermissionSystem)
target_link_libraries(GPlatformRuntime PUBLIC
    GPlatformCommandPermissionSystem
    GPlatformTransactionalCommandExecution
    GPlatformCommandScheduling
    GPlatformConditionalCommandExecution)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformColorCorrection GPlatformColorGrading GPlatformAudioVideoSynchronization)
add_subdirectory(Levels/Level_3_3D_World_and_Scenes/SystemScheduler)

add_subdirectory(Levels/Level_3_3D_World_and_Scenes/WorldStreaming)
add_subdirectory(Levels/Level_3_3D_World_and_Scenes/WorldStateSynchronization)

# Level 10 owns scene-edit history and viewport authoring tools. These are production modules;
# their test executables remain gated by GPLATFORM_BUILD_TESTS inside each module.
add_subdirectory(Levels/Level_10_Studio_Interface_and_User_Experience/SceneChangeHistory)
add_subdirectory(Levels/Level_10_Studio_Interface_and_User_Experience/ViewportTools)

# Level 10 owns the Windows editor host and its executable composition.
add_subdirectory(Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost)

# The legacy key=value profiles are migration fixtures owned by Level 1.
# They remain in their Level 1 owner directory and are never copied into a
# parallel runtime-profile tree in either the source or binary working directory.

if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
    foreach(target IN ITEMS GPlatformAudio GPlatformJobSystem GPlatformLevel1EventBus GPlatformCoreEngineRuntime GPlatformDiagnostics GPlatformMediaMetadataExtraction GPlatformMediaMetadataExtractionTests GPlatformRuntime GPlatformSceneRendering GPlatformRenderQueueBuilderTests GPlatformInstancing GPlatformInstancedDrawBuilderTests GPlatformD3D11Instancing GPlatformD3D12Instancing GPlatformD3D11RenderCore GPlatformGpuProfiler GPlatformGpuProfilerTests GPlatformResourceStreaming GPlatformResidencyManagerTests GPlatformRenderingBackend GPlatformD3D12BackendTests GPlatformD3D11GpuLifetimeTests GPlatformD3D11SceneRendererAssetLifecycleTests GPlatformMaterialSystemTests GPlatformRenderQuality GPlatformVisualRegressionTests GPlatformModelRendering GPlatformD3D11RuntimeRenderer GPlatformPlayerHost GPlatformSubsystemAdapters GPlatformSubsystemAdaptersTests GPlatformLevel1FoundationComposition GPlatformPlayerHostLifecycleTests GPlatform GPlatformPlayer GPlatformCooker GPlatformLODCookerObjects)
        if(TARGET ${target})
            target_compile_options(${target} PRIVATE /fsanitize=address)
            get_target_property(target_type ${target} TYPE)
            if(target_type STREQUAL "EXECUTABLE")
                target_link_options(${target} PRIVATE /fsanitize=address)
            endif()
        endif()
    endforeach()
endif()

# Test targets are declared by their owning systems. The repository root only
# applies the global opt-in policy and includes each system's test CMake file.
if(GPLATFORM_BUILD_TESTS)
    enable_testing()
    add_test(NAME GPlatform.TestOwnershipContracts
        COMMAND ${CMAKE_COMMAND}
            "-DGPLATFORM_SOURCE_ROOT=${PROJECT_SOURCE_DIR}"
            -P "${PROJECT_SOURCE_DIR}/cmake/VerifyTestOwnership.cmake")

    # Modules whose public targets are consumed by the local test suites.
    add_subdirectory(Levels/Level_3_3D_World_and_Scenes/SceneWorldTransition)

    add_subdirectory("Levels/Level_1_Foundation/DependencyGraph/CMakeTests")
    add_subdirectory("Levels/Level_1_Foundation/JobSystem/CMakeTests")
    add_subdirectory("Levels/Level_3_3D_World_and_Scenes/EntityRelationshipManager/CMakeTests")
    add_subdirectory("Levels/Level_10_Studio_Interface_and_User_Experience/Hierarchy/CMakeTests")
    add_subdirectory("Levels/Level_3_3D_World_and_Scenes/TransformSystem/CMakeTests")
    add_subdirectory("Levels/Level_3_3D_World_and_Scenes/SceneInstancing/CMakeTests")
    add_subdirectory("Levels/Level_1_Foundation/MemoryResources/CMakeTests")
    add_subdirectory("Levels/Level_3_3D_World_and_Scenes/ECSWorld/CMakeTests")
    add_subdirectory("Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/CMakeTests")
    add_subdirectory("Levels/Level_1_Foundation/LoggingDiagnostics/CMakeTests")
    add_subdirectory("Levels/Level_1_Foundation/TracingProfiling/CMakeTests")
    add_subdirectory("Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/CMakeTests")
    add_subdirectory("Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/CMakeTests")
    add_subdirectory("Levels/Level_3_3D_World_and_Scenes/SceneManager/CMakeTests")
    add_subdirectory("Levels/Level_3_3D_World_and_Scenes/WorldPersistence/CMakeTests")
    add_subdirectory("Levels/Level_10_Studio_Interface_and_User_Experience/ContentBrowser/CMakeTests")
    add_subdirectory("Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/CMakeTests")
    add_subdirectory("Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/CMakeTests")
    add_subdirectory("Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/CMakeTests")
    add_subdirectory("Levels/Level_8_Video_Editing_Studio/TimelineClips/CMakeTests")
    add_subdirectory("Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/CMakeTests")
    add_subdirectory("Levels/Level_8_Video_Editing_Studio/MediaFoundationDecoder/CMakeTests")
    add_subdirectory("Levels/Level_8_Video_Editing_Studio/AudioVideoSynchronization/CMakeTests")
    add_subdirectory("Levels/Level_8_Video_Editing_Studio/VideoComposition/CMakeTests")
    add_subdirectory("Levels/Level_8_Video_Editing_Studio/ColorCorrection/CMakeTests")
    add_subdirectory("Levels/Level_8_Video_Editing_Studio/ColorGrading/CMakeTests")
    add_subdirectory("Levels/Level_8_Video_Editing_Studio/TimelineOfflineRenderer/CMakeTests")
    add_subdirectory("Levels/Level_2_Project_Asset_Content_Management/AsyncMediaProcessing/CMakeTests")
    add_subdirectory("Levels/Level_11_Control_Commands_and_Automation/ConditionalCommandExecution/CMakeTests")
    add_subdirectory("Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/CMakeTests")
    add_subdirectory("Levels/Level_3_3D_World_and_Scenes/WorldStreaming/CMakeTests")
    add_subdirectory("Levels/Level_3_3D_World_and_Scenes/DifferentialSceneSnapshots/CMakeTests")
    add_subdirectory("Levels/Level_3_3D_World_and_Scenes/WorldStateSynchronization/CMakeTests")
    add_subdirectory("Levels/Level_3_3D_World_and_Scenes/SceneRecovery/CMakeTests")
    add_subdirectory("Levels/Level_3_3D_World_and_Scenes/SceneReferenceManagement/CMakeTests")
    add_subdirectory("Levels/Level_2_Project_Asset_Content_Management/AssetReferenceResolution/CMakeTests")
    add_subdirectory("Levels/Level_2_Project_Asset_Content_Management/DependencyExtraction/CMakeTests")
    add_subdirectory("Levels/Level_2_Project_Asset_Content_Management/MediaMetadataExtraction/CMakeTests")
    add_subdirectory("Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/CMakeTests")
endif()

if(GPLATFORM_SANITIZER STREQUAL "ADDRESS" AND GPLATFORM_BUILD_TESTS)
    foreach(target IN ITEMS GPlatformCoreTests GPlatformRuntimeSystemsTests GPlatformRuntimePluginTests GPlatformTestRuntimePlugin GPlatformAudioTests GPlatformAudioSceneTests GPlatformRuntimeAudioSourceTests GPlatformScenePickingTests GPlatformEditorEditIsolationTests GPlatformApplicationCompositionRootTests GPlatformEditTransactionTests GPlatformRuntimeApiTests GPlatformContentBrowserTests GPlatformProjectPersistenceTests GPlatformAssetRegistrySecurityTests GPlatformMediaProcessingTests GPlatformTimelineEngineTests GPlatformPlaybackControllerTests GPlatformMediaFoundationDecoderTests GPlatformAudioVideoSynchronizationTests GPlatformTimelinePlaybackIntegrationTests GPlatformFoundationCompositionTests GPlatformTimelineExportIntegrationTests GPlatformTimelineOfflineRendererTests GPlatformTimelineColorCorrectionTests GPlatformTimelineColorGradingTests GPlatformThemeTests GPlatformThemeDesignerTests GPlatformThemePreviewTests GPlatformThemeProfilesRepositoryTests GPlatformThemeLayoutTests GPlatformThemeTokenTests GPlatformWidgetStylingEngineTests GPlatformWin32WidgetStylingAdapterTests GPlatformSceneCommandParserTests GPlatformConditionalCommandExecutionTests GPlatformEntityTargetResolutionTests GPlatformTransactionalCommandExecutionTests GPlatformSceneRenderingTests GPlatformRenderQueueBuilderTests GPlatformVisualRegressionTests GPlatformFrustumCullingTests GPlatformMaterialSystemTests GPlatformRenderGraphTests GPlatformGpuProfilerTests GPlatformLODCookerTests)
        if(TARGET ${target})
            target_compile_options(${target} PRIVATE /fsanitize=address)
            target_link_options(${target} PRIVATE /fsanitize=address)
        endif()
    endforeach()
endif()

# Async scene loading is a production module; its own test targets are gated locally.
add_subdirectory(Levels/Level_3_3D_World_and_Scenes/AsyncSceneLoading)

option(GPLATFORM_BUILD_BENCHMARKS "Build opt-in performance benchmark executables" OFF)
if(GPLATFORM_BUILD_BENCHMARKS)
    add_subdirectory(Levels/Level_3_3D_World_and_Scenes/WorldPersistence/benchmarks)
endif()

# Windows distribution metadata. The package generators are invoked explicitly
# by cmake/PackageWindows.ps1 so EXE, MSI, and portable outputs stay separate.
set(CPACK_PACKAGE_NAME "GPlatform")
set(CPACK_PACKAGE_VENDOR "GPlatform")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "GPlatform-${PROJECT_VERSION}-win64")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "GPlatform")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "GPlatform Windows Game Studio")
set(CPACK_PACKAGE_CONTACT "GPlatform")
set(CPACK_MONOLITHIC_INSTALL ON)
set(CPACK_NSIS_DISPLAY_NAME "GPlatform")
set(CPACK_NSIS_PACKAGE_NAME "GPlatform")
set(CPACK_WIX_PRODUCT_NAME "GPlatform")
set(CPACK_WIX_UPGRADE_GUID "6C66A02E-5B1A-4B4B-8C4D-3F8A6C6A70A1")
include(CPack)
