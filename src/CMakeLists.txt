# Add the editor-independent runtime as a separately buildable and installable library.
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
add_library(GPlatformRuntime STATIC
    Core/AtomicConfigurationStore.cpp
    Core/Configuration.cpp
    Core/ConfigurationSecurity.cpp
    Core/ConfigurationProfiles.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/src/Scene/World.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_3D_World_and_Scenes/WorldPersistence/src/Scene/SceneSerializer.cpp
    Scene/SceneManager.cpp
    Modeling/Geometry/Mesh.cpp
    Modeling/Geometry/MeshSerializer.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Project/ProjectManifest.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Project/ProjectManager.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Project/ProjectDocument.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Project/ProjectRecoveryService.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/src/AssetRegistry.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetReferenceResolution/src/AssetReferenceResolver.cpp
    Media/MediaFoundationDecoder.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Timeline/TimelinePlaybackScheduler.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Timeline/TimelineVideoCompositionRuntime.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Timeline/TimelineVisualEffectsEngine.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Timeline/TimelineOfflineRenderer.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Timeline/TimelineSerializer.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/src/AssetPipeline.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/src/AssetCooker.cpp
    Runtime/RuntimePluginManager.cpp
)
add_library(GPlatform::Runtime ALIAS GPlatformRuntime)

# Dependency Extraction owns format-specific dependency discovery used by project packaging.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/DependencyExtraction
    ${CMAKE_CURRENT_BINARY_DIR}/DependencyExtraction)

# Media metadata extraction owns its metadata contract and decoder-backed implementation.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/MediaMetadataExtraction
    ${CMAKE_CURRENT_BINARY_DIR}/MediaMetadataExtraction)

# Media Library owns its complete implementation and public API in one Level 2 module.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/MediaLibrary
    ${CMAKE_CURRENT_BINARY_DIR}/MediaLibrary)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AsyncMediaProcessing
    ${CMAKE_CURRENT_BINARY_DIR}/AsyncMediaProcessing)

# Project Export owns package creation, dependency validation, SHA-256 integrity,
# cancellation, and the embedded distribution manifest.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectExport
    ${CMAKE_CURRENT_BINARY_DIR}/ProjectExport)
set_target_properties(GPlatformRuntime PROPERTIES EXPORT_NAME Runtime)

target_link_libraries(GPlatformRuntime PUBLIC GPlatform::TransactionalSceneSave GPlatformJobSystem GPlatformAudio GPlatformLevel1EventBus GPlatformDiagnostics GPlatformDependencyExtraction ole32 windowscodecs mfplat mfreadwrite mfuuid propsys bcrypt Crypt32 Advapi32)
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

target_include_directories(GPlatformRuntime
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneReferenceManagement/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneInstancing/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldHierarchy/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/DependencyExtraction/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetReferenceResolution/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/include>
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

# Export both independent audio and runtime targets as one relocatable package.
install(TARGETS GPlatformAudio GPlatformRuntime GPlatformLevel1EventBus GPlatformDiagnostics GPlatformTransactionalSceneSave
    EXPORT GPlatformRuntimeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform"

)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransactionalSceneSave/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform"
)

install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/DependencyExtraction/include/GPlatform/"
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

# D3D11 runtime rendering is hosted independently of EditorPanels and the editor viewport.
add_library(GPlatformD3D11RenderCore STATIC
    Renderer/D3D11RenderCore.cpp
    Renderer/D3D11VideoFramePresenter.cpp
)
target_include_directories(GPlatformD3D11RenderCore PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_compile_definitions(GPlatformD3D11RenderCore PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformD3D11RenderCore PUBLIC d3d11 dxgi d3dcompiler)
if(MSVC)
    target_compile_options(GPlatformD3D11RenderCore PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformD3D11RenderCore PRIVATE /WX)
    endif()
endif()

add_library(GPlatformD3D11SceneRenderer STATIC Renderer/D3D11SceneRenderer.cpp)
target_include_directories(GPlatformD3D11SceneRenderer PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_compile_definitions(GPlatformD3D11SceneRenderer PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformD3D11SceneRenderer PUBLIC GPlatformRuntime GPlatformD3D11RenderCore d3dcompiler windowscodecs)
if(MSVC)
 target_compile_options(GPlatformD3D11SceneRenderer PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
 if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
  target_compile_options(GPlatformD3D11SceneRenderer PRIVATE /WX)
 endif()
endif()

add_library(GPlatformD3D11RuntimeRenderer STATIC
    Renderer/D3D11RuntimeRenderer.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/src/RuntimeAssetResolver.cpp
)
target_include_directories(GPlatformD3D11RuntimeRenderer PUBLIC
    "${PROJECT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/include"
)
target_compile_definitions(GPlatformD3D11RuntimeRenderer PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformD3D11RuntimeRenderer PUBLIC GPlatformRuntime GPlatformD3D11RenderCore GPlatformD3D11SceneRenderer d3dcompiler)
if(MSVC)
    target_compile_options(GPlatformD3D11RuntimeRenderer PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformD3D11RuntimeRenderer PRIVATE /WX)
    endif()
endif()

# Project package tool. Cooked packages can be extracted into a portable Player project folder.
add_executable(GPlatformCooker ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/tools/CookerMain.cpp)
target_include_directories(GPlatformCooker PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_definitions(GPlatformCooker PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformCooker PRIVATE GPlatformRuntime ole32 windowscodecs)
if(MSVC)
    set_property(TARGET GPlatformCooker PROPERTY MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
    target_compile_options(GPlatformCooker PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformCooker PRIVATE /WX)
    endif()
endif()

# Standalone game host. It has no Editor or EditorPanels dependency.
add_executable(GPlatformPlayer WIN32 Platform/Windows/PlayerMain.cpp)
target_include_directories(GPlatformPlayer PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_definitions(GPlatformPlayer PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformPlayer PRIVATE GPlatformD3D11RuntimeRenderer shell32 user32 ole32)
if(MSVC)
    set_property(TARGET GPlatformPlayer PROPERTY MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
    target_compile_options(GPlatformPlayer PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformPlayer PRIVATE /WX)
    endif()
endif()

# The editor consumes the runtime library; runtime implementation sources are
# intentionally not compiled a second time into the editor executable.
add_executable(GPlatform WIN32
    Modeling/Geometry/MeshOperations.cpp
    Scene/SceneCommandProcessor.cpp
    Editor/EditorPanels.cpp
    ../Levels/Level_1_Foundation/LoggingDiagnostics/integrations/editor/LogViewerWindow.cpp
    Editor/Theme.cpp
    Editor/ThemeTokens.cpp
    Editor/ThemeProfile.cpp
    Editor/ThemeRepository.cpp
    Editor/ThemeProfilesDialog.cpp
    Editor/ThemeDesignerModel.cpp
    Editor/ThemeChangeDispatcher.cpp
    Editor/ThemePreviewSession.cpp
    Editor/ThemeDesigner.cpp
    Editor/WidgetStylingEngine.cpp
    Editor/Win32WidgetStylingAdapter.cpp
    Editor/AudioEditorWindow.cpp
    Creator/ScreenRecorder.cpp
    Creator/Mp4Validator.cpp
    Editor/CreatorStudioWindow.cpp
    Editor/WorldEditorWindow.cpp
    Renderer/D3D11Viewport.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/src/Timeline/TimelinePlaybackRuntime.cpp
    Platform/Windows/WinMain.cpp
)

target_include_directories(GPlatform PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_definitions(GPlatform PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    GPLATFORM_VERSION=L"${PROJECT_VERSION}"
)

if(MSVC)
    set_property(TARGET GPlatform PROPERTY MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
endif()

target_link_libraries(GPlatform PRIVATE
    GPlatformRuntime GPlatformD3D11RenderCore GPlatformD3D11SceneRenderer shell32 user32 gdi32 comctl32 comdlg32 ole32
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

