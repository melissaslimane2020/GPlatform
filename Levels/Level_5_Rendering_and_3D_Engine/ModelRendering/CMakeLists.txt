set(_gplatform_pbr_vertex_shader "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/PBRVertex.hlsl")
set_source_files_properties(Shaders/PBRVertex.hlsl PROPERTIES HEADER_FILE_ONLY TRUE)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${_gplatform_pbr_vertex_shader}")
file(READ "${_gplatform_pbr_vertex_shader}" GPLATFORM_PBR_VERTEX_SHADER_SOURCE)
set(_gplatform_generated_shader_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${_gplatform_generated_shader_dir}")
configure_file(
    src/Renderer/PBRVertexShaderSource.hpp.in
    "${_gplatform_generated_shader_dir}/PBRVertexShaderSource.hpp"
    @ONLY
)

add_library(GPlatformModelRendering STATIC
    src/Renderer/D3D11SceneRenderer.cpp
    src/Renderer/SkinningPass.cpp
    src/Renderer/PBRVertexShaderSource.hpp.in
    Shaders/PBRVertex.hlsl
)

# Publish only ModelRendering's own headers. Runtime and D3D11 headers are
# supplied by the owning targets linked below, so consumers inherit the
# canonical include roots through target usage requirements.
target_include_directories(GPlatformModelRendering
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${_gplatform_generated_shader_dir}"
)

target_compile_definitions(GPlatformModelRendering PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformModelRendering
    PUBLIC GPlatformRuntime
    PRIVATE GPlatformD3D11RenderCore GPlatformVisibility d3dcompiler windowscodecs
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
    # GPlatformRuntime exports SystemScheduler's owning include directory.
    # Linking ModelRendering therefore supplies the full runtime header closure.
    target_include_directories(GPlatformD3D11SceneRendererAssetLifecycleTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(GPlatformD3D11SceneRendererAssetLifecycleTests PRIVATE
        GPlatformModelRendering GPlatformD3D11RenderCore user32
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

    # Cross-level integration: import a glTF, cook/extract the project, resolve
    # the extracted asset, then upload and submit it through the Level 5 renderer.
    add_executable(GPlatformThreeDAssetPipelineIntegrationTests
        "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/tests/ThreeDAssetPipelineIntegrationTests.cpp"
    )
    target_include_directories(GPlatformThreeDAssetPipelineIntegrationTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(GPlatformThreeDAssetPipelineIntegrationTests PRIVATE
        GPlatformModelRendering GPlatformD3D11RenderCore user32
    )
    target_compile_options(GPlatformThreeDAssetPipelineIntegrationTests PRIVATE
        /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG
    )
    add_test(NAME GPlatform.ThreeDAssetPipelineIntegration
        COMMAND GPlatformThreeDAssetPipelineIntegrationTests
    )
    set_tests_properties(GPlatform.ThreeDAssetPipelineIntegration PROPERTIES
        LABELS "asset-import;gltf;asset-cooking;asset-resolution;level-2;level-5;d3d11;integration"
        TIMEOUT 120
    )
endif()
