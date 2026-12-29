# ECSWorld owns the World model and its concrete storage implementation.
add_library(GPlatformECSWorldObjects OBJECT src/Scene/World.cpp)
gplatform_configure_runtime_object(GPlatformECSWorldObjects)
target_include_directories(GPlatformECSWorldObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include"
)
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformECSWorldObjects>)
