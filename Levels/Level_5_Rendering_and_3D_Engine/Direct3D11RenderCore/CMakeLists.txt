add_library(GPlatformD3D11RenderCore STATIC
    src/Renderer/D3D11RenderCore.cpp
    src/Renderer/D3D11GpuLifetime.cpp
    src/Renderer/D3D11VideoFramePresenter.cpp
)
target_include_directories(GPlatformD3D11RenderCore PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_include_directories(GPlatformD3D11RenderCore PRIVATE
    "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/MediaFoundationDecoder/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorGrading/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorCorrection/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/KeyframesAndTemporalAutomation/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/CoreEngineRuntime/include"
)
target_compile_definitions(GPlatformD3D11RenderCore PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformD3D11RenderCore PUBLIC d3d11 dxgi d3dcompiler)
if(MSVC)
    target_compile_options(GPlatformD3D11RenderCore PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformD3D11RenderCore PRIVATE /WX)
    endif()
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformD3D11GpuLifetimeTests
        tests/D3D11GpuLifetimeTests.cpp
    )
    target_link_libraries(GPlatformD3D11GpuLifetimeTests PRIVATE GPlatformD3D11RenderCore user32)
    target_compile_options(GPlatformD3D11GpuLifetimeTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.D3D11GpuLifetime COMMAND GPlatformD3D11GpuLifetimeTests)
    set_tests_properties(GPlatform.D3D11GpuLifetime PROPERTIES
        LABELS "renderer;d3d11;gpu-lifetime;device-loss;resize;resource-recreation;recovery;warp" TIMEOUT 60)
endif()

# Deterministic reference math and output-quality regression oracle for Level 5.
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../RenderQuality"
    "${CMAKE_CURRENT_BINARY_DIR}/RenderQuality")

# GPU profiling is owned by Level 5 Diagnostics/Profiling and consumes this D3D11 device contract.
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Diagnostics/Profiling"
    "${CMAKE_CURRENT_BINARY_DIR}/DiagnosticsProfiling")
