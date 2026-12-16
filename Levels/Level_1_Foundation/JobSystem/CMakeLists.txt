# The Level 1 Job System is the sole owner of the job scheduler implementation.
add_library(GPlatformJobSystem STATIC
    Source/JobSystem.cpp
)
add_library(GPlatform::JobSystem ALIAS GPlatformJobSystem)
add_library(GPlatformLevel1JobSystem INTERFACE)
add_library(GPlatform::Level1::JobSystem ALIAS GPlatformLevel1JobSystem)

target_include_directories(GPlatformJobSystem PUBLIC
    "${PROJECT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/Public"
)
find_package(Threads REQUIRED)
target_link_libraries(GPlatformJobSystem PUBLIC Threads::Threads)
target_link_libraries(GPlatformLevel1JobSystem INTERFACE GPlatformJobSystem)
