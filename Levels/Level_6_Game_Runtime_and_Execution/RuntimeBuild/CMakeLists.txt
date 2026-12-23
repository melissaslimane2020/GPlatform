# Add the editor-independent runtime as a separately buildable and installable library.
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
# Product archive: system owners compile their implementation objects.
add_library(GPlatformRuntime STATIC)
add_library(GPlatform::Runtime ALIAS GPlatformRuntime)

# System 100 owns the single scoped entity-target resolver contract. Configure it
# only after Runtime exists so its public target and tests can link the real product.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/EntityTargetResolution
    ${CMAKE_CURRENT_BINARY_DIR}/EntityTargetResolution)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformEntityTargetResolution)

# Shared compile contract for owner-local runtime implementation targets.
function(gplatform_configure_runtime_object target)
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_include_directories(${target} PRIVATE
        "$<TARGET_PROPERTY:GPlatformRuntime,INTERFACE_INCLUDE_DIRECTORIES>")
    target_compile_definitions(${target} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
        if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    endif()
endfunction()

# System 105 owns the sole Command Scheduling implementation and test target.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandScheduling
    ${CMAKE_CURRENT_BINARY_DIR}/CommandScheduling)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformCommandScheduling)

# System 77 owns the Media Foundation decoding API; configure it before the
# timeline and composition consumers that publish its public target dependency.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/MediaFoundationDecoder
    ${CMAKE_CURRENT_BINARY_DIR}/MediaFoundationDecoder)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformMediaFoundationDecoder)

# System 76 owns final-frame layer composition and transition rasterization.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/VideoComposition
    ${CMAKE_CURRENT_BINARY_DIR}/VideoComposition)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformVideoComposition)

# System 78 owns interactive timeline transport, decoder scheduling and A/V playback orchestration.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime
    ${CMAKE_CURRENT_BINARY_DIR}/TimelinePlaybackRuntime)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformTimelinePlaybackRuntime)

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

target_link_libraries(GPlatformRuntime PUBLIC GPlatform::PrimitiveFactory GPlatform::TransactionalSceneSave GPlatformJobSystem $<BUILD_INTERFACE:GPlatformAudio> $<INSTALL_INTERFACE:GPlatform::Audio> $<BUILD_INTERFACE:GPlatformLevel1EventBus> $<INSTALL_INTERFACE:GPlatform::Events> $<BUILD_INTERFACE:GPlatformDiagnostics> $<INSTALL_INTERFACE:GPlatform::Diagnostics> GPlatformDependencyExtraction ole32 windowscodecs mfplat mfreadwrite mfuuid propsys bcrypt Crypt32 Advapi32)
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


# Each implementation target is declared by its domain owner. RuntimeBuild only
# schedules those owner directories and collects their object outputs.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement ${CMAKE_CURRENT_BINARY_DIR}/ProjectManagement)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry ${CMAKE_CURRENT_BINARY_DIR}/AssetRegistry)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetReferenceResolution ${CMAKE_CURRENT_BINARY_DIR}/AssetReferenceResolution)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline ${CMAKE_CURRENT_BINARY_DIR}/ResourceManagementPipeline)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline ${CMAKE_CURRENT_BINARY_DIR}/AssetImportPipeline)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld ${CMAKE_CURRENT_BINARY_DIR}/ECSWorld)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence ${CMAKE_CURRENT_BINARY_DIR}/WorldPersistence)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform ${CMAKE_CURRENT_BINARY_DIR}/RuntimePluginArchitecture)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips ${CMAKE_CURRENT_BINARY_DIR}/TimelineClips)
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineOfflineRenderer ${CMAKE_CURRENT_BINARY_DIR}/TimelineOfflineRenderer)

# System 104 owns conditional directive parsing and scene-state evaluation.
add_subdirectory(${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/ConditionalCommandExecution
    ${CMAKE_CURRENT_BINARY_DIR}/ConditionalCommandExecution)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformConditionalCommandExecution)

if(NOT EXISTS "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include/GPlatform/Project/AssetReference.hpp")
    message(FATAL_ERROR "Level 2 AssetRegistry must own the canonical AssetReference contract.")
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
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Direct3D11RenderCore/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Direct3D12Backend/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Viewport3D/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/KeyframesAndTemporalAutomation/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorCorrection/include>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorGrading/include>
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
install(TARGETS
    GPlatformRuntime
    GPlatformMediaMetadataExtraction
    GPlatformTransactionalSceneSave
    GPlatformDependencyExtraction
    GPlatformCommandScheduling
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
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/MediaFoundationDecoder/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/VideoComposition/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")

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
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneReferenceManagement/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneInstancing/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineOfflineRenderer/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetReferenceResolution/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Direct3D11RenderCore/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Direct3D12Backend/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Viewport3D/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/KeyframesAndTemporalAutomation/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorCorrection/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorGrading/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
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



# Executable composition is owned by Level 10 WindowsEditorHost.


# Installed-package consumer smoke test: exercises the real Runtime export set,
# package dependencies, and public header closure from an external CMake project.
if(GPLATFORM_BUILD_TESTS AND WIN32)
    string(REPLACE ";" "\\;" _gplatform_runtime_consumer_prefix_path "${CMAKE_PREFIX_PATH}")
    add_test(NAME GPlatform.RuntimePackageConsumer
        COMMAND "${CMAKE_COMMAND}"
            "-DGP_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DGP_BINARY_DIR=${PROJECT_BINARY_DIR}"
            "-DGP_TEST_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/tests/Packaging/ConsumerSmoke"
            "-DGP_GENERATOR=${CMAKE_GENERATOR}"
            "-DGP_GENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
            "-DGP_GENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
            "-DGP_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
            "-DGP_PREFIX_PATH=${_gplatform_runtime_consumer_prefix_path}"
            "-DGP_BUILD_TYPE=${CMAKE_BUILD_TYPE}"
            "-DGP_CONFIG=$<CONFIG>"
            "-DGP_VCPKG_TARGET_TRIPLET=${VCPKG_TARGET_TRIPLET}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/Packaging/RunRuntimePackageConsumer.cmake"
    )
    set_tests_properties(GPlatform.RuntimePackageConsumer PROPERTIES
        LABELS "Integration;Packaging"
        RUN_SERIAL TRUE
        TIMEOUT 300
    )
endif()
