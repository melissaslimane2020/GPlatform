include(GNUInstallDirs)

add_library(GPlatformCommandScheduling INTERFACE)
target_include_directories(GPlatformCommandScheduling INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandPermissionSystem/include>
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include>
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
set_target_properties(GPlatformCommandScheduling PROPERTIES
    EXPORT_NAME CommandScheduling
)
target_compile_features(GPlatformCommandScheduling INTERFACE cxx_std_20)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformCommandSchedulingTests
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/CommandSchedulingTests.cpp"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/src/Scene/SceneCommandProcessor.cpp"
    )
    target_include_directories(GPlatformCommandSchedulingTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandPermissionSystem/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandHistoryStore/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandDependencyGraph/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/include"
    )
    target_compile_definitions(GPlatformCommandSchedulingTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformCommandSchedulingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformCommandSchedulingTests PRIVATE GPlatformCommandScheduling)
    if(TARGET GPlatformRuntime)
        target_link_libraries(GPlatformCommandSchedulingTests PRIVATE GPlatformRuntime)
    endif()
    add_test(NAME GPlatform.CommandScheduling COMMAND GPlatformCommandSchedulingTests)
endif()

# This header-only contract is part of the installed runtime dependency closure.
install(DIRECTORY include/GPlatform/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/GPlatform
)
