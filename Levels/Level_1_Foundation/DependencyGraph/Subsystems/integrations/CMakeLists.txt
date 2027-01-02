add_library(GPlatformSubsystemAdapters STATIC
    RuntimeSubsystemAdapter.cpp PlayerSubsystemAdapter.cpp CookerSubsystemAdapter.cpp SceneSubsystemAdapter.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/integrations/DependencyGraph/PluginSubsystemAdapter.cpp
    MemoryResources/ResourceSubsystemAdapter.cpp RendererSubsystemAdapter.cpp PlatformSubsystemAdapter.cpp
    ${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Integrations/Foundation/AudioSubsystemAdapter.cpp
)
target_link_libraries(GPlatformSubsystemAdapters PUBLIC GPlatform::Subsystems GPlatform::Level1::DependencyGraph GPlatformRuntime GPlatformPlayerHost GPlatformAudio GPlatformLevel1MemoryResources GPlatformD3D11RuntimeRenderer)
target_include_directories(GPlatformSubsystemAdapters PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/MemoryResources
    ${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/MemoryResources/include
    ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/include
    ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include
    ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SystemScheduler/include
    ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include
    ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/include
    ${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/RuntimeRenderer/include
    ${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/include
    ${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/integrations/DependencyGraph
    ${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Integrations/Foundation
    ${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/include
    ${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include
)
target_compile_features(GPlatformSubsystemAdapters PUBLIC cxx_std_20)
if(MSVC)
 target_compile_options(GPlatformSubsystemAdapters PRIVATE /W4 /permissive- /Zc:__cplusplus)
else()
 target_compile_options(GPlatformSubsystemAdapters PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(GPLATFORM_BUILD_TESTS)
 add_executable(GPlatformSubsystemAdaptersTests tests/SubsystemAdaptersTests.cpp)
 target_link_libraries(GPlatformSubsystemAdaptersTests PRIVATE GPlatformSubsystemAdapters)
 target_include_directories(GPlatformSubsystemAdaptersTests PRIVATE "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/include")
 if(MSVC)
  target_compile_options(GPlatformSubsystemAdaptersTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
 else()
  target_compile_options(GPlatformSubsystemAdaptersTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
 endif()
 add_test(NAME GPlatform.SubsystemAdapters COMMAND GPlatformSubsystemAdaptersTests)
 set_tests_properties(GPlatform.SubsystemAdapters PROPERTIES LABELS "subsystems;adapters;integration" TIMEOUT 60)
 # Compile the Level 7 integration test here instead of adding its external
 # source directory as a subdirectory. This avoids reusing another source
 # directory's binary directory while keeping the target output at this
 # directory depth, so MSBuild receives the correct relative library paths.
 add_executable(GPlatformAudioSubsystemIntegrationTests
     "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Integrations/tests/Integration/AudioSubsystemAdapterIntegrationTests.cpp")
 target_link_libraries(GPlatformAudioSubsystemIntegrationTests PRIVATE GPlatformSubsystemAdapters)
 target_compile_features(GPlatformAudioSubsystemIntegrationTests PRIVATE cxx_std_20)
 if(MSVC)
     target_compile_options(GPlatformAudioSubsystemIntegrationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /UNDEBUG)
 else()
     target_compile_options(GPlatformAudioSubsystemIntegrationTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
 endif()
 add_test(NAME GPlatform.AudioSubsystemAdapter.Integration
     COMMAND GPlatformAudioSubsystemIntegrationTests)
 set_tests_properties(GPlatform.AudioSubsystemAdapter.Integration PROPERTIES
     LABELS "audio;integrations;dependency-graph;integration" TIMEOUT 60)
endif()
