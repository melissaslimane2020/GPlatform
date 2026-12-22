add_library(GPlatformMaterialSystem INTERFACE)
add_library(GPlatform::Materials ALIAS GPlatformMaterialSystem)
target_include_directories(GPlatformMaterialSystem INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(GPlatformMaterialSystem INTERFACE GPlatformShaderPipeline)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformMaterialSystemTests tests/MaterialSystemTests.cpp)
    target_link_libraries(GPlatformMaterialSystemTests PRIVATE GPlatformMaterialSystem)
    target_compile_features(GPlatformMaterialSystemTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformMaterialSystemTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    endif()
    add_test(NAME GPlatform.MaterialSystem COMMAND GPlatformMaterialSystemTests)
    set_tests_properties(GPlatform.MaterialSystem PROPERTIES LABELS "renderer;materials;pbr;shader-interface;gpu-layout" TIMEOUT 30)
endif()
