add_library(GPlatformCommandPermissionSystem INTERFACE)
add_library(GPlatform::CommandPermissionSystem ALIAS GPlatformCommandPermissionSystem)
target_link_libraries(GPlatformCommandPermissionSystem INTERFACE GPlatform::Subsystems)
target_include_directories(GPlatformCommandPermissionSystem INTERFACE
    "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandPermissionSystem/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformCommandPermissionSystemTests
        tests/CommandPermissionSystemTests.cpp
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/src/Scene/SceneCommandProcessor.cpp"
    )
    target_compile_definitions(GPlatformCommandPermissionSystemTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformCommandPermissionSystemTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformCommandPermissionSystemTests PRIVATE GPlatformRuntime GPlatformCommandPermissionSystem)
    add_test(NAME GPlatform.CommandPermissionSystem COMMAND GPlatformCommandPermissionSystemTests)
    set_tests_properties(GPlatform.CommandPermissionSystem PROPERTIES
        LABELS "scene;commands;security;authorization" TIMEOUT 60)
endif()
