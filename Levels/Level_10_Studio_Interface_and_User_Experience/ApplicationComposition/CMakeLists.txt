add_library(GPlatformEditorApplicationComposition STATIC
    src/ApplicationCompositionRoot.cpp
)

add_library(GPlatform::EditorApplicationComposition ALIAS GPlatformEditorApplicationComposition)

target_include_directories(GPlatformEditorApplicationComposition
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_compile_features(GPlatformEditorApplicationComposition PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(GPlatformEditorApplicationComposition PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformApplicationCompositionRootTests
        tests/ApplicationCompositionRootTests.cpp
    )
    target_link_libraries(GPlatformApplicationCompositionRootTests
        PRIVATE GPlatformEditorApplicationComposition
    )
    if(MSVC)
        target_compile_options(GPlatformApplicationCompositionRootTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    endif()
    add_test(NAME GPlatform.ApplicationCompositionRoot
        COMMAND GPlatformApplicationCompositionRootTests)
endif()
