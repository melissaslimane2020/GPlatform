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
