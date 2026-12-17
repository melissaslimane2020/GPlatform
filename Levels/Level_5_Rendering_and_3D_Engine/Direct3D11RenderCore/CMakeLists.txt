add_library(GPlatformD3D11RenderCore STATIC
    src/Renderer/D3D11RenderCore.cpp
    src/Renderer/D3D11VideoFramePresenter.cpp
)
target_include_directories(GPlatformD3D11RenderCore PUBLIC
    "${PROJECT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_definitions(GPlatformD3D11RenderCore PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformD3D11RenderCore PUBLIC d3d11 dxgi d3dcompiler)
if(MSVC)
    target_compile_options(GPlatformD3D11RenderCore PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformD3D11RenderCore PRIVATE /WX)
    endif()
endif()
