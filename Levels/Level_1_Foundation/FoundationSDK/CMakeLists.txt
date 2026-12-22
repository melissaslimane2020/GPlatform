add_library(GPlatformLevel1FoundationSDK INTERFACE)
add_library(GPlatform::FoundationSDK ALIAS GPlatformLevel1FoundationSDK)
add_library(GPlatform::Level1::FoundationSDK ALIAS GPlatformLevel1FoundationSDK)
target_compile_features(GPlatformLevel1FoundationSDK INTERFACE cxx_std_20)
target_include_directories(GPlatformLevel1FoundationSDK INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(GPlatformLevel1FoundationSDK INTERFACE
    GPlatformLevel1Foundation
    GPlatform::FoundationHealth)
install(TARGETS GPlatformLevel1FoundationSDK EXPORT GPlatformRuntimeTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformFoundationSDKConsumerTests tests/FoundationSDKConsumerTests.cpp)
    target_link_libraries(GPlatformFoundationSDKConsumerTests PRIVATE GPlatform::FoundationSDK)
    add_test(NAME GPlatform.FoundationSDK.Consumer COMMAND GPlatformFoundationSDKConsumerTests)
    set_tests_properties(GPlatform.FoundationSDK.Consumer PROPERTIES
        LABELS "foundation;sdk;consumer;integration" TIMEOUT 30)
endif()
