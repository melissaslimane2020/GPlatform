# ProjectManagement owns project manifests, document persistence and recovery.
add_library(GPlatformProjectManagementObjects OBJECT
    src/Project/ProjectManifest.cpp
    src/Project/ProjectManager.cpp
    src/Project/ProjectDocument.cpp
    src/Project/ProjectFileTransactionStore.cpp
    src/Project/ProjectRecoveryService.cpp
)
gplatform_configure_runtime_object(GPlatformProjectManagementObjects)
target_include_directories(GPlatformProjectManagementObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/CoreEngineRuntime/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include"
    "${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/Hierarchy/include"
)
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformProjectManagementObjects>)
