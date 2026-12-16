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
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../../Engine/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../Engine/include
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
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES ../../../Engine/include/Engine/Core/Error.hpp
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/Engine/Core)
install(EXPORT EngineMemoryTargets
    FILE EngineMemoryTargets.cmake
    NAMESPACE EngineMemory::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/EngineMemory
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/EngineMemoryConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/EngineMemoryConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/EngineMemory
)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformFixedMemoryPoolTests
        Tests/Unit/FixedMemoryPoolTests.cpp
    )
    target_include_directories(GPlatformFixedMemoryPoolTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_compile_features(GPlatformFixedMemoryPoolTests PRIVATE cxx_std_20)
    target_link_libraries(GPlatformFixedMemoryPoolTests PRIVATE Threads::Threads)
    if(MSVC)
        target_compile_options(GPlatformFixedMemoryPoolTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformFixedMemoryPoolTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.FixedMemoryPool COMMAND GPlatformFixedMemoryPoolTests)
    set_tests_properties(GPlatform.FixedMemoryPool PROPERTIES
        LABELS "memory;pool;unit;concurrency")
endif()
