add_library(GPlatformVideoComposition STATIC
    src/Timeline/TimelineVideoCompositionRuntime.cpp
)
target_include_directories(GPlatformVideoComposition
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include"
        "${PROJECT_SOURCE_DIR}/include"
)
target_compile_features(GPlatformVideoComposition PUBLIC cxx_std_20)
