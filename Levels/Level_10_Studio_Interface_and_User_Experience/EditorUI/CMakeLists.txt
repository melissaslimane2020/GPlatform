add_library(GPlatformEditorUI STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/CreatorStudioWindow.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ConfigurationEditorAdapter.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/EditorPanels.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/GraphExplorerPanel.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/AndroidExportProcessBridge.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/AndroidPerformanceWindow.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/AndroidShaderCompilerWindow.cpp"
)

target_compile_features(GPlatformEditorUI PUBLIC cxx_std_20)

target_include_directories(GPlatformEditorUI
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Workstation/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_9_Screen_Recording_and_Content_Creation/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_4_3D_Content_Creation_and_Editing/GeometryUndoRedo/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_4_3D_Content_Creation_and_Editing/MeshOperations/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
)

target_compile_definitions(GPlatformEditorUI PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)

target_link_libraries(GPlatformEditorUI
    PUBLIC
        GPlatformRuntime
        GPlatform::LocalizationEditor
        GPlatformCommandScheduling
        GPlatformThemeSystem
        GPlatformThemeDesigner
        GPlatformThemeProfilesRepository
        GPlatform::Configuration
        GPlatform::Subsystems
        GPlatform::Level1::DependencyGraph
        GPlatform::MeshOperations
    PRIVATE comctl32 comdlg32 user32 gdi32 ole32 shell32
)

if(MSVC)
    target_compile_options(GPlatformEditorUI PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformAndroidExportProcessBridgeTests
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/AndroidExportProcessBridgeTests.cpp")
    target_link_libraries(GPlatformAndroidExportProcessBridgeTests PRIVATE GPlatformEditorUI)
    target_compile_features(GPlatformAndroidExportProcessBridgeTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformAndroidExportProcessBridgeTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    endif()
    add_test(NAME GPlatform.AndroidExportProcessBridge COMMAND GPlatformAndroidExportProcessBridgeTests)
    set_tests_properties(GPlatform.AndroidExportProcessBridge PROPERTIES LABELS "editor;android;export;process")
    add_executable(GPlatformConfigurationEditorAdapterTests
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/ConfigurationEditorAdapterTests.cpp")
    target_link_libraries(GPlatformConfigurationEditorAdapterTests PRIVATE GPlatformEditorUI GPlatform::Configuration)
    target_compile_features(GPlatformConfigurationEditorAdapterTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformConfigurationEditorAdapterTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    endif()
    add_test(NAME GPlatform.ConfigurationEditorAdapter COMMAND GPlatformConfigurationEditorAdapterTests)
    set_tests_properties(GPlatform.ConfigurationEditorAdapter PROPERTIES LABELS "editor;configuration;integration")

    add_executable(GPlatformEditorEditIsolationTests
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/EditorEditIsolationTests.cpp")
    target_include_directories(GPlatformEditorEditIsolationTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include")
    target_link_libraries(GPlatformEditorEditIsolationTests PRIVATE GPlatformEditorUI)
    target_compile_features(GPlatformEditorEditIsolationTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformEditorEditIsolationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    endif()
    add_test(NAME GPlatform.EditorEditIsolation COMMAND GPlatformEditorEditIsolationTests)
    set_tests_properties(GPlatform.EditorEditIsolation PROPERTIES LABELS "editor;scene;integration")

    add_executable(GPlatformEditTransactionTests
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/EditTransactionTests.cpp")
    target_link_libraries(GPlatformEditTransactionTests PRIVATE GPlatformEditorUI)
    target_compile_features(GPlatformEditTransactionTests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(GPlatformEditTransactionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    endif()
    add_test(NAME GPlatform.EditTransactions COMMAND GPlatformEditTransactionTests)
    set_tests_properties(GPlatform.EditTransactions PROPERTIES LABELS "editor;transactions;concurrency")
endif()
