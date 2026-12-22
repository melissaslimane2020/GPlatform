# System 89 Content Browser is compiled into the shared runtime and owns its API and sources here.
target_sources(GPlatformRuntime PRIVATE
    src/MediaLibraryService.cpp
)
target_include_directories(GPlatformRuntime PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

# Keep the Content Browser regression suite with its owning system. The test
# exercises the real AssetRegistry and asynchronous media-processing services
# through the runtime target, rather than compiling duplicate implementations.
if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformContentBrowserTests
        tests/ContentBrowserTests.cpp
    )
    target_link_libraries(GPlatformContentBrowserTests PRIVATE GPlatformRuntime)
    target_compile_features(GPlatformContentBrowserTests PRIVATE cxx_std_20)

    if(MSVC)
        target_compile_options(GPlatformContentBrowserTests PRIVATE
            /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG
        )
        if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
            target_compile_options(GPlatformContentBrowserTests PRIVATE /WX)
        endif()
    endif()

    add_test(NAME GPlatform.ContentBrowser
        COMMAND GPlatformContentBrowserTests
    )
    set_tests_properties(GPlatform.ContentBrowser PROPERTIES
        LABELS "ContentBrowser;Integration;Assets;MediaProcessing"
        RUN_SERIAL TRUE
        TIMEOUT 90
    )
endif()
