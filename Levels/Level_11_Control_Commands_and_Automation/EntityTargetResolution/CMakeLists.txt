# System 100 — Entity Target Resolution
# The resolver is a header-only contract over the canonical ECS World identity
# and handle implementation. Consumers link this target rather than copying
# name/ID matching rules into their own command paths.
add_library(GPlatformEntityTargetResolution INTERFACE)
add_library(GPlatform::EntityTargetResolution ALIAS GPlatformEntityTargetResolution)
set_target_properties(GPlatformEntityTargetResolution PROPERTIES EXPORT_NAME EntityTargetResolution)
target_include_directories(GPlatformEntityTargetResolution INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)

# Export the public resolver contract with Runtime so installed consumers do not
# accidentally fall back to a private copy of target matching logic.
install(TARGETS GPlatformEntityTargetResolution EXPORT GPlatformRuntimeTargets)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformEntityTargetResolutionTests
        tests/EntityTargetResolutionTests.cpp
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/src/Scene/SceneCommandProcessor.cpp"
    )
    target_include_directories(GPlatformEntityTargetResolutionTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandHistoryStore/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandDependencyGraph/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/CommandPermissionSystem/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/ConditionalCommandExecution/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_11_Control_Commands_and_Automation/TransactionalCommandExecution/include"
    )
    target_compile_definitions(GPlatformEntityTargetResolutionTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformEntityTargetResolutionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformEntityTargetResolutionTests PRIVATE
        GPlatformRuntime
        GPlatformEntityTargetResolution
    )
    add_test(NAME GPlatform.EntityTargetResolution COMMAND GPlatformEntityTargetResolutionTests)
endif()
