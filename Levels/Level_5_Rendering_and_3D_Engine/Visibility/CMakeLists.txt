add_library(GPlatformVisibility STATIC
    src/FrustumCulling.cpp
)
add_library(GPlatform::Visibility ALIAS GPlatformVisibility)

target_include_directories(GPlatformVisibility
    PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
# Visibility consumes Level 3's CPU spatial candidate contract; it never owns
# or queries graphics-device resources through this dependency.
target_link_libraries(GPlatformVisibility PUBLIC GPlatformSceneRendering GPlatform::WorldStreaming)
target_compile_features(GPlatformVisibility PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(GPlatformVisibility PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformVisibility PRIVATE /WX)
    endif()
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformFrustumCullingTests
        tests/FrustumCullingTests.cpp
    )
    target_link_libraries(GPlatformFrustumCullingTests PRIVATE GPlatform::Visibility)
    if(MSVC)
        target_compile_options(GPlatformFrustumCullingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
        if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
            target_compile_options(GPlatformFrustumCullingTests PRIVATE /WX)
        endif()
    endif()
    add_test(NAME GPlatform.FrustumCulling COMMAND GPlatformFrustumCullingTests)
    set_tests_properties(GPlatform.FrustumCulling PROPERTIES
        LABELS "renderer;visibility;frustum-culling;bounds;spatial-index"
        TIMEOUT 30
    )
endif()
