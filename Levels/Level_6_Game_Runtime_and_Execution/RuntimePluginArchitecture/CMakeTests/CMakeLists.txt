# Test targets owned by Level_6_Game_Runtime_and_Execution / RuntimePluginArchitecture; included only by the repository test configuration.

    add_library(GPlatformTestRuntimePlugin MODULE ${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/tests/RuntimePluginTestPlugin.cpp)
    target_include_directories(GPlatformTestRuntimePlugin PRIVATE
         "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/tests"
         "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/include"
         "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/StandaloneEngine/include")
    target_compile_definitions(GPlatformTestRuntimePlugin PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTestRuntimePlugin PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)

    add_executable(GPlatformRuntimePluginTests ${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/tests/RuntimePluginTests.cpp)
    target_include_directories(GPlatformRuntimePluginTests PRIVATE
         "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/tests"
         "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/include"
         "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/StandaloneEngine/include")
    target_compile_definitions(GPlatformRuntimePluginTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformRuntimePluginTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformRuntimePluginTests PRIVATE GPlatformRuntime)
    add_dependencies(GPlatformRuntimePluginTests GPlatformTestRuntimePlugin)
    add_test(NAME GPlatform.RuntimePlugins COMMAND GPlatformRuntimePluginTests "$<TARGET_FILE:GPlatformTestRuntimePlugin>")
