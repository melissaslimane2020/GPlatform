cmake_minimum_required(VERSION 3.20)
project(GPlatformConfiguration VERSION 1.0.0 LANGUAGES CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
find_package(Threads REQUIRED)

add_library(GPlatformConfiguration
    src/Core/ConfigurationService.cpp
    src/Core/ConfigurationResolver.cpp
    src/Apply/ConfigurationApply.cpp
    src/Profiles/ConfigurationProfileStore.cpp
    src/Audit/ConfigurationAudit.cpp
    src/Security/ConfigurationAuthenticator.cpp
    src/Core/ConfigurationPath.cpp
    src/Platform/PlatformPaths.cpp
    src/Values/ConfigurationValue.cpp
    src/Schema/ConfigurationSchema.cpp
    src/Validation/ConfigurationValidator.cpp
    src/Serialization/ConfigurationSerializer.cpp
    src/Persistence/FileConfigurationStore.cpp
    src/Persistence/MemoryConfigurationStore.cpp
    src/Transactions/ConfigurationTransaction.cpp
    src/Recovery/ConfigurationRecovery.cpp
    src/Recovery/ConfigurationBackupRepository.cpp
    src/Diagnostics/ConfigurationDiagnostics.cpp
    src/Security/SecretProtector.cpp
)

# Phase 1 supports Windows desktop and Android targets only.
# Platform-specific implementations are selected explicitly so unsupported
# targets cannot accidentally compile against an incomplete native backend.
if(WIN32)
    target_sources(GPlatformConfiguration PRIVATE
        src/Platform/Windows/DPAPISecretProtector.cpp
        src/Platform/Windows/WindowsConfigurationPaths.cpp
    )
    target_link_libraries(GPlatformConfiguration PRIVATE Crypt32 Ole32 Shell32 Advapi32 Bcrypt)
elseif(ANDROID)
    target_sources(GPlatformConfiguration PRIVATE
        src/Platform/Android/AndroidSecretProtector.cpp
    )
else()
    message(FATAL_ERROR
        "GPlatformConfiguration Phase 1 supports Windows and Android targets only. "
        "Linux and macOS backends are deferred and are not supported by this release.")
endif()

add_library(GPlatform::Configuration ALIAS GPlatformConfiguration)
# Level 1's composition target consumes this stable module-owned alias.
add_library(GPlatformLevel1Configuration ALIAS GPlatformConfiguration)
set_target_properties(GPlatformConfiguration PROPERTIES EXPORT_NAME Configuration POSITION_INDEPENDENT_CODE ON)
target_compile_features(GPlatformConfiguration PUBLIC cxx_std_20)
target_link_libraries(GPlatformConfiguration PUBLIC Threads::Threads)
target_include_directories(GPlatformConfiguration PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
if(MSVC)
    target_compile_options(GPlatformConfiguration PRIVATE /W4 /permissive-)
else()
    target_compile_options(GPlatformConfiguration PRIVATE -Wall -Wextra -Wpedantic)
endif()

option(GPLATFORM_CONFIGURATION_BUILD_TESTS "Build configuration tests" OFF)
option(GPLATFORM_CONFIGURATION_BUILD_EXAMPLES "Build examples" OFF)
if(GPLATFORM_CONFIGURATION_BUILD_TESTS OR GPLATFORM_BUILD_TESTS)
    enable_testing()
    add_subdirectory(Tests)
endif()
if(GPLATFORM_CONFIGURATION_BUILD_EXAMPLES)
    add_subdirectory(Documentation/Examples)
endif()

configure_package_config_file(cmake/GPlatformConfigurationConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformConfigurationConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformConfiguration)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformConfigurationVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(TARGETS GPlatformConfiguration EXPORT GPlatformConfigurationTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY include/GPlatform/Configuration
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/GPlatform)
if(ANDROID)
    install(FILES
        src/Platform/Android/java/com/gplatform/configuration/ConfigurationSecretBridge.java
        DESTINATION ${CMAKE_INSTALL_DATADIR}/GPlatformConfiguration/android/java/com/gplatform/configuration)
endif()
install(EXPORT GPlatformConfigurationTargets FILE GPlatformConfigurationTargets.cmake
    NAMESPACE GPlatform:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformConfiguration)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformConfigurationConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformConfigurationVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformConfiguration)
