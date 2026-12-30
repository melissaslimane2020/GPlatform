# Scene Runtime Synchronization module.
# GPlatformRuntime is created by src/ before this module is added.
if(NOT TARGET GPlatformRuntime)
    message(FATAL_ERROR "SceneRuntimeSynchronization requires the GPlatformRuntime target.")
endif()

target_include_directories(GPlatformRuntime
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization/include>
    PRIVATE
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include
)

target_sources(GPlatformRuntime PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/RenderSnapshotBuilder.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/src/TransformSystem.cpp
)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformSceneRuntimeSynchronizationTests
        tests/SceneRuntimeSynchronizationTests.cpp
    )
    target_compile_definitions(GPlatformSceneRuntimeSynchronizationTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformSceneRuntimeSynchronizationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformSceneRuntimeSynchronizationTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.SceneRuntimeSynchronization COMMAND GPlatformSceneRuntimeSynchronizationTests)
    set_tests_properties(GPlatform.SceneRuntimeSynchronization PROPERTIES
        LABELS "scene;runtime;synchronization;integration" TIMEOUT 60)

    add_executable(GPlatformRenderSnapshotTests
        tests/RenderSnapshotTests.cpp
    )
    target_include_directories(GPlatformRenderSnapshotTests PRIVATE
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include
    )
    target_compile_definitions(GPlatformRenderSnapshotTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformRenderSnapshotTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformRenderSnapshotTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.RenderSnapshot COMMAND GPlatformRenderSnapshotTests)
    set_tests_properties(GPlatform.RenderSnapshot PROPERTIES
        LABELS "scene;runtime;render;snapshot" TIMEOUT 60)

    add_executable(GPlatformRenderSnapshotIntegrationTests
        tests/RenderSnapshotIntegrationTests.cpp
    )
    target_include_directories(GPlatformRenderSnapshotIntegrationTests PRIVATE
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include
    )
    target_compile_definitions(GPlatformRenderSnapshotIntegrationTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformRenderSnapshotIntegrationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformRenderSnapshotIntegrationTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.RenderSnapshotIntegration
        COMMAND GPlatformRenderSnapshotIntegrationTests)
    set_tests_properties(GPlatform.RenderSnapshotIntegration PROPERTIES
        LABELS "scene;runtime;render;snapshot;integration" TIMEOUT 60)
endif()
