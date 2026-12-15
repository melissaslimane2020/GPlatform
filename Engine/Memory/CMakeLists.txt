cmake_minimum_required(VERSION 3.20)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(EngineMemory STATIC
    ../src/Memory/LinearArena.cpp
    ../src/Memory/Allocator.cpp
    ../src/Memory/MemoryManager.cpp
)
add_library(EngineMemory::EngineMemory ALIAS EngineMemory)

target_compile_features(EngineMemory PUBLIC cxx_std_20)
target_include_directories(EngineMemory
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

find_package(Threads REQUIRED)
target_link_libraries(EngineMemory PUBLIC Threads::Threads)
set_target_properties(EngineMemory PROPERTIES
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON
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

install(TARGETS EngineMemory EXPORT EngineMemoryTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ../include/Engine/Memory/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/Engine/Memory)
install(FILES ../include/Engine/Core/Error.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/Engine/Core)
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
