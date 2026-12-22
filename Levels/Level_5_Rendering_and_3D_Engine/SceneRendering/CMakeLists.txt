add_library(GPlatformSceneRendering STATIC
    src/RenderItemExtractor.cpp
    ../Submission/RenderQueueBuilder.cpp
)

add_library(GPlatform::SceneRendering ALIAS GPlatformSceneRendering)

target_include_directories(GPlatformSceneRendering
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)

# RenderSnapshot is owned and published by Level 3. Linking its runtime target
# supplies that canonical public include root without copying the interface.
# No graphics backend is linked here: extraction and queue building are CPU-only.
target_link_libraries(GPlatformSceneRendering
    PUBLIC GPlatformRuntime
)

if(MSVC)
    target_compile_options(GPlatformSceneRendering PRIVATE
        /W4 /permissive- /Zc:__cplusplus /utf-8
    )
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformSceneRendering PRIVATE /WX)
    endif()
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformSceneRenderingTests
        tests/RenderItemExtractorTests.cpp
    )
    target_include_directories(GPlatformSceneRenderingTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
    )
    target_link_libraries(GPlatformSceneRenderingTests PRIVATE
        GPlatformSceneRendering
    )
    target_compile_options(GPlatformSceneRenderingTests PRIVATE
        /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG
    )
    add_test(NAME GPlatform.SceneRendering
        COMMAND GPlatformSceneRenderingTests
    )
    set_tests_properties(GPlatform.SceneRendering PROPERTIES
        LABELS "scene;render;render-items;backend-neutral"
        TIMEOUT 60
    )

    add_executable(GPlatformRenderQueueBuilderTests
        tests/RenderQueueBuilderTests.cpp
    )
    target_link_libraries(GPlatformRenderQueueBuilderTests PRIVATE
        GPlatformSceneRendering
    )
    target_compile_options(GPlatformRenderQueueBuilderTests PRIVATE
        /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG
    )
    add_test(NAME GPlatform.RenderQueueBuilder
        COMMAND GPlatformRenderQueueBuilderTests
    )
    set_tests_properties(GPlatform.RenderQueueBuilder PROPERTIES
        LABELS "render;render-queue;sorting;transparency"
        TIMEOUT 60
    )
endif()
