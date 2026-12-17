add_library(GPlatformSubsystemAdapters STATIC RuntimeSubsystemAdapter.cpp PlayerSubsystemAdapter.cpp CookerSubsystemAdapter.cpp SceneSubsystemAdapter.cpp ${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/integrations/DependencyGraph/PluginSubsystemAdapter.cpp ResourceSubsystemAdapter.cpp RendererSubsystemAdapter.cpp AudioSubsystemAdapter.cpp PlatformSubsystemAdapter.cpp)
target_link_libraries(GPlatformSubsystemAdapters PUBLIC GPlatform::Subsystems GPlatformRuntime GPlatformPlayerHost)
target_include_directories(GPlatformSubsystemAdapters PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(GPlatformSubsystemAdapters PUBLIC cxx_std_20)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformSubsystemAdaptersTests tests/SubsystemAdaptersTests.cpp)
    target_link_libraries(GPlatformSubsystemAdaptersTests PRIVATE GPlatformSubsystemAdapters)
    target_include_directories(GPlatformSubsystemAdaptersTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/include"
    )
    target_compile_options(GPlatformSubsystemAdaptersTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.SubsystemAdapters COMMAND GPlatformSubsystemAdaptersTests)
    set_tests_properties(GPlatform.SubsystemAdapters PROPERTIES LABELS "subsystems;adapters;integration" TIMEOUT 60)
endif()
