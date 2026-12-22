add_library(GPlatformViewportTools STATIC
    src/TransformGizmoController.cpp
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/src/TransformSystem.cpp"
)
add_library(GPlatform::ViewportTools ALIAS GPlatformViewportTools)
set_target_properties(GPlatformViewportTools PROPERTIES EXPORT_NAME ViewportTools)

target_include_directories(GPlatformViewportTools
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
)
target_compile_features(GPlatformViewportTools PUBLIC cxx_std_20)
target_compile_definitions(GPlatformViewportTools PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformViewportTools PUBLIC
    GPlatformRuntime
    GPlatform::SceneChangeHistory
)
if(MSVC)
    target_compile_options(GPlatformViewportTools PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8)
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformViewportToolsTests tests/TransformGizmoControllerTests.cpp)
    target_link_libraries(GPlatformViewportToolsTests PRIVATE GPlatform::ViewportTools)
    target_compile_options(GPlatformViewportToolsTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ViewportTools.TransformGizmoController COMMAND GPlatformViewportToolsTests)
    set_tests_properties(GPlatform.ViewportTools.TransformGizmoController PROPERTIES
        LABELS "level10;viewport;gizmo;scene;undo;redo" TIMEOUT 60)
endif()
