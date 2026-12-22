if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformBackendParityTests
        BackendParityTests.cpp
    )
    target_compile_features(GPlatformBackendParityTests PRIVATE cxx_std_20)
    target_compile_definitions(GPlatformBackendParityTests PRIVATE
        GPLATFORM_BACKEND_PARITY_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures"
    )
    if(MSVC)
        target_compile_options(GPlatformBackendParityTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    else()
        target_compile_options(GPlatformBackendParityTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME GPlatform.BackendParity.ReferenceAndTolerance
        COMMAND GPlatformBackendParityTests)
    set_tests_properties(GPlatform.BackendParity.ReferenceAndTolerance PROPERTIES
        LABELS "renderer;backend-parity;image;srgb;golden" TIMEOUT 30)
endif()
