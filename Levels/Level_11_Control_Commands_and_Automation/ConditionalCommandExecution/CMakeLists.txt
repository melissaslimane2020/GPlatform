include(GNUInstallDirs)

add_library(GPlatformConditionalCommandExecution INTERFACE)
add_library(GPlatform::ConditionalCommandExecution ALIAS GPlatformConditionalCommandExecution)
set_target_properties(GPlatformConditionalCommandExecution PROPERTIES EXPORT_NAME ConditionalCommandExecution)
target_include_directories(GPlatformConditionalCommandExecution INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)
target_compile_features(GPlatformConditionalCommandExecution INTERFACE cxx_std_20)

install(TARGETS GPlatformConditionalCommandExecution EXPORT GPlatformRuntimeTargets)
install(DIRECTORY include/GPlatform/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/GPlatform)
