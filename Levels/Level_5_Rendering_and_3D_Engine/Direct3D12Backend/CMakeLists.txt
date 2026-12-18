add_library(GPlatformRenderingBackend STATIC
    src/D3D11BackendAdapter.cpp
    src/D3D12Backend.cpp
)
target_include_directories(GPlatformRenderingBackend PUBLIC
    "${PROJECT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Direct3D11RenderCore/include"
)
target_compile_definitions(GPlatformRenderingBackend PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformRenderingBackend PUBLIC GPlatformD3D11RenderCore d3d11 d3d12 dxgi dxguid)
if(MSVC)
    target_compile_options(GPlatformRenderingBackend PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformRenderingBackend PRIVATE /WX)
    endif()
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformD3D12BackendTests tests/D3D12BackendTests.cpp)
    target_link_libraries(GPlatformD3D12BackendTests PRIVATE GPlatformRenderingBackend)
    target_compile_options(GPlatformD3D12BackendTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.D3D12Backend COMMAND GPlatformD3D12BackendTests)
    set_tests_properties(GPlatform.D3D12Backend PROPERTIES
        LABELS "renderer;d3d12;gpu-lifetime;warp" TIMEOUT 60)
endif()
