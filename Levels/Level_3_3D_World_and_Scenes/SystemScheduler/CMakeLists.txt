cmake_minimum_required(VERSION 3.20)

project(GPlatformSystemScheduler LANGUAGES CXX)

add_library(GPlatformSystemScheduler INTERFACE)
target_compile_features(GPlatformSystemScheduler INTERFACE cxx_std_20)
target_include_directories(GPlatformSystemScheduler INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include"
)

include(CTest)
if(BUILD_TESTING)
    add_executable(GPlatformSystemSchedulerTests tests/SystemSchedulerTests.cpp)
    target_link_libraries(GPlatformSystemSchedulerTests PRIVATE GPlatformSystemScheduler)
    add_test(NAME GPlatform.SystemScheduler COMMAND GPlatformSystemSchedulerTests)
endif()
