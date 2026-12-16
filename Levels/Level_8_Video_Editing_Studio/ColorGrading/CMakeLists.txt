add_library(GPlatformColorGrading STATIC
    src/ColorGrading.cpp
)
target_include_directories(GPlatformColorGrading
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_features(GPlatformColorGrading PUBLIC cxx_std_20)
target_link_libraries(GPlatformColorGrading PUBLIC GPlatformColorCorrection)
