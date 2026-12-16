add_library(GPlatformLevel1JobSystem INTERFACE)
add_library(GPlatform::Level1::JobSystem ALIAS GPlatformLevel1JobSystem)
if(NOT TARGET GPlatformRuntime)
    message(FATAL_ERROR "Level 1 JobSystem requires GPlatformRuntime, which currently compiles src/Core/JobSystem.cpp.")
endif()
# JobSystem is presently compiled into GPlatformRuntime; this target gives it a
# stable Level 1 dependency name without compiling the implementation twice.
target_link_libraries(GPlatformLevel1JobSystem INTERFACE GPlatformRuntime)
target_include_directories(GPlatformLevel1JobSystem INTERFACE "${PROJECT_SOURCE_DIR}/include")
