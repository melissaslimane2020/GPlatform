# Standalone Runtime Renderer and GPlatformPlayer host.
# This module owns all renderer/player-specific implementation and target wiring.
add_library(GPlatformD3D11RuntimeRenderer STATIC
    src/Renderer/D3D11RuntimeRenderer.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Direct3D11RenderCore/src/Renderer/D3D11VideoFramePresenter.cpp
    src/Renderer/RuntimeAssetResolver.cpp
)
target_include_directories(GPlatformD3D11RuntimeRenderer PUBLIC
    "${PROJECT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Direct3D11RenderCore/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/include"
)
target_compile_definitions(GPlatformD3D11RuntimeRenderer PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformD3D11RuntimeRenderer PUBLIC
    GPlatformRuntime GPlatformD3D11RenderCore GPlatformModelRendering d3dcompiler
)
if(MSVC)
    target_compile_options(GPlatformD3D11RuntimeRenderer PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformD3D11RuntimeRenderer PRIVATE /WX)
    endif()
endif()

add_library(GPlatformPlayerHost STATIC src/PlayerHost.cpp)
target_include_directories(GPlatformPlayerHost PUBLIC
    "${PROJECT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_definitions(GPlatformPlayerHost PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformPlayerHost PUBLIC GPlatformD3D11RuntimeRenderer shell32 user32 ole32)
if(MSVC)
    target_compile_options(GPlatformPlayerHost PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformPlayerHost PRIVATE /WX)
    endif()
endif()

add_executable(GPlatformPlayer WIN32 src/PlayerMain.cpp)
target_include_directories(GPlatformPlayer PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_definitions(GPlatformPlayer PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformPlayer PRIVATE GPlatformPlayerHost)
if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformPlayerHostLifecycleTests tests/PlayerHostLifecycleTests.cpp)
    target_link_libraries(GPlatformPlayerHostLifecycleTests PRIVATE GPlatformPlayerHost)
    target_compile_options(GPlatformPlayerHostLifecycleTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.PlayerHostLifecycle COMMAND GPlatformPlayerHostLifecycleTests)
    set_tests_properties(GPlatform.PlayerHostLifecycle PROPERTIES LABELS "player;host;lifecycle;d3d11" TIMEOUT 30 SKIP_RETURN_CODE 77)
endif()

if(MSVC)
    set_property(TARGET GPlatformPlayer PROPERTY MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
    target_compile_options(GPlatformPlayer PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformPlayer PRIVATE /WX)
    endif()
endif()
