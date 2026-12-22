add_library(GPlatformLODCookerObjects OBJECT
    src/LODCooker.cpp
)
gplatform_configure_runtime_object(GPlatformLODCookerObjects)
target_include_directories(GPlatformLODCookerObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/include"
)
find_package(nlohmann_json CONFIG REQUIRED)
target_link_libraries(GPlatformLODCookerObjects PRIVATE nlohmann_json::nlohmann_json)
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformLODCookerObjects>)
target_include_directories(GPlatformRuntime PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/schema/gplatform-lod-artifact.v1.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/GPlatform/LODCooking/schema")
