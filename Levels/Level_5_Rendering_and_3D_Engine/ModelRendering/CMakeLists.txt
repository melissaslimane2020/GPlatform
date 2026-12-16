add_library(GPlatformModelRendering STATIC
    src/Renderer/D3D11SceneRenderer.cpp
    src/Renderer/RuntimeAssetResolver.cpp
)

target_include_directories(GPlatformModelRendering
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Direct3D11RenderCore/include"
)

target_compile_definitions(GPlatformModelRendering PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformModelRendering
    PUBLIC GPlatformRuntime GPlatformD3D11RenderCore d3dcompiler windowscodecs
)

if(MSVC)
    target_compile_options(GPlatformModelRendering PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformModelRendering PRIVATE /WX)
    endif()
endif()
