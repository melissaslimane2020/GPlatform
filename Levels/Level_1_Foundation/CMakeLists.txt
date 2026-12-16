# Level 1 is the build-facing composition of the existing foundation libraries.
# Implementations remain in their current source modules until a separately
# reviewed migration can preserve public headers, ABI, and downstream includes.
add_library(GPlatformLevel1Foundation INTERFACE)
add_library(GPlatform::Level1::Foundation ALIAS GPlatformLevel1Foundation)

add_subdirectory(CoreEngineRuntime)
add_subdirectory(JobSystem)
add_subdirectory(EventBus)
add_subdirectory(MemoryResources)
add_subdirectory(Configuration)
add_subdirectory(LoggingDiagnostics)
add_subdirectory(TracingProfiling)
add_subdirectory(DependencyGraph)

target_link_libraries(GPlatformLevel1Foundation INTERFACE
    GPlatformLevel1CoreEngineRuntime
    GPlatformLevel1JobSystem
    GPlatformLevel1EventBus
    GPlatformLevel1MemoryResources
    GPlatformLevel1Configuration
    GPlatformLevel1LoggingDiagnostics
    GPlatformLevel1TracingProfiling
    GPlatformLevel1DependencyGraph
)

# The real editor/player/tool executables consume the foundation composition.
foreach(_consumer IN ITEMS GPlatform GPlatformPlayer GPlatformCooker)
    if(TARGET ${_consumer})
        target_link_libraries(${_consumer} PRIVATE GPlatformLevel1Foundation)
    endif()
endforeach()
