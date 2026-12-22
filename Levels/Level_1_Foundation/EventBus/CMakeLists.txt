cmake_minimum_required(VERSION 3.20)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# These are module-local switches. The unit-test default follows the repository
# setting for backwards compatibility, but every EventBus analysis profile is
# independently selectable and defaults to OFF.
if(DEFINED GPLATFORM_BUILD_TESTS)
    set(_gplatform_events_default_tests "${GPLATFORM_BUILD_TESTS}")
else()
    set(_gplatform_events_default_tests OFF)
endif()
option(GPLATFORM_EVENTS_BUILD_TESTS
    "Build GPlatform EventBus unit and integration tests"
    ${_gplatform_events_default_tests})
unset(_gplatform_events_default_tests)
option(GPLATFORM_EVENTS_BUILD_STRESS_TESTS
    "Build EventBus concurrency and stress tests"
    OFF)
option(GPLATFORM_EVENTS_BUILD_FUZZERS
    "Build Clang libFuzzer harnesses for EventBus binary parsers"
    OFF)
option(GPLATFORM_EVENTS_BUILD_BENCHMARKS
    "Build EventBus performance benchmarks"
    OFF)
option(GPLATFORM_EVENTS_BUILD_EXAMPLES
    "Build GPlatform EventBus examples"
    OFF)
set(GPLATFORM_EVENTS_SANITIZER "NONE" CACHE STRING
    "EventBus sanitizer profile: NONE, ADDRESS, THREAD, or UNDEFINED")
set_property(CACHE GPLATFORM_EVENTS_SANITIZER PROPERTY STRINGS
    NONE ADDRESS THREAD UNDEFINED)
string(TOUPPER "${GPLATFORM_EVENTS_SANITIZER}" GPLATFORM_EVENTS_SANITIZER)
if(NOT GPLATFORM_EVENTS_SANITIZER MATCHES "^(NONE|ADDRESS|THREAD|UNDEFINED)$")
    message(FATAL_ERROR
        "Unsupported GPLATFORM_EVENTS_SANITIZER='${GPLATFORM_EVENTS_SANITIZER}'. "
        "Supported values: NONE, ADDRESS, THREAD, UNDEFINED.")
endif()

if(GPLATFORM_EVENTS_BUILD_FUZZERS)
    if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR
            "GPLATFORM_EVENTS_BUILD_FUZZERS requires Clang with libFuzzer support.")
    endif()
    if(NOT GPLATFORM_EVENTS_SANITIZER STREQUAL "NONE")
        message(FATAL_ERROR
            "Use GPLATFORM_EVENTS_BUILD_FUZZERS for its built-in AddressSanitizer profile; "
            "do not combine fuzzing with GPLATFORM_EVENTS_SANITIZER.")
    endif()
endif()

# Threads and OpenSSL are production requirements of EventBus itself. No test,
# fuzzing, benchmark, or sanitizer-only package is discovered here.
find_package(Threads REQUIRED)
find_package(OpenSSL 3.0 REQUIRED COMPONENTS Crypto)

add_library(GPlatformLevel1EventBus STATIC
    src/EventBus.cpp
    src/EventQueue.cpp
    src/EventMiddlewarePipeline.cpp
    src/EventRetryPolicy.cpp
    src/EventRetryScheduler.cpp
    src/EventDeliveryExecutor.cpp
    src/EventFailureHandler.cpp
    src/EventJournal.cpp
    src/EventAuditStore.cpp
    src/EventRecoveryManager.cpp
    src/EventDeadLetterStore.cpp
    src/DeadLetterQueue.cpp
    src/EventOutbox.cpp
    src/DistributedOutboxRetryWorker.cpp
    src/Distributed/TcpTransport.cpp
    src/EventCheckpointStore.cpp
    src/Distributed/DistributedEventProtocol.cpp
    src/Distributed/PeerStateStore.cpp
    src/Distributed/OpenSslSecurityProvider.cpp
)
add_library(GPlatform::Level1::EventBus ALIAS GPlatformLevel1EventBus)
add_library(GPlatformEvents ALIAS GPlatformLevel1EventBus)
add_library(GPlatform::Events ALIAS GPlatformLevel1EventBus)
set_target_properties(GPlatformLevel1EventBus PROPERTIES
    EXPORT_NAME Events
    POSITION_INDEPENDENT_CODE ON
)
target_compile_features(GPlatformLevel1EventBus PUBLIC cxx_std_20)
target_link_libraries(GPlatformLevel1EventBus PUBLIC Threads::Threads OpenSSL::Crypto)
if(WIN32)
    target_link_libraries(GPlatformLevel1EventBus PUBLIC ws2_32)
endif()
target_include_directories(GPlatformLevel1EventBus PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
if(MSVC)
    target_compile_options(GPlatformLevel1EventBus PRIVATE /W4 /permissive- /Zc:__cplusplus)
else()
    target_compile_options(GPlatformLevel1EventBus PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Apply instrumentation only to the selected EventBus targets. The static
# production library remains an ordinary, uninstrumented target in the default
# configuration.
function(gplatform_events_apply_sanitizer target)
    if(GPLATFORM_EVENTS_SANITIZER STREQUAL "NONE")
        return()
    endif()

    get_target_property(_gplatform_events_target_type ${target} TYPE)
    if(GPLATFORM_EVENTS_SANITIZER STREQUAL "ADDRESS")
        if(MSVC)
            target_compile_options(${target} PRIVATE /fsanitize=address)
        elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(${target} PRIVATE -fsanitize=address -fno-omit-frame-pointer)
            if(_gplatform_events_target_type STREQUAL "STATIC_LIBRARY")
                target_link_options(${target} INTERFACE -fsanitize=address)
            else()
                target_link_options(${target} PRIVATE -fsanitize=address)
            endif()
        else()
            message(FATAL_ERROR "ADDRESS sanitizer is unsupported by this compiler.")
        endif()
    elseif(GPLATFORM_EVENTS_SANITIZER STREQUAL "THREAD")
        if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            message(FATAL_ERROR "THREAD sanitizer requires GCC or Clang on a supported non-MSVC platform.")
        endif()
        target_compile_options(${target} PRIVATE -fsanitize=thread -fno-omit-frame-pointer)
        if(_gplatform_events_target_type STREQUAL "STATIC_LIBRARY")
            target_link_options(${target} INTERFACE -fsanitize=thread)
        else()
            target_link_options(${target} PRIVATE -fsanitize=thread)
        endif()
    elseif(GPLATFORM_EVENTS_SANITIZER STREQUAL "UNDEFINED")
        if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            message(FATAL_ERROR "UNDEFINED sanitizer requires GCC or Clang.")
        endif()
        target_compile_options(${target} PRIVATE -fsanitize=undefined -fno-omit-frame-pointer)
        if(_gplatform_events_target_type STREQUAL "STATIC_LIBRARY")
            target_link_options(${target} INTERFACE -fsanitize=undefined)
        else()
            target_link_options(${target} PRIVATE -fsanitize=undefined)
        endif()
    endif()
    unset(_gplatform_events_target_type)
endfunction()

gplatform_events_apply_sanitizer(GPlatformLevel1EventBus)

if(GPLATFORM_EVENTS_BUILD_FUZZERS)
    target_compile_options(GPlatformLevel1EventBus PRIVATE
        -fsanitize=fuzzer-no-link,address
        -fno-omit-frame-pointer
    )
    # Every executable consuming the instrumented static library must link
    # the AddressSanitizer runtime, including non-fuzzer test executables.
    target_link_options(GPlatformLevel1EventBus INTERFACE -fsanitize=address)
endif()

if(GPLATFORM_EVENTS_BUILD_TESTS OR GPLATFORM_EVENTS_BUILD_STRESS_TESTS OR GPLATFORM_EVENTS_BUILD_FUZZERS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(GPLATFORM_EVENTS_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()

if(GPLATFORM_EVENTS_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

configure_package_config_file(cmake/GPlatformEventsConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformEventsConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformEvents
)
configure_file(cmake/GPlatformEventsVersion.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformEventsVersion.cmake @ONLY
)
install(TARGETS GPlatformLevel1EventBus EXPORT GPlatformEventsTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(DIRECTORY include/GPlatform/Events
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/GPlatform
)
install(FILES include/GPlatform/Core/EventBus.hpp
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/GPlatform/Core
)
install(EXPORT GPlatformEventsTargets FILE GPlatformEventsTargets.cmake NAMESPACE GPlatform::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformEvents
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformEventsConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformEventsVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformEvents
)
