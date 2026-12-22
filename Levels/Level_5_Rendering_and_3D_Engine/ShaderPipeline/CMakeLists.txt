# Backend-neutral shader interface contracts consumed by renderer systems.
add_library(GPlatformShaderPipeline STATIC
    Reflection/ShaderReflection.cpp
)
add_library(GPlatform::ShaderPipeline ALIAS GPlatformShaderPipeline)
target_include_directories(GPlatformShaderPipeline PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_features(GPlatformShaderPipeline PUBLIC cxx_std_20)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformShaderReflectionTests tests/ShaderReflectionTests.cpp)
    target_link_libraries(GPlatformShaderReflectionTests PRIVATE GPlatformShaderPipeline)
    target_compile_features(GPlatformShaderReflectionTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformShaderReflectionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    endif()
    add_test(NAME GPlatform.ShaderReflection COMMAND GPlatformShaderReflectionTests)
    set_tests_properties(GPlatform.ShaderReflection PROPERTIES
        LABELS "renderer;shader-pipeline;reflection;material-abi;backend-bindings"
        TIMEOUT 30
    )
endif()
