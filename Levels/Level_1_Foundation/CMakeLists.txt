# Level 1 owns the complete implementation of each foundation subsystem.
add_library(GPlatformLevel1Foundation INTERFACE)
add_library(GPlatform::Level1::Foundation ALIAS GPlatformLevel1Foundation)

add_subdirectory(CoreEngineRuntime)
add_subdirectory(JobSystem)
if(NOT TARGET GPlatformLevel1EventBus)
    add_subdirectory(EventBus)
endif()
if(NOT TARGET GPlatformLevel1MemoryResources)
    add_subdirectory(MemoryResources)
endif()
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
    GPlatform::Subsystems
    GPlatformLevel1DependencyGraph
)

# The real editor/player/tool executables consume the foundation composition.
foreach(_consumer IN ITEMS GPlatform GPlatformPlayer GPlatformCooker)
    if(TARGET ${_consumer})
        target_link_libraries(${_consumer} PRIVATE GPlatformLevel1Foundation)
    endif()
endforeach()
