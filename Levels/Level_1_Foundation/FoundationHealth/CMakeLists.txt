find_package(Threads REQUIRED)

add_library(GPlatformLevel1FoundationHealth src/HealthRegistry.cpp)
add_library(GPlatform::FoundationHealth ALIAS GPlatformLevel1FoundationHealth)
add_library(GPlatform::Level1::FoundationHealth ALIAS GPlatformLevel1FoundationHealth)
set_target_properties(GPlatformLevel1FoundationHealth PROPERTIES EXPORT_NAME FoundationHealth)
target_compile_features(GPlatformLevel1FoundationHealth PUBLIC cxx_std_20)
target_link_libraries(GPlatformLevel1FoundationHealth PUBLIC Threads::Threads)
target_include_directories(GPlatformLevel1FoundationHealth PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
if(MSVC)
    target_compile_options(GPlatformLevel1FoundationHealth PRIVATE /W4 /permissive- /Zc:__cplusplus)
else()
    target_compile_options(GPlatformLevel1FoundationHealth PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformFoundationHealthTests tests/HealthRegistryTests.cpp)
    target_link_libraries(GPlatformFoundationHealthTests PRIVATE GPlatform::FoundationHealth)
    add_test(NAME GPlatform.FoundationHealth.Unit COMMAND GPlatformFoundationHealthTests)
    set_tests_properties(GPlatform.FoundationHealth.Unit PROPERTIES
        LABELS "foundation;health;unit;concurrency" TIMEOUT 30)
endif()

install(TARGETS GPlatformLevel1FoundationHealth EXPORT GPlatformRuntimeTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
