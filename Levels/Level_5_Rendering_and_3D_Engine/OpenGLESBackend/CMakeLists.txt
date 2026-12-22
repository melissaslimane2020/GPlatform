if(NOT ANDROID)
    message(FATAL_ERROR "OpenGLESBackend requires the Android NDK GLES 3.0 toolchain.")
endif()
find_library(GPLATFORM_OPENGLES_LIBRARY GLESv3 REQUIRED)
find_library(GPLATFORM_EGL_LIBRARY EGL REQUIRED)

add_library(GPlatformOpenGLESBackend STATIC
    SceneRendering/GLESSceneRenderer.cpp
    ../Instancing/InstancedDrawBuilder.cpp
    ../Instancing/Backends/GLESInstancedDrawExecutor.cpp)
add_library(GPlatform::OpenGLESBackend ALIAS GPlatformOpenGLESBackend)
target_include_directories(GPlatformOpenGLESBackend PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/SceneRendering/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../Instancing/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/SceneRendering/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include")
target_compile_features(GPlatformOpenGLESBackend PUBLIC cxx_std_20)
target_link_libraries(GPlatformOpenGLESBackend PUBLIC ${GPLATFORM_OPENGLES_LIBRARY})
target_compile_options(GPlatformOpenGLESBackend PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(GPlatformOpenGLESBackend PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(GPLATFORM_BUILD_TESTS)
    enable_testing()
    add_executable(GPlatformOpenGLESSceneRendererContractTests
        SceneRendering/tests/GLESSceneRendererContractTests.cpp)
    target_link_libraries(GPlatformOpenGLESSceneRendererContractTests PRIVATE GPlatformOpenGLESBackend ${GPLATFORM_EGL_LIBRARY})
    target_compile_features(GPlatformOpenGLESSceneRendererContractTests PRIVATE cxx_std_20)
    target_compile_options(GPlatformOpenGLESSceneRendererContractTests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME GPlatform.OpenGLESSceneRendererContract COMMAND GPlatformOpenGLESSceneRendererContractTests)
    set_tests_properties(GPlatform.OpenGLESSceneRendererContract PROPERTIES
        LABELS "android;opengles;scene;mesh;texture;material;depth;render-items" TIMEOUT 30)
endif()
