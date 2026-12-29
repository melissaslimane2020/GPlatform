include(GNUInstallDirs)
add_library(GPlatformColorCorrection INTERFACE)
set_target_properties(GPlatformColorCorrection PROPERTIES EXPORT_NAME ColorCorrection)
target_include_directories(GPlatformColorCorrection INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS GPlatformColorCorrection EXPORT GPlatformRuntimeTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
