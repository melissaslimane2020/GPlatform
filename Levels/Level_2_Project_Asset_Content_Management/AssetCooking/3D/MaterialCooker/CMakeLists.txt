add_library(GPlatformMaterialCookerObjects OBJECT
    src/MaterialCooker.cpp
)
gplatform_configure_runtime_object(GPlatformMaterialCookerObjects)
target_include_directories(GPlatformMaterialCookerObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/include"
)
find_package(nlohmann_json CONFIG REQUIRED)
target_link_libraries(GPlatformMaterialCookerObjects PRIVATE nlohmann_json::nlohmann_json)
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformMaterialCookerObjects>)
target_include_directories(GPlatformRuntime PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
