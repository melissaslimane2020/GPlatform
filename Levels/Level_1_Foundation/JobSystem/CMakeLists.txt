include(GNUInstallDirs)
find_package(Threads REQUIRED)

add_library(GPlatformJobSystem STATIC
    Source/JobSystem.cpp
    Source/JobGroup.cpp
    Source/JobSynchronization.cpp
    Source/RuntimeTaskCoordinator.cpp
)
add_library(GPlatform::JobSystem ALIAS GPlatformJobSystem)
set_target_properties(GPlatformJobSystem PROPERTIES EXPORT_NAME JobSystem)

add_library(GPlatformLevel1JobSystem INTERFACE)
add_library(GPlatform::Level1::JobSystem ALIAS GPlatformLevel1JobSystem)

target_include_directories(GPlatformJobSystem PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Public>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(GPlatformJobSystem PUBLIC cxx_std_20)
target_link_libraries(GPlatformJobSystem PUBLIC Threads::Threads)
target_link_libraries(GPlatformLevel1JobSystem INTERFACE GPlatformJobSystem)

# These compatibility definitions are meaningful only for Windows consumers.
# Keeping them off Android avoids leaking Win32 build assumptions into NDK targets.
if(WIN32)
    target_compile_definitions(GPlatformJobSystem PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

if(MSVC)
    target_compile_options(GPlatformJobSystem PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformJobSystem PRIVATE /WX)
    endif()
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    # The implementation is standard C++20 (threads, atomics and stop tokens);
    # Android NDK Clang and host Clang/GCC are supported without Win32 flags.
    target_compile_options(GPlatformJobSystem PRIVATE -Wall -Wextra -Wpedantic)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformJobSystem PRIVATE -Werror)
    endif()
else()
    message(FATAL_ERROR
        "GPlatformJobSystem requires MSVC, Clang, or GCC; unsupported compiler: ${CMAKE_CXX_COMPILER_ID}")
endif()

if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
    if(NOT MSVC)
        message(FATAL_ERROR "The ADDRESS sanitizer profile for GPlatformJobSystem currently requires MSVC.")
    endif()
    target_compile_options(GPlatformJobSystem PRIVATE /fsanitize=address)
endif()

install(TARGETS GPlatformJobSystem
    EXPORT GPlatformRuntimeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Public/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform"
)
