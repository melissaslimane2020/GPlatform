add_library(GPlatformSkeletonCookerObjects OBJECT
    src/SkeletonCooker.cpp
)
gplatform_configure_runtime_object(GPlatformSkeletonCookerObjects)
target_include_directories(GPlatformSkeletonCookerObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/include"
)
find_package(nlohmann_json CONFIG REQUIRED)
target_link_libraries(GPlatformSkeletonCookerObjects PRIVATE nlohmann_json::nlohmann_json)
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformSkeletonCookerObjects>)
target_include_directories(GPlatformRuntime PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform")

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/schema/gplatform-skeleton-artifact.v1.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/GPlatform/SkeletonCooking/schema")
