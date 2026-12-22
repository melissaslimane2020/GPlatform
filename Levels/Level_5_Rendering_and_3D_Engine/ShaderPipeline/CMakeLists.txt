# Backend-neutral shader interface contracts consumed by renderer systems.
add_library(GPlatformShaderPipeline INTERFACE)
add_library(GPlatform::ShaderPipeline ALIAS GPlatformShaderPipeline)
target_include_directories(GPlatformShaderPipeline INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
