add_library(GPlatformRenderQuality STATIC src/RenderQuality.cpp)
target_include_directories(GPlatformRenderQuality PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(GPlatformRenderQuality PUBLIC cxx_std_20)
if(MSVC)
 target_compile_options(GPlatformRenderQuality PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
 if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
  target_compile_options(GPlatformRenderQuality PRIVATE /WX)
 endif()
else()
 target_compile_options(GPlatformRenderQuality PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(GPLATFORM_BUILD_TESTS)
 add_executable(GPlatformRenderQualityTests tests/RenderQualityTests.cpp)
 target_link_libraries(GPlatformRenderQualityTests PRIVATE GPlatformRenderQuality)
 if(MSVC)
  target_compile_options(GPlatformRenderQualityTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
 else()
  target_compile_options(GPlatformRenderQualityTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
 endif()
 add_test(NAME GPlatform.RenderQuality COMMAND GPlatformRenderQualityTests)
 add_executable(GPlatformVisualRegressionTests
  Tests/VisualRegressionTests.cpp
 )
 target_compile_features(GPlatformVisualRegressionTests PRIVATE cxx_std_20)
 target_link_libraries(GPlatformVisualRegressionTests PRIVATE GPlatformRenderQuality)
 target_compile_definitions(GPlatformVisualRegressionTests PRIVATE
  GPLATFORM_VISUAL_REGRESSION_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Tests/Fixtures"
  GPLATFORM_VISUAL_REGRESSION_ARTIFACT_DIR="${CMAKE_CURRENT_BINARY_DIR}/VisualRegressionArtifacts"
 )
 if(MSVC)
  target_compile_options(GPlatformVisualRegressionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
 else()
  target_compile_options(GPlatformVisualRegressionTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
 endif()
 add_test(NAME GPlatform.RenderQuality.VisualRegression
  COMMAND GPlatformVisualRegressionTests
   --artifact-dir "${CMAKE_CURRENT_BINARY_DIR}/VisualRegressionArtifacts"
 )
 set_tests_properties(GPlatform.RenderQuality.VisualRegression PROPERTIES
  LABELS "renderer;visual-regression;pixel-diff;materials;lighting;shadows;transparency;depth"
  TIMEOUT 30
 )
 set_tests_properties(GPlatform.RenderQuality PROPERTIES LABELS "renderer;hdr;lighting;shadows;post-processing;image-quality" TIMEOUT 30)
endif()
