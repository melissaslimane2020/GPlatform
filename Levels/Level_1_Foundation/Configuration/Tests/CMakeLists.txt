add_test(NAME GPlatformConfigurationAndroidBridgeParity
    COMMAND ${CMAKE_COMMAND}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/VerifyAndroidBridgeParity.cmake")
add_test(NAME GPlatformConfigurationAndroidApplicationIntegration
    COMMAND ${CMAKE_COMMAND}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/VerifyAndroidApplicationIntegration.cmake")

add_executable(GPlatformConfigurationTests Unit/ConfigurationServiceTests.cpp)
target_link_libraries(GPlatformConfigurationTests PRIVATE GPlatform::Configuration)
if(MSVC)
    target_compile_options(GPlatformConfigurationTests PRIVATE /UNDEBUG)
else()
    target_compile_options(GPlatformConfigurationTests PRIVATE -UNDEBUG)
endif()
add_test(NAME GPlatformConfigurationTests COMMAND GPlatformConfigurationTests)

add_executable(GPlatformCompatibilityFormatMigrationTests Compatibility/ConfigurationFormatMigrationTests.cpp)
target_link_libraries(GPlatformCompatibilityFormatMigrationTests PRIVATE GPlatform::Configuration)
add_test(NAME GPlatformCompatibilityFormatMigrationTests COMMAND GPlatformCompatibilityFormatMigrationTests)

add_executable(GPlatformConfigurationSecretStorageTests Security/ConfigurationSecretStorageTests.cpp)
target_link_libraries(GPlatformConfigurationSecretStorageTests PRIVATE GPlatform::Configuration)
add_test(NAME GPlatformConfigurationSecretStorageTests COMMAND GPlatformConfigurationSecretStorageTests)

add_executable(GPlatformConfigurationPlatformPathTests Security/ConfigurationPlatformPathTests.cpp)
target_link_libraries(GPlatformConfigurationPlatformPathTests PRIVATE GPlatform::Configuration)
add_test(NAME GPlatformConfigurationPlatformPathTests COMMAND GPlatformConfigurationPlatformPathTests)

if(WIN32)
    target_link_libraries(GPlatformConfigurationSecretStorageTests PRIVATE Advapi32)
    target_link_libraries(GPlatformCompatibilityFormatMigrationTests PRIVATE Advapi32)
endif()

add_executable(GPlatformConfigurationSchemaContractTests Unit/ConfigurationSchemaContractTests.cpp)
target_link_libraries(GPlatformConfigurationSchemaContractTests PRIVATE GPlatform::Configuration)
add_test(NAME GPlatformConfigurationSchemaContractTests COMMAND GPlatformConfigurationSchemaContractTests)

add_test(NAME GPlatformConfigurationInstalledPackageConsumer
    COMMAND ${CMAKE_COMMAND}
        "-DGPLATFORM_BINARY_DIR=${PROJECT_BINARY_DIR}"
        "-DGPLATFORM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
        "-DGPLATFORM_TEST_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/installed-package-consumer"
        "-DGPLATFORM_GENERATOR=${CMAKE_GENERATOR}"
        "-DGPLATFORM_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
        "-DGPLATFORM_ANDROID_ABI=${ANDROID_ABI}"
        "-DGPLATFORM_ANDROID_PLATFORM=${ANDROID_PLATFORM}"
        "-DGPLATFORM_CONFIG=$<CONFIG>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/PackageConsumer/RunInstalledPackageConsumer.cmake")

add_executable(GPlatformConfigurationConcurrencyTests
    Concurrency/ConfigurationServiceConcurrencyTests.cpp)
target_link_libraries(GPlatformConfigurationConcurrencyTests
    PRIVATE GPlatform::Configuration)
if(MSVC)
    target_compile_options(GPlatformConfigurationConcurrencyTests PRIVATE /W4 /permissive- /UNDEBUG)
else()
    target_compile_options(GPlatformConfigurationConcurrencyTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
endif()
add_test(NAME GPlatformConfigurationConcurrencyTests
    COMMAND GPlatformConfigurationConcurrencyTests)
set_tests_properties(GPlatformConfigurationConcurrencyTests PROPERTIES
    LABELS "configuration;concurrency;snapshot"
    TIMEOUT 30)

add_executable(GPlatformConfigurationApplyCancellationTests Unit/ConfigurationApplyCancellationTests.cpp)
target_link_libraries(GPlatformConfigurationApplyCancellationTests PRIVATE GPlatform::Configuration)
if(MSVC)
    target_compile_options(GPlatformConfigurationApplyCancellationTests PRIVATE /UNDEBUG)
else()
    target_compile_options(GPlatformConfigurationApplyCancellationTests PRIVATE -UNDEBUG)
endif()
add_test(NAME GPlatformConfigurationApplyCancellationTests COMMAND GPlatformConfigurationApplyCancellationTests)

add_executable(GPlatformConfigurationAuditStoreTests Security/ConfigurationAuditStoreTests.cpp)
target_link_libraries(GPlatformConfigurationAuditStoreTests PRIVATE GPlatform::Configuration)
add_test(NAME GPlatformConfigurationAuditStoreTests COMMAND GPlatformConfigurationAuditStoreTests)

add_executable(GPlatformConfigurationAuthorizationAuditTests Security/ConfigurationAuthorizationAuditTests.cpp)
target_link_libraries(GPlatformConfigurationAuthorizationAuditTests PRIVATE GPlatform::Configuration)
add_test(NAME GPlatformConfigurationAuthorizationAuditTests COMMAND GPlatformConfigurationAuthorizationAuditTests)

add_executable(GPlatformConfigurationAuthenticatorTests Security/ConfigurationAuthenticatorTests.cpp)
target_link_libraries(GPlatformConfigurationAuthenticatorTests PRIVATE GPlatform::Configuration)
add_test(NAME GPlatformConfigurationAuthenticatorTests COMMAND GPlatformConfigurationAuthenticatorTests)

add_executable(GPlatformConfigurationBackupRepositoryTests Security/ConfigurationBackupRepositoryTests.cpp)
target_link_libraries(GPlatformConfigurationBackupRepositoryTests PRIVATE GPlatform::Configuration)
add_test(NAME GPlatformConfigurationBackupRepositoryTests COMMAND GPlatformConfigurationBackupRepositoryTests)

foreach(_configuration_assert_test IN ITEMS
    GPlatformCompatibilityFormatMigrationTests
    GPlatformConfigurationSecretStorageTests
    GPlatformConfigurationPlatformPathTests
    GPlatformConfigurationAuditStoreTests
    GPlatformConfigurationAuthorizationAuditTests
    GPlatformConfigurationAuthenticatorTests
    GPlatformConfigurationBackupRepositoryTests)
    if(MSVC)
        target_compile_options(${_configuration_assert_test} PRIVATE /UNDEBUG)
    else()
        target_compile_options(${_configuration_assert_test} PRIVATE -UNDEBUG)
    endif()
endforeach()

add_executable(GPlatformConfigurationPersistenceFailureRecoveryTests
    FailureRecovery/ConfigurationPersistenceFailureRecoveryTests.cpp)
target_link_libraries(GPlatformConfigurationPersistenceFailureRecoveryTests
    PRIVATE GPlatform::Configuration)
if(MSVC)
    target_compile_options(GPlatformConfigurationPersistenceFailureRecoveryTests PRIVATE /W4 /permissive- /UNDEBUG)
else()
    target_compile_options(GPlatformConfigurationPersistenceFailureRecoveryTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
endif()
add_test(NAME GPlatformConfigurationPersistenceFailureRecoveryTests
    COMMAND GPlatformConfigurationPersistenceFailureRecoveryTests)
set_tests_properties(GPlatformConfigurationPersistenceFailureRecoveryTests PROPERTIES
    LABELS "configuration;failure;recovery;persistence"
    TIMEOUT 60)
