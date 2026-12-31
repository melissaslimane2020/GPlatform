add_library(GPlatformLevel1CoreEngineRuntime src/Engine.cpp)
add_library(GPlatform::Level1CoreEngineRuntime ALIAS GPlatformLevel1CoreEngineRuntime)
add_library(GPlatform::Level1::CoreEngineRuntime ALIAS GPlatformLevel1CoreEngineRuntime)
set_target_properties(GPlatformLevel1CoreEngineRuntime PROPERTIES EXPORT_NAME Level1CoreEngineRuntime)
target_compile_features(GPlatformLevel1CoreEngineRuntime PUBLIC cxx_std_20)
target_include_directories(GPlatformLevel1CoreEngineRuntime PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(GPlatformLevel1CoreEngineRuntime PUBLIC
    GPlatformLevel1FoundationComposition
    GPlatform::FoundationHealth)
if(MSVC)
    target_compile_options(GPlatformLevel1CoreEngineRuntime PRIVATE /W4 /permissive- /Zc:__cplusplus)
else()
    target_compile_options(GPlatformLevel1CoreEngineRuntime PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformCoreEngineRuntimeTests tests/RuntimeLifecycleTests.cpp)
    target_link_libraries(GPlatformCoreEngineRuntimeTests PRIVATE GPlatform::Level1CoreEngineRuntime)
    target_compile_features(GPlatformCoreEngineRuntimeTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformCoreEngineRuntimeTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformCoreEngineRuntimeTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.CoreEngineRuntime.Lifecycle COMMAND GPlatformCoreEngineRuntimeTests)
    set_tests_properties(GPlatform.CoreEngineRuntime.Lifecycle PROPERTIES
        LABELS "foundation;runtime;lifecycle;integration;health;failure-recovery" TIMEOUT 60)

    add_executable(GPlatformCoreEngineRuntimeStartFailureTests tests/RuntimeStartFailureRecoveryTests.cpp)
    target_link_libraries(GPlatformCoreEngineRuntimeStartFailureTests PRIVATE GPlatform::Level1CoreEngineRuntime)
    target_compile_features(GPlatformCoreEngineRuntimeStartFailureTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformCoreEngineRuntimeStartFailureTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformCoreEngineRuntimeStartFailureTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.CoreEngineRuntime.StartFailureRecovery COMMAND GPlatformCoreEngineRuntimeStartFailureTests)
    set_tests_properties(GPlatform.CoreEngineRuntime.StartFailureRecovery PROPERTIES
        LABELS "foundation;runtime;lifecycle;failure-recovery;rollback" TIMEOUT 60)

    add_executable(GPlatformCoreEngineRuntimeStopFailureTests tests/RuntimeStopFailureRecoveryTests.cpp)
    target_link_libraries(GPlatformCoreEngineRuntimeStopFailureTests PRIVATE GPlatform::Level1CoreEngineRuntime)
    target_compile_features(GPlatformCoreEngineRuntimeStopFailureTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformCoreEngineRuntimeStopFailureTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformCoreEngineRuntimeStopFailureTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.CoreEngineRuntime.StopFailureRecovery COMMAND GPlatformCoreEngineRuntimeStopFailureTests)
    set_tests_properties(GPlatform.CoreEngineRuntime.StopFailureRecovery PROPERTIES
        LABELS "foundation;runtime;lifecycle;failure-recovery;stop" TIMEOUT 60)
endif()

install(TARGETS GPlatformLevel1CoreEngineRuntime EXPORT GPlatformRuntimeTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
