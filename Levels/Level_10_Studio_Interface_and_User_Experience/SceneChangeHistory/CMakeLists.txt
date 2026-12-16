add_library(GPlatformSceneChangeHistory INTERFACE)
add_library(GPlatform::SceneChangeHistory ALIAS GPlatformSceneChangeHistory)

target_include_directories(GPlatformSceneChangeHistory INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformSceneChangeHistoryTests
        tests/SceneChangeHistoryTests.cpp
    )
    target_link_libraries(GPlatformSceneChangeHistoryTests PRIVATE GPlatformSceneChangeHistory)
    target_compile_options(GPlatformSceneChangeHistoryTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.SceneChangeHistory COMMAND GPlatformSceneChangeHistoryTests)
    set_tests_properties(GPlatform.SceneChangeHistory PROPERTIES
        LABELS "scene;history;undo;redo;integration" TIMEOUT 30)
endif()
