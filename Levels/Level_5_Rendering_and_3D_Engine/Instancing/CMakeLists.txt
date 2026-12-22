add_library(GPlatformInstancing STATIC
    InstancedDrawBuilder.cpp
)
add_library(GPlatform::Instancing ALIAS GPlatformInstancing)

target_include_directories(GPlatformInstancing
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(GPlatformInstancing
    PUBLIC GPlatformSceneRendering
)
target_compile_features(GPlatformInstancing PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(GPlatformInstancing PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformInstancing PRIVATE /WX)
    endif()
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformInstancedDrawBuilderTests
        tests/InstancedDrawBuilderTests.cpp
    )
    target_link_libraries(GPlatformInstancedDrawBuilderTests PRIVATE GPlatformInstancing)
    target_compile_options(GPlatformInstancedDrawBuilderTests PRIVATE
        /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG
    )
    add_test(NAME GPlatform.InstancedDrawBuilder
        COMMAND GPlatformInstancedDrawBuilderTests
    )
    set_tests_properties(GPlatform.InstancedDrawBuilder PROPERTIES
        LABELS "render;instancing;batching;backend-neutral"
        TIMEOUT 60
    )
endif()

# The CPU builder remains backend-neutral. This optional executor is a separate
# adapter so the common instancing target does not acquire a graphics API dependency.
if(WIN32)
    add_library(GPlatformD3D11Instancing STATIC
        Backends/D3D11InstancedDrawExecutor.cpp
    )
    add_library(GPlatform::D3D11Instancing ALIAS GPlatformD3D11Instancing)
    target_include_directories(GPlatformD3D11Instancing
        PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
    target_link_libraries(GPlatformD3D11Instancing
        PUBLIC GPlatformInstancing GPlatformD3D11RenderCore d3d11
    )
    target_compile_features(GPlatformD3D11Instancing PUBLIC cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformD3D11Instancing PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
        if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
            target_compile_options(GPlatformD3D11Instancing PRIVATE /WX)
        endif()
    endif()
endif()

if(WIN32)
    add_library(GPlatformD3D12Instancing STATIC
        Backends/D3D12InstancedDrawExecutor.cpp
    )
    add_library(GPlatform::D3D12Instancing ALIAS GPlatformD3D12Instancing)
    target_include_directories(GPlatformD3D12Instancing
        PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
    target_link_libraries(GPlatformD3D12Instancing
        PUBLIC GPlatformInstancing GPlatformRenderingBackend
    )
    target_compile_features(GPlatformD3D12Instancing PUBLIC cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformD3D12Instancing PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
        if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
            target_compile_options(GPlatformD3D12Instancing PRIVATE /WX)
        endif()
    endif()
endif()
