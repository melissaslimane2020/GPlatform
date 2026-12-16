# Scene Runtime Synchronization module.
# GPlatformRuntime is created by src/ before this module is added.
if(NOT TARGET GPlatformRuntime)
    message(FATAL_ERROR "SceneRuntimeSynchronization requires the GPlatformRuntime target.")
endif()

target_include_directories(GPlatformRuntime
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization/include>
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
endif()
