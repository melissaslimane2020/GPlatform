add_library(GPlatformResourceStreaming STATIC
    src/ResidencyManager.cpp
)
add_library(GPlatform::ResourceStreaming ALIAS GPlatformResourceStreaming)
target_include_directories(GPlatformResourceStreaming PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_features(GPlatformResourceStreaming PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(GPlatformResourceStreaming PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformResourceStreaming PRIVATE /WX)
    endif()
else()
    target_compile_options(GPlatformResourceStreaming PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformResidencyManagerTests tests/ResidencyManagerTests.cpp)
    target_link_libraries(GPlatformResidencyManagerTests PRIVATE GPlatformResourceStreaming)
    target_compile_features(GPlatformResidencyManagerTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformResidencyManagerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    else()
        target_compile_options(GPlatformResidencyManagerTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.ResourceStreaming.ResidencyManager COMMAND GPlatformResidencyManagerTests)
    set_tests_properties(GPlatform.ResourceStreaming.ResidencyManager PROPERTIES
        LABELS "renderer;resource-streaming;gpu-residency;eviction;async-upload;reload" TIMEOUT 30)
endif()
