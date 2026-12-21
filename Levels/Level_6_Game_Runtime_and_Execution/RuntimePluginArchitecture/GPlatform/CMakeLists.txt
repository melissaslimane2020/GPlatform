# RuntimePluginArchitecture owns plugin registration and runtime plugin management.
add_library(GPlatformRuntimePluginArchitectureObjects OBJECT src/RuntimePluginManager.cpp)
gplatform_configure_runtime_object(GPlatformRuntimePluginArchitectureObjects)
target_include_directories(GPlatformRuntimePluginArchitectureObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/JobSystem/Public"
)
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformRuntimePluginArchitectureObjects>)
