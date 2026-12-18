add_library(GPlatformModelRendering STATIC
    src/Renderer/D3D11SceneRenderer.cpp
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

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformD3D11SceneRendererAssetLifecycleTests
        tests/D3D11SceneRendererAssetLifecycleTests.cpp
    )
    target_include_directories(GPlatformD3D11SceneRendererAssetLifecycleTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SystemScheduler/include"
    )
    target_link_libraries(GPlatformD3D11SceneRendererAssetLifecycleTests PRIVATE
        GPlatformModelRendering user32
    )
    target_compile_options(GPlatformD3D11SceneRendererAssetLifecycleTests PRIVATE
        /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG
    )
    add_test(NAME GPlatform.D3D11SceneRendererAssetLifecycle
        COMMAND GPlatformD3D11SceneRendererAssetLifecycleTests
    )
    set_tests_properties(GPlatform.D3D11SceneRendererAssetLifecycle PROPERTIES
        LABELS "renderer;d3d11;assets;scene;materials;textures;concurrency;gpu-lifetime"
        TIMEOUT 90
    )
endif()
