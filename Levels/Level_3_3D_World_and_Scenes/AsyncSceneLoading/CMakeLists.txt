add_library(GPlatformAsyncSceneLoading INTERFACE)
target_include_directories(GPlatformAsyncSceneLoading INTERFACE
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/AsyncSceneLoading/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/JobSystem/include"
)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformAsyncSceneLoadingTests tests/AsyncSceneLoadingTests.cpp)
    target_link_libraries(GPlatformAsyncSceneLoadingTests PRIVATE GPlatformRuntime GPlatformAsyncSceneLoading)
    target_compile_definitions(GPlatformAsyncSceneLoadingTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    if(MSVC)
        target_compile_options(GPlatformAsyncSceneLoadingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
        if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
            target_compile_options(GPlatformAsyncSceneLoadingTests PRIVATE /fsanitize=address)
            target_link_options(GPlatformAsyncSceneLoadingTests PRIVATE /fsanitize=address)
        endif()
    endif()
    add_test(NAME GPlatform.AsyncSceneLoading COMMAND GPlatformAsyncSceneLoadingTests)
    set_tests_properties(GPlatform.AsyncSceneLoading PROPERTIES LABELS "scene;async;loading;integration" TIMEOUT 90)
endif()