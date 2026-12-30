add_library(GPlatformViewport3D STATIC
    src/D3D11Viewport.cpp
)

# D3D11 and ModelRendering headers flow through their owning linked targets.
target_include_directories(GPlatformViewport3D
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_4_3D_Content_Creation_and_Editing/MeshEditing/GeometryCore/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_4_3D_Content_Creation_and_Editing/GeometryUndoRedo/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
        # Gameplay camera components are owned by Level 3 SystemScheduler.
        # Consume that lower-level contract directly; Level 5 must not link Level 6 Runtime.
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SystemScheduler/include"
)

target_compile_definitions(GPlatformViewport3D PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformViewport3D
    PUBLIC
        GPlatformD3D11RenderCore
        GPlatformModelRendering
        GPlatformGeometryUndoRedo
        GPlatformRuntime
        d3d11 dxgi d3dcompiler windowscodecs user32 gdi32
)

if(MSVC)
    target_compile_options(GPlatformViewport3D PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformViewport3D PRIVATE /WX)
    endif()
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformD3D11ViewportLifecycleTests
        tests/D3D11ViewportLifecycleTests.cpp
    )
    target_link_libraries(GPlatformD3D11ViewportLifecycleTests PRIVATE GPlatformViewport3D)
    target_compile_options(GPlatformD3D11ViewportLifecycleTests PRIVATE
        /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG
    )
    add_test(NAME GPlatform.D3D11ViewportLifecycle
        COMMAND GPlatformD3D11ViewportLifecycleTests
    )
    set_tests_properties(GPlatform.D3D11ViewportLifecycle PROPERTIES
        LABELS "viewport;d3d11;resize;picking;gizmo;device-recovery;warp"
        TIMEOUT 120
    )
endif()
