add_library(GPlatformVideoComposition STATIC
    src/Timeline/TimelineVideoCompositionRuntime.cpp
)
add_library(GPlatform::VideoComposition ALIAS GPlatformVideoComposition)
set_target_properties(GPlatformVideoComposition PROPERTIES EXPORT_NAME VideoComposition)
target_include_directories(GPlatformVideoComposition
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/CoreEngineRuntime/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/KeyframesAndTemporalAutomation/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorGrading/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorCorrection/include>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)
target_compile_features(GPlatformVideoComposition PUBLIC cxx_std_20)
target_link_libraries(GPlatformVideoComposition PUBLIC GPlatformMediaFoundationDecoder)
install(TARGETS GPlatformVideoComposition EXPORT GPlatformRuntimeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
