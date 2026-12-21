cmake_minimum_required(VERSION 3.20)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
find_package(Threads REQUIRED)

# Sole owning implementation target for Level 1 memory and resource management.
add_library(GPlatformLevel1MemoryResources STATIC
    src/Memory/LinearArena.cpp
    src/Memory/Allocator.cpp
    src/Memory/MemoryManager.cpp
)
add_library(GPlatform::Level1::MemoryResources ALIAS GPlatformLevel1MemoryResources)
add_library(EngineMemory ALIAS GPlatformLevel1MemoryResources)
add_library(EngineMemory::EngineMemory ALIAS GPlatformLevel1MemoryResources)

target_compile_features(GPlatformLevel1MemoryResources PUBLIC cxx_std_20)
target_include_directories(GPlatformLevel1MemoryResources
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(GPlatformLevel1MemoryResources PUBLIC Threads::Threads)
set_target_properties(GPlatformLevel1MemoryResources PROPERTIES
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON
    EXPORT_NAME EngineMemory
)

configure_package_config_file(
    cmake/EngineMemoryConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/EngineMemoryConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/EngineMemory
)
configure_file(
    cmake/EngineMemoryVersion.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/EngineMemoryConfigVersion.cmake
    @ONLY
)

install(TARGETS GPlatformLevel1MemoryResources EXPORT EngineMemoryTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT EngineMemory
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
# WorldResourceOwnership is an in-tree Scene lifecycle integration. It depends
# on WorldLifecycleManager owned outside the standalone EngineMemory package,
# so do not export a header whose dependency closure is absent from this package.
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} COMPONENT EngineMemory
    REGEX "/GPlatform/Scene/WorldResourceOwnership\\.hpp$" EXCLUDE)
install(EXPORT EngineMemoryTargets
    FILE EngineMemoryTargets.cmake
    NAMESPACE EngineMemory::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/EngineMemory COMPONENT EngineMemory
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/EngineMemoryConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/EngineMemoryConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/EngineMemory COMPONENT EngineMemory
)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformMemoryModuleTests Tests/Unit/MemoryModuleTests.cpp)
    target_link_libraries(GPlatformMemoryModuleTests PRIVATE GPlatformLevel1MemoryResources)
    target_compile_features(GPlatformMemoryModuleTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformMemoryModuleTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformMemoryModuleTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.MemoryModule COMMAND GPlatformMemoryModuleTests)
    set_tests_properties(GPlatform.MemoryModule PROPERTIES LABELS "memory;unit;lifetime;concurrency")

    add_executable(GPlatformMemoryFailureRecoveryTests Tests/Unit/MemoryFailureRecoveryTests.cpp)
    target_link_libraries(GPlatformMemoryFailureRecoveryTests PRIVATE GPlatformLevel1MemoryResources)
    target_compile_features(GPlatformMemoryFailureRecoveryTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformMemoryFailureRecoveryTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformMemoryFailureRecoveryTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.MemoryFailureRecovery COMMAND GPlatformMemoryFailureRecoveryTests)
    set_tests_properties(GPlatform.MemoryFailureRecovery PROPERTIES LABELS "memory;allocator;unit;failure;recovery")

    add_executable(GPlatformBudgetAllocatorTests Tests/Unit/BudgetAllocatorTests.cpp)
    target_link_libraries(GPlatformBudgetAllocatorTests PRIVATE GPlatformLevel1MemoryResources)
    target_compile_features(GPlatformBudgetAllocatorTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformBudgetAllocatorTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformBudgetAllocatorTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.BudgetAllocator COMMAND GPlatformBudgetAllocatorTests)
    set_tests_properties(GPlatform.BudgetAllocator PROPERTIES LABELS "memory;allocator;unit;concurrency")

    add_executable(GPlatformMemoryIntegrationTests Tests/Integration/MemoryIntegrationTests.cpp)
    target_link_libraries(GPlatformMemoryIntegrationTests PRIVATE GPlatformLevel1MemoryResources)
    target_compile_features(GPlatformMemoryIntegrationTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformMemoryIntegrationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformMemoryIntegrationTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.MemoryIntegration COMMAND GPlatformMemoryIntegrationTests)
    set_tests_properties(GPlatform.MemoryIntegration PROPERTIES LABELS "memory;integration;pmr;pool")

    # This integration test crosses the MemoryResources, ECSWorld,
    # SystemScheduler, and EventBus module boundaries. Keep the standalone
    # package build independent from those optional in-repository modules.
    if(EXISTS "${CMAKE_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include/GPlatform/Scene/World.hpp"
       AND EXISTS "${CMAKE_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SystemScheduler/include/GPlatform/Scene/SystemScheduler.hpp"
       AND EXISTS "${CMAKE_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventBus.hpp")
    add_executable(GPlatformWorldResourceOwnershipTests
        Tests/Integration/WorldResourceOwnershipTests.cpp
    )
    target_include_directories(GPlatformWorldResourceOwnershipTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include
        ${CMAKE_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include
        ${CMAKE_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SystemScheduler/include
    )
    target_compile_features(GPlatformWorldResourceOwnershipTests PRIVATE cxx_std_20)
    target_link_libraries(GPlatformWorldResourceOwnershipTests PRIVATE GPlatformLevel1MemoryResources Threads::Threads)
    if(MSVC)
        target_compile_options(GPlatformWorldResourceOwnershipTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformWorldResourceOwnershipTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.WorldResourceOwnership COMMAND GPlatformWorldResourceOwnershipTests)
    set_tests_properties(GPlatform.WorldResourceOwnership PROPERTIES
        LABELS "memory;integration;ownership;lifecycle;concurrency")

    endif()

    add_executable(GPlatformMemorySecurityTests Tests/Security/MemorySecurityTests.cpp)
    target_link_libraries(GPlatformMemorySecurityTests PRIVATE GPlatformLevel1MemoryResources)
    target_compile_features(GPlatformMemorySecurityTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformMemorySecurityTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformMemorySecurityTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.MemorySecurity COMMAND GPlatformMemorySecurityTests)
    set_tests_properties(GPlatform.MemorySecurity PROPERTIES LABELS "memory;security;pool;pmr")

    add_executable(GPlatformMemorySafetyTests Tests/Security/MemorySafetyTests.cpp)
    target_link_libraries(GPlatformMemorySafetyTests PRIVATE GPlatformLevel1MemoryResources)
    target_compile_features(GPlatformMemorySafetyTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformMemorySafetyTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformMemorySafetyTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.MemorySafety COMMAND GPlatformMemorySafetyTests)
    set_tests_properties(GPlatform.MemorySafety PROPERTIES LABELS "memory;security;guarded")

    add_executable(GPlatformFixedMemoryPoolTests
        Tests/Unit/FixedMemoryPoolTests.cpp
    )
    target_include_directories(GPlatformFixedMemoryPoolTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_compile_features(GPlatformFixedMemoryPoolTests PRIVATE cxx_std_20)
    target_link_libraries(GPlatformFixedMemoryPoolTests PRIVATE GPlatformLevel1MemoryResources Threads::Threads)
    if(MSVC)
        target_compile_options(GPlatformFixedMemoryPoolTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformFixedMemoryPoolTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.FixedMemoryPool COMMAND GPlatformFixedMemoryPoolTests)
    set_tests_properties(GPlatform.FixedMemoryPool PROPERTIES
        LABELS "memory;pool;unit;concurrency")
endif()
