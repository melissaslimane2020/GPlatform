include(GNUInstallDirs)
add_library(GPlatformTransactionalCommandExecution INTERFACE)
add_library(GPlatform::TransactionalCommandExecution ALIAS GPlatformTransactionalCommandExecution)
set_target_properties(GPlatformTransactionalCommandExecution PROPERTIES EXPORT_NAME TransactionalCommandExecution)

target_include_directories(GPlatformTransactionalCommandExecution INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include>
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include>
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include>
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include>"
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformTransactionalCommandExecutionTests
        tests/TransactionalCommandExecutionTests.cpp
    )
    target_link_libraries(GPlatformTransactionalCommandExecutionTests PRIVATE GPlatformTransactionalCommandExecution GPlatformRuntime GPlatformLevel1EventBus)
    target_compile_definitions(GPlatformTransactionalCommandExecutionTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    if(MSVC)
        target_compile_options(GPlatformTransactionalCommandExecutionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    endif()
    add_test(NAME GPlatform.TransactionalCommandExecution COMMAND GPlatformTransactionalCommandExecutionTests)
    set_tests_properties(GPlatform.TransactionalCommandExecution PROPERTIES
        LABELS "commands;transactions;rollback;integration" TIMEOUT 60)
endif()

install(TARGETS GPlatformTransactionalCommandExecution EXPORT GPlatformRuntimeTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
