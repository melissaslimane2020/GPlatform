add_library(GPlatformLevel1FoundationSecurity INTERFACE)
add_library(GPlatform::Level1::FoundationSecurity ALIAS GPlatformLevel1FoundationSecurity)

target_compile_features(GPlatformLevel1FoundationSecurity INTERFACE cxx_std_20)
target_include_directories(GPlatformLevel1FoundationSecurity INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformFoundationSecurityTests tests/AuthorizationTests.cpp)
    target_link_libraries(GPlatformFoundationSecurityTests PRIVATE GPlatformLevel1FoundationSecurity)
    target_compile_features(GPlatformFoundationSecurityTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformFoundationSecurityTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
    else()
        target_compile_options(GPlatformFoundationSecurityTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.FoundationSecurity.Unit COMMAND GPlatformFoundationSecurityTests)
    set_tests_properties(GPlatform.FoundationSecurity.Unit PROPERTIES
        LABELS "foundation;security;authorization;unit"
        TIMEOUT 30
    )
endif()

install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(TARGETS GPlatformLevel1FoundationSecurity EXPORT GPlatformRuntimeTargets)
