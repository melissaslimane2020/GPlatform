# ResourceManagementPipeline owns cache, dependency graph, and lifecycle integration tests.
if(NOT GPLATFORM_BUILD_TESTS)
    return()
endif()

set(_gplatform_resource_tests
    ResourceRuntimeCacheTests
    SnapshotAssetDependencyGraphTests
    SnapshotAssetDependencyLifecycleTests
)
foreach(_test IN LISTS _gplatform_resource_tests)
    add_executable(GPlatform${_test}
        ${CMAKE_CURRENT_LIST_DIR}/../tests/${_test}.cpp
    )
    target_compile_features(GPlatform${_test} PRIVATE cxx_std_20)
    target_compile_definitions(GPlatform${_test} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(GPlatform${_test} PRIVATE GPlatformRuntime)
    if(MSVC)
        target_compile_options(GPlatform${_test} PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    else()
        target_compile_options(GPlatform${_test} PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.${_test} COMMAND GPlatform${_test})
    set_tests_properties(GPlatform.${_test} PROPERTIES
        LABELS "assets;resources;cache;dependency-graph;integration"
        TIMEOUT 60
    )
endforeach()
