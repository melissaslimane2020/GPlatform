cmake_minimum_required(VERSION 3.20)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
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
    src/Distributed/OpenSslSecurityProvider.cpp)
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

option(GPLATFORM_EVENTS_BUILD_TESTS "Build GPlatform Events tests" ${GPLATFORM_BUILD_TESTS})
option(GPLATFORM_EVENTS_BUILD_EXAMPLES "Build GPlatform Events examples" OFF)
option(GPLATFORM_EVENTS_BUILD_BENCHMARKS "Build EventBus performance benchmarks" OFF)
if(GPLATFORM_EVENTS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(GPLATFORM_EVENTS_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
if(GPLATFORM_EVENTS_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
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
install(EXPORT GPlatformEventsTargets FILE GPlatformEventsTargets.cmake NAMESPACE GPlatform::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformEvents
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformEventsConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/GPlatformEventsVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GPlatformEvents
)
