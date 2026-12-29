add_library(GPlatformFoundationContracts INTERFACE)
add_library(GPlatform::FoundationContracts ALIAS GPlatformFoundationContracts)
set_target_properties(GPlatformFoundationContracts PROPERTIES EXPORT_NAME FoundationContracts)

target_compile_features(GPlatformFoundationContracts INTERFACE cxx_std_20)
target_include_directories(GPlatformFoundationContracts INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformFoundationContractsTests
        tests/FoundationContractsTests.cpp
    )
    target_link_libraries(GPlatformFoundationContractsTests
        PRIVATE GPlatformFoundationContracts
    )
    target_compile_features(GPlatformFoundationContractsTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformFoundationContractsTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformFoundationContractsTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.FoundationContracts.Unit
        COMMAND GPlatformFoundationContractsTests
    )
    set_tests_properties(GPlatform.FoundationContracts.Unit PROPERTIES
        LABELS "foundation;contracts;unit"
        TIMEOUT 30
    )
endif()

install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(TARGETS GPlatformFoundationContracts EXPORT GPlatformRuntimeTargets)
