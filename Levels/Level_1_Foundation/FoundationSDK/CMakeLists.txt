include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# This is the complete Level 1 public dependency closure. Keep the SDK target
# linked to the owning implementation targets; do not duplicate their code.
add_library(GPlatformLevel1FoundationSDK INTERFACE)
add_library(GPlatform::FoundationSDK ALIAS GPlatformLevel1FoundationSDK)
add_library(GPlatform::Level1::FoundationSDK ALIAS GPlatformLevel1FoundationSDK)
set_target_properties(GPlatformLevel1FoundationSDK PROPERTIES EXPORT_NAME FoundationSDK)
target_compile_features(GPlatformLevel1FoundationSDK INTERFACE cxx_std_20)
target_include_directories(GPlatformLevel1FoundationSDK INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(GPlatformLevel1FoundationSDK INTERFACE
    $<BUILD_INTERFACE:GPlatformFoundationContracts>
    $<INSTALL_INTERFACE:GPlatform::FoundationContracts>
    $<BUILD_INTERFACE:GPlatformJobSystem>
    $<INSTALL_INTERFACE:GPlatform::JobSystem>
    $<BUILD_INTERFACE:GPlatformLevel1EventBus>
    $<INSTALL_INTERFACE:GPlatform::Events>
    $<BUILD_INTERFACE:GPlatformLevel1MemoryResources>
    $<INSTALL_INTERFACE:EngineMemory::EngineMemory>
    $<BUILD_INTERFACE:GPlatformConfiguration>
    $<INSTALL_INTERFACE:GPlatform::Configuration>
    $<BUILD_INTERFACE:GPlatformDiagnostics>
    $<INSTALL_INTERFACE:GPlatform::Diagnostics>
    $<BUILD_INTERFACE:GPlatformLevel1TracingProfiling>
    $<INSTALL_INTERFACE:GPlatform::TracingProfiling>
    $<BUILD_INTERFACE:GPlatformDependencyGraphCore>
    $<INSTALL_INTERFACE:GPlatform::Level1::DependencyGraphCore>
    $<BUILD_INTERFACE:GPlatformSubsystems>
    $<INSTALL_INTERFACE:GPlatform::Subsystems>
    $<BUILD_INTERFACE:GPlatformLevel1FoundationComposition>
    $<INSTALL_INTERFACE:GPlatform::FoundationComposition>
    $<BUILD_INTERFACE:GPlatformLevel1FoundationSecurity>
    $<INSTALL_INTERFACE:GPlatform::FoundationSecurity>
    $<BUILD_INTERFACE:GPlatformLevel1FoundationHealth>
    $<INSTALL_INTERFACE:GPlatform::FoundationHealth>
    $<BUILD_INTERFACE:GPlatformLevel1CoreEngineRuntime>
    $<INSTALL_INTERFACE:GPlatform::Level1CoreEngineRuntime>
)

# Export only the aggregation target. Every implementation library remains in
# its owning package export set; the SDK config resolves those packages first.
install(TARGETS GPlatformLevel1FoundationSDK
    EXPORT GPlatformFoundationSDKTargets
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

# Install the complete public header surface from each owning Foundation module.
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../FoundationContracts/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../JobSystem/Public/GPlatform/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/GPlatform)
install(DIRECTORY ../EventBus/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../MemoryResources/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../Configuration/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../LoggingDiagnostics/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../LoggingDiagnostics/Engine/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../LoggingDiagnostics/integrations/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../TracingProfiling/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../TracingProfiling/Engine/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../DependencyGraph/Subsystems/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../FoundationComposition/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../FoundationSecurity/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../FoundationHealth/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../CoreEngineRuntime/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/GPlatformFoundationSDKConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformFoundationSDKConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformFoundationSDK)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformFoundationSDKConfigVersion.cmake
    VERSION 1.0.0
    COMPATIBILITY SameMajorVersion)

install(EXPORT GPlatformFoundationSDKTargets
    FILE GPlatformFoundationSDKTargets.cmake
    NAMESPACE GPlatform::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformFoundationSDK)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformFoundationSDKConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformFoundationSDKConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformFoundationSDK)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformFoundationSDKConsumerTests tests/FoundationSDKConsumerTests.cpp)
    target_link_libraries(GPlatformFoundationSDKConsumerTests PRIVATE GPlatform::FoundationSDK)
    add_test(NAME GPlatform.FoundationSDK.Consumer COMMAND GPlatformFoundationSDKConsumerTests)
    set_tests_properties(GPlatform.FoundationSDK.Consumer PROPERTIES
        LABELS "foundation;sdk;consumer;integration" TIMEOUT 30)

    add_test(NAME GPlatform.FoundationSDK.InstallConsume
        COMMAND ${CMAKE_COMMAND}
            "-DCMAKE_COMMAND=${CMAKE_COMMAND}"
            "-DBUILD_DIRECTORY=${PROJECT_BINARY_DIR}"
            "-DTEST_SOURCE_DIRECTORY=${CMAKE_CURRENT_SOURCE_DIR}/tests/ExternalConsumer"
            "-DTEST_BINARY_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/external-consumer"
            "-DINSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/external-consumer/install"
            "-DCONFIGURATION=$<CONFIG>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/RunInstallConsumer.cmake")
    set_tests_properties(GPlatform.FoundationSDK.InstallConsume PROPERTIES
        LABELS "foundation;sdk;package;relocation;integration" TIMEOUT 300)
endif()
