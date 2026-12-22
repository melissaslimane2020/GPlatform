add_library(GPlatformLODSelector STATIC
    src/LODSelector.cpp
)
add_library(GPlatform::LODSelector ALIAS GPlatformLODSelector)

target_include_directories(GPlatformLODSelector
    PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
target_compile_features(GPlatformLODSelector PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(GPlatformLODSelector PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformLODSelector PRIVATE /WX)
    endif()
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformLODSelectorTests tests/LODSelectorTests.cpp)
    target_link_libraries(GPlatformLODSelectorTests PRIVATE GPlatform::LODSelector)
    if(MSVC)
        target_compile_options(GPlatformLODSelectorTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
        if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
            target_compile_options(GPlatformLODSelectorTests PRIVATE /WX)
        endif()
    endif()
    add_test(NAME GPlatform.LODSelector COMMAND GPlatformLODSelectorTests)
    set_tests_properties(GPlatform.LODSelector PROPERTIES
        LABELS "renderer;lod;screen-space-error;performance-budget"
        TIMEOUT 30
    )
endif()
