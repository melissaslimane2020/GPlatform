# Add the editor-independent runtime as a separately buildable and installable library.
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
add_library(GPlatformRuntime STATIC
    Core/AtomicConfigurationStore.cpp
    Core/Configuration.cpp
    Core/ConfigurationSecurity.cpp
    Core/ConfigurationProfiles.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/src/Scene/World.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/src/Scene/SceneSerializer.cpp
    Scene/SceneManager.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Project/ProjectManifest.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Project/ProjectManager.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Project/ProjectDocument.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Project/ProjectFileTransactionStore.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Project/ProjectRecoveryService.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/src/AssetRegistry.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetReferenceResolution/src/AssetReferenceResolver.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/src/ResourceRuntimeCache.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/src/SnapshotAssetLoader.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/src/SnapshotAssetDependencyGraph.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/MediaFoundationDecoder/src/MediaFoundationDecoder.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/src/TimelinePlaybackScheduler.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/src/Timeline/TimelineVisualEffectsEngine.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineOfflineRenderer/src/Timeline/TimelineOfflineRenderer.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/src/Timeline/TimelineSerializer.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/src/AssetPipeline.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/src/CIR.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/src/CIRBinarySerializer.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/src/CIRImportService.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/src/AssetImportFileWatcher.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/src/ImporterRegistry.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/src/ContentAddressedStore.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/src/DependencyAwareArtifactStore.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/src/ImageDecoder.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/src/ImportSession.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/src/SecureAssetPathResolver.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/src/RuntimePluginManager.cpp
)
add_library(GPlatform::Runtime ALIAS GPlatformRuntime)

# System 105 owns the sole Command Scheduling implementation and test target.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandScheduling
    ${CMAKE_CURRENT_BINARY_DIR}/CommandScheduling)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformCommandScheduling)

# System 78 owns interactive timeline transport, decoder scheduling and A/V playback orchestration.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime
    ${CMAKE_CURRENT_BINARY_DIR}/TimelinePlaybackRuntime)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformTimelinePlaybackRuntime)

# Media Foundation Decoder is the sole owner of the Media Foundation decoding API.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/MediaFoundationDecoder
    ${CMAKE_CURRENT_BINARY_DIR}/MediaFoundationDecoder)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformMediaFoundationDecoder)

# System 76 owns final-frame layer composition and transition rasterization.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/VideoComposition
    ${CMAKE_CURRENT_BINARY_DIR}/VideoComposition)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformVideoComposition)

# Dependency Extraction owns format-specific dependency discovery used by project packaging.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/DependencyExtraction
    ${CMAKE_CURRENT_BINARY_DIR}/DependencyExtraction)

# Media metadata extraction owns its metadata contract and decoder-backed implementation.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/MediaMetadataExtraction
    ${CMAKE_CURRENT_BINARY_DIR}/MediaMetadataExtraction)
target_link_libraries(GPlatformRuntime PUBLIC GPlatform::MediaMetadataExtraction)

# System 89 Content Browser owns its project asset browsing and file-operation service in Level 10.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/ContentBrowser
    ${CMAKE_CURRENT_BINARY_DIR}/ContentBrowser)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AsyncMediaProcessing
    ${CMAKE_CURRENT_BINARY_DIR}/AsyncMediaProcessing)

# Level 2 AssetCooking is the sole owner of project cooking and packaging.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetCooking
    ${CMAKE_CURRENT_BINARY_DIR}/AssetCooking)

set_target_properties(GPlatformRuntime PROPERTIES EXPORT_NAME Runtime)

target_link_libraries(GPlatformRuntime PUBLIC GPlatform::PrimitiveFactory GPlatform::TransactionalSceneSave GPlatformJobSystem GPlatformAudio GPlatformLevel1EventBus GPlatformDiagnostics GPlatformDependencyExtraction ole32 windowscodecs mfplat mfreadwrite mfuuid propsys bcrypt Crypt32 Advapi32)
# Interchange import is a required engine capability. Fail configuration rather
# than silently producing a build that cannot load FBX, glTF or GLB assets.
find_package(assimp CONFIG REQUIRED)
if(TARGET assimp::assimp)
    target_link_libraries(GPlatformRuntime PUBLIC assimp::assimp)
elseif(TARGET assimp)
    target_link_libraries(GPlatformRuntime PUBLIC assimp)
else()
    message(FATAL_ERROR "Assimp was found but exported neither assimp::assimp nor assimp target.")
endif()
target_compile_definitions(GPlatformRuntime PRIVATE GPLATFORM_HAS_ASSIMP=1)

# stb_image is the portable image-decoding backend used by AssetImportPipeline.
find_path(GPLATFORM_STB_IMAGE_INCLUDE_DIR NAMES stb_image.h REQUIRED)
target_include_directories(GPlatformRuntime PRIVATE ${GPLATFORM_STB_IMAGE_INCLUDE_DIR})

# System 104 owns conditional directive parsing and scene-state evaluation.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/ConditionalCommandExecution
    ${CMAKE_CURRENT_BINARY_DIR}/ConditionalCommandExecution)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformConditionalCommandExecution)

if(NOT EXISTS "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include/GPlatform/Project/AssetReference.hpp")
    message(FATAL_ERROR "Level 2 AssetRegistry must own the canonical AssetReference contract.")
endif()
if(EXISTS "${PROJECT_SOURCE_DIR}/include/GPlatform/Project/AssetReference.hpp")
    message(FATAL_ERROR "Duplicate AssetReference contract exists outside Levels.")
endif()

target_include_directories(GPlatformRuntime
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimeSystemScheduler/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/GameSessionController/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneReferenceManagement/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneInstancing/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldHierarchy/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineOfflineRenderer/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/DependencyExtraction/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetReferenceResolution/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/ContentBrowser/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_definitions(GPlatformRuntime PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)

target_compile_features(GPlatformRuntime PUBLIC cxx_std_20)

if(MSVC)
    set_property(TARGET GPlatformRuntime PROPERTY MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
    target_compile_options(GPlatformRuntime PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformRuntime PRIVATE /WX)
    endif()
else()
    message(FATAL_ERROR "The current Windows toolchain is unsupported. Use MSVC from Visual Studio 2022.")
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformResourceRuntimeCacheTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/tests/ResourceRuntimeCacheTests.cpp
        ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/src/ResourceRuntimeCache.cpp
    )
    target_include_directories(GPlatformResourceRuntimeCacheTests PRIVATE
        ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/include
    )
    target_compile_features(GPlatformResourceRuntimeCacheTests PRIVATE cxx_std_20)
    target_compile_options(GPlatformResourceRuntimeCacheTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ResourceRuntimeCache COMMAND GPlatformResourceRuntimeCacheTests)
    set_tests_properties(GPlatform.ResourceRuntimeCache PROPERTIES LABELS "resources;runtime;cache;concurrency;lifecycle")

    add_executable(GPlatformSnapshotDependencyGraphTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/tests/SnapshotAssetDependencyGraphTests.cpp
    )
    target_link_libraries(GPlatformSnapshotDependencyGraphTests PRIVATE GPlatformRuntime)
    target_compile_features(GPlatformSnapshotDependencyGraphTests PRIVATE cxx_std_20)
    target_compile_options(GPlatformSnapshotDependencyGraphTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.SnapshotAssetDependencyGraph COMMAND GPlatformSnapshotDependencyGraphTests)
    set_tests_properties(GPlatform.SnapshotAssetDependencyGraph PROPERTIES LABELS "resources;runtime;dependencies;leases")

    add_executable(GPlatformSnapshotAssetDependencyLifecycleTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/tests/SnapshotAssetDependencyLifecycleTests.cpp
    )
    target_link_libraries(GPlatformSnapshotAssetDependencyLifecycleTests PRIVATE GPlatformRuntime)
    target_compile_features(GPlatformSnapshotAssetDependencyLifecycleTests PRIVATE cxx_std_20)
    target_compile_options(GPlatformSnapshotAssetDependencyLifecycleTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.SnapshotAssetDependencyLifecycle COMMAND GPlatformSnapshotAssetDependencyLifecycleTests)
    set_tests_properties(GPlatform.SnapshotAssetDependencyLifecycle PROPERTIES LABELS "resources;runtime;dependencies;leases;project-epoch")
endif()

# Export both independent audio and runtime targets as one relocatable package.
install(TARGETS GPlatformAudio GPlatformRuntime GPlatformMediaMetadataExtraction GPlatformLevel1EventBus GPlatformDiagnostics GPlatformTransactionalSceneSave
    EXPORT GPlatformRuntimeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
# Public API headers are installed from their canonical level owners.
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform"
    PATTERN "Internal" EXCLUDE)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
# Install the public dependencies required by the moved runtime/world contracts.
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(FILES "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/include/GPlatform/Scene/WorldResourceOwnership.hpp"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Scene")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SystemScheduler/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldStreaming/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimeDiagnostics/integrations/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform"
)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/GameSessionController/include/GPlatform/Runtime/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Runtime"
)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransactionalSceneSave/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform"
)

install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/DependencyExtraction/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/ContentBrowser/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/MediaMetadataExtraction/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform"
)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform"
)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/LoggingDiagnostics/include/GPlatform/Diagnostics"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform"
)
install(EXPORT GPlatformRuntimeTargets
    FILE GPlatformRuntimeTargets.cmake
    NAMESPACE GPlatform::
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformRuntime"
)
configure_package_config_file(
    "${PROJECT_SOURCE_DIR}/cmake/GPlatformRuntimeConfig.cmake.in"
    "${PROJECT_BINARY_DIR}/GPlatformRuntimeConfig.cmake"
    INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformRuntime"
)
write_basic_package_version_file(
    "${PROJECT_BINARY_DIR}/GPlatformRuntimeConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}"
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${PROJECT_BINARY_DIR}/GPlatformRuntimeConfig.cmake"
    "${PROJECT_BINARY_DIR}/GPlatformRuntimeConfigVersion.cmake"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformRuntime"
)


# System 92 owns the independent World Editor Window implementation.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/WorldEditorWindow
    ${CMAKE_CURRENT_BINARY_DIR}/WorldEditorWindow)

# System 93 owns the shared theme foundation; System 94 owns the designer and preview workflow; System 95 owns profile persistence and repository management.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/ThemeSystem
    ${CMAKE_CURRENT_BINARY_DIR}/ThemeSystem)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/ThemeDesigner
    ${CMAKE_CURRENT_BINARY_DIR}/ThemeDesigner)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/ThemeProfilesRepository
    ${CMAKE_CURRENT_BINARY_DIR}/ThemeProfilesRepository)

# Level 5's renderer and player targets are defined only after Runtime exists.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/ModelRendering
    ${CMAKE_CURRENT_BINARY_DIR}/ModelRendering)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Viewport3D
    ${CMAKE_CURRENT_BINARY_DIR}/Viewport3D)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/RuntimeRenderer
    ${CMAKE_CURRENT_BINARY_DIR}/RuntimeRenderer)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/DependencyGraph/Subsystems/integrations
    ${CMAKE_CURRENT_BINARY_DIR}/SubsystemAdapters)
target_link_libraries(GPlatformPlayer PRIVATE GPlatformLevel1Foundation GPlatformSubsystemAdapters)
if(TARGET GPlatformPlayerHostLifecycleTests)
    target_link_libraries(GPlatformPlayerHostLifecycleTests PRIVATE GPlatformSubsystemAdapters)
endif()

# System 86 owns the complete Editor UI implementation in one Level 10 module.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI
    ${CMAKE_CURRENT_BINARY_DIR}/EditorUI)

# Level 10 owns application composition and coordinates lifecycle across domain owners.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/ApplicationComposition
    ${CMAKE_CURRENT_BINARY_DIR}/ApplicationComposition)

# System 90 splits ownership: Level 7 owns preview controls; Level 10 owns the editor window presentation.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/AudioEditorWindow
    ${CMAKE_CURRENT_BINARY_DIR}/AudioEditorWindow)

# The editor consumes the runtime library; runtime implementation sources are
# intentionally not compiled a second time into the editor executable.
add_executable(GPlatform WIN32
    Scene/SceneCommandProcessor.cpp
    ../Levels/Level_1_Foundation/LoggingDiagnostics/integrations/editor/LogViewerWindow.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/src/TimelinePlaybackRuntime.cpp
    Platform/Windows/WinMain.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/src/WindowsEditorHost.cpp
)

target_include_directories(GPlatform PRIVATE
    "${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/include"
)

target_compile_definitions(GPlatform PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    GPLATFORM_VERSION=L"${PROJECT_VERSION}"
)

if(MSVC)
    set_property(TARGET GPlatform PROPERTY MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
endif()

target_link_libraries(GPlatform PRIVATE
    GPlatformRuntime GPlatformEditorApplicationComposition GPlatformEditorUI GPlatformWorldEditorWindow GPlatformAudioEditorWindow GPlatformScreenRecorder GPlatformViewport3D GPlatformD3D11RenderCore GPlatformModelRendering shell32 user32 gdi32 comctl32 comdlg32 ole32
    d3d11 dxgi d3dcompiler windowscodecs mfplat mfreadwrite mfuuid ole32 uuid propsys
)

if(MSVC)
    target_compile_options(GPlatform PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatform PRIVATE /WX)
    endif()
else()
    message(FATAL_ERROR "The current Windows toolchain is unsupported. Use MSVC from Visual Studio 2022.")
endif()

