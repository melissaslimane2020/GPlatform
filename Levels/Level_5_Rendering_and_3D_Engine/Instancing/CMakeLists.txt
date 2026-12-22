add_library(GPlatformInstancing STATIC
    InstancedDrawBuilder.cpp
)
add_library(GPlatform::Instancing ALIAS GPlatformInstancing)

target_include_directories(GPlatformInstancing
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(GPlatformInstancing
    PUBLIC GPlatformSceneRendering
)
target_compile_features(GPlatformInstancing PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(GPlatformInstancing PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformInstancing PRIVATE /WX)
    endif()
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformInstancedDrawBuilderTests
        tests/InstancedDrawBuilderTests.cpp
    )
    target_link_libraries(GPlatformInstancedDrawBuilderTests PRIVATE GPlatformInstancing)
    target_compile_options(GPlatformInstancedDrawBuilderTests PRIVATE
        /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG
    )
    add_test(NAME GPlatform.InstancedDrawBuilder
        COMMAND GPlatformInstancedDrawBuilderTests
    )
    set_tests_properties(GPlatform.InstancedDrawBuilder PROPERTIES
        LABELS "render;instancing;batching;backend-neutral"
        TIMEOUT 60
    )
endif()
