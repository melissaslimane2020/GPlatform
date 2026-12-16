add_library(GPlatformLevel1Configuration INTERFACE)
add_library(GPlatform::Level1::Configuration ALIAS GPlatformLevel1Configuration)
if(NOT TARGET GPlatformRuntime)
    message(FATAL_ERROR "Level 1 Configuration requires GPlatformRuntime.")
endif()
# The active application configuration implementation is currently compiled
# from src/Core/Configuration*.cpp into GPlatformRuntime.
target_link_libraries(GPlatformLevel1Configuration INTERFACE GPlatformRuntime)
target_include_directories(GPlatformLevel1Configuration INTERFACE "${PROJECT_SOURCE_DIR}/include")
