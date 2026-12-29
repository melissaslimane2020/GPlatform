# AssetImportPipeline owns import/CIR implementation and its third-party compile contract.
find_package(assimp CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
add_library(GPlatformAssetImportPipelineObjects OBJECT
    src/AssetPipeline.cpp
    src/CIR.cpp
    src/CIRBinarySerializer.cpp
    src/CIRImportService.cpp
    src/AssetImportFileWatcher.cpp
    src/ImporterRegistry.cpp
    src/ContentAddressedStore.cpp
    src/DependencyAwareArtifactStore.cpp
    src/ImageDecoder.cpp
    src/ImportSession.cpp
    src/SecureAssetPathResolver.cpp
)
gplatform_configure_runtime_object(GPlatformAssetImportPipelineObjects)
target_include_directories(GPlatformAssetImportPipelineObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/CoreEngineRuntime/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_4_3D_Content_Creation_and_Editing/MeshSerialization/include"
    "${GPLATFORM_STB_IMAGE_INCLUDE_DIR}"
)
target_compile_definitions(GPlatformAssetImportPipelineObjects PRIVATE GPLATFORM_HAS_ASSIMP=1)
if(TARGET assimp::assimp)
    target_link_libraries(GPlatformAssetImportPipelineObjects PRIVATE assimp::assimp nlohmann_json::nlohmann_json)
elseif(TARGET assimp)
    target_link_libraries(GPlatformAssetImportPipelineObjects PRIVATE assimp nlohmann_json::nlohmann_json)
else()
    message(FATAL_ERROR "Assimp was found but exported neither assimp::assimp nor assimp target.")
endif()
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformAssetImportPipelineObjects>)

if(GPLATFORM_BUILD_TESTS AND WIN32)
 add_executable(GPlatformAssetImportFileWatcherTests tests/AssetImportFileWatcherTests.cpp src/AssetImportFileWatcher.cpp)
 target_compile_features(GPlatformAssetImportFileWatcherTests PRIVATE cxx_std_20)
 target_include_directories(GPlatformAssetImportFileWatcherTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
 if(MSVC)
  target_compile_options(GPlatformAssetImportFileWatcherTests PRIVATE /UNDEBUG)
 else()
  target_compile_options(GPlatformAssetImportFileWatcherTests PRIVATE -UNDEBUG)
 endif()
 add_test(NAME asset_import_file_watcher_lifecycle COMMAND GPlatformAssetImportFileWatcherTests)
endif()
