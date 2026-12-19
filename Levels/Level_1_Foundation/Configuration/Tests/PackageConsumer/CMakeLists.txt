cmake_minimum_required(VERSION 3.20)
project(GPlatformConfigurationConsumer LANGUAGES CXX)

if(NOT DEFINED GPLATFORM_REQUESTED_VERSION)
    set(GPLATFORM_REQUESTED_VERSION "1.0.0")
endif()
if(GPLATFORM_REQUIRE_EXACT)
    find_package(GPlatformConfiguration ${GPLATFORM_REQUESTED_VERSION} EXACT CONFIG REQUIRED)
else()
    find_package(GPlatformConfiguration ${GPLATFORM_REQUESTED_VERSION} CONFIG REQUIRED)
endif()

add_executable(configuration_package_consumer main.cpp)
target_link_libraries(configuration_package_consumer PRIVATE GPlatform::Configuration)
