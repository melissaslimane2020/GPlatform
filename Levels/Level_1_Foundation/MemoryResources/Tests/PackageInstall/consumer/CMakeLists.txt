cmake_minimum_required(VERSION 3.20)
project(EngineMemoryPackageConsumer LANGUAGES CXX)

# EngineMemory is built with the repository's static MSVC CRT policy.
# Apply the same policy before creating the external consumer target to avoid
# LNK2038 RuntimeLibrary mismatches against the installed static library.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
        CACHE STRING "MSVC runtime matching the EngineMemory package" FORCE)
endif()

find_package(EngineMemory CONFIG REQUIRED)

set(_public_headers
    Engine/Memory/IAllocator.hpp
    Engine/Memory/MemoryTypes.hpp
    Engine/Memory/MemoryConfig.hpp
    Engine/Memory/MemoryErrors.hpp
    Engine/Memory/EngineResourceGovernor.hpp
    Engine/Memory/Allocator.hpp
    Engine/Memory/PmrMemoryResource.hpp
    Engine/Memory/MemoryManager.hpp
    Engine/Memory/LinearArena.hpp
    Engine/Memory/Arena/StackArena.hpp
    Engine/Memory/Arena/ArenaScope.hpp
    Engine/Memory/Arena/FrameArena.hpp
    Engine/Memory/Arena/DoubleBufferedArena.hpp
    Engine/Memory/Arena/ThreadLocalArena.hpp
    Engine/Memory/Ownership/ResourceHandle.hpp
    Engine/Memory/Ownership/ResourceRef.hpp
    Engine/Memory/Resources/ResourceManager.hpp
    Engine/Memory/Memory.hpp
    GPlatform/Audio/FixedMemoryPool.hpp
)

set(_header_sources)
foreach(_header IN LISTS _public_headers)
    string(MAKE_C_IDENTIFIER "${_header}" _header_id)
    set(_source "${CMAKE_CURRENT_BINARY_DIR}/headers/${_header_id}.cpp")
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/headers")
    file(WRITE "${_source}" "#include <${_header}>\n")
    list(APPEND _header_sources "${_source}")
endforeach()

add_executable(EngineMemoryPackageConsumer main.cpp ${_header_sources})
target_compile_features(EngineMemoryPackageConsumer PRIVATE cxx_std_20)
target_link_libraries(EngineMemoryPackageConsumer PRIVATE EngineMemory::EngineMemory)

enable_testing()
add_test(NAME EngineMemory.PackageConsumer COMMAND EngineMemoryPackageConsumer)
