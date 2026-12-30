# World System Scheduler (System 53) is a header-only Level 3 owner contract.
include(GNUInstallDirs)

add_library(GPlatformWorldSystemScheduler INTERFACE)
add_library(GPlatform::WorldSystemScheduler ALIAS GPlatformWorldSystemScheduler)
set_target_properties(GPlatformWorldSystemScheduler PROPERTIES EXPORT_NAME WorldSystemScheduler)
target_include_directories(GPlatformWorldSystemScheduler INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)
target_compile_features(GPlatformWorldSystemScheduler INTERFACE cxx_std_20)
install(TARGETS GPlatformWorldSystemScheduler EXPORT GPlatformRuntimeTargets)

if(NOT TARGET GPlatformRuntime)
    message(FATAL_ERROR "SystemScheduler requires the GPlatformRuntime consumer target.")
endif()
target_link_libraries(GPlatformRuntime PUBLIC GPlatformWorldSystemScheduler)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformSystemSchedulerTests
        tests/SystemSchedulerTests.cpp
    )
    target_link_libraries(GPlatformSystemSchedulerTests PRIVATE GPlatformWorldSystemScheduler GPlatformRuntime)
    target_compile_options(GPlatformSystemSchedulerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.SystemScheduler COMMAND GPlatformSystemSchedulerTests)
endif()
