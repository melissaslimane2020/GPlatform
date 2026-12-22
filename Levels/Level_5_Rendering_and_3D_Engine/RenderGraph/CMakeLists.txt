add_library(GPlatformRenderGraph INTERFACE)
add_library(GPlatform::RenderGraph ALIAS GPlatformRenderGraph)
target_include_directories(GPlatformRenderGraph INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
target_compile_features(GPlatformRenderGraph INTERFACE cxx_std_20)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformRenderGraphTests tests/RenderGraphTests.cpp)
    target_link_libraries(GPlatformRenderGraphTests PRIVATE GPlatform::RenderGraph)
    if(MSVC)
        target_compile_options(GPlatformRenderGraphTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
        if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
            target_compile_options(GPlatformRenderGraphTests PRIVATE /WX)
        endif()
    endif()
    add_test(NAME GPlatform.RenderGraph COMMAND GPlatformRenderGraphTests)
    set_tests_properties(GPlatform.RenderGraph PROPERTIES LABELS "renderer;render-graph" TIMEOUT 30)
endif()
