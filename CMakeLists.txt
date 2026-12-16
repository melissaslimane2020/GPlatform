cmake_minimum_required(VERSION 3.25)

# Enable modern MSVC runtime selection before the first project() call.
cmake_policy(SET CMP0091 NEW)

project(GPlatform VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GPLATFORM_AUDIO_ONLY_BUILD "Configure only the platform-independent GPlatform audio library" OFF)
option(GPLATFORM_AUDIO_BUILD_TESTS "Build standalone, device-independent audio tests" OFF)
option(GPLATFORM_BUILD_TESTS "Build GPlatform core and Level 1 foundation tests" OFF)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "GPlatform requires a 64-bit (x64/arm64) toolchain.")
endif()

# Audio is deliberately buildable without the Windows editor, renderer, or runtime.
# This mode is suitable for independent desktop/mobile toolchain builds.
if(GPLATFORM_AUDIO_ONLY_BUILD)
    add_subdirectory(Levels/Level_7_Audio_Engine_and_Audio_Workstation)
    install(TARGETS GPlatformAudio ARCHIVE DESTINATION lib)
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include/GPlatform/Audio/"
        DESTINATION include/GPlatform/Audio)
    install(FILES
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/include/GPlatform/Audio/AudioEngine.hpp"
        "${PROJECT_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include/GPlatform/Audio/FixedMemoryPool.hpp"
        DESTINATION include/GPlatform/Audio)
    return()
endif()

if(NOT WIN32)
    message(FATAL_ERROR "The GPlatform editor/player application currently requires Windows 10/11 x64. Use -DGPLATFORM_AUDIO_ONLY_BUILD=ON to build the cross-platform audio library independently.")
endif()

# System 43 public Direct3D 11 headers live exclusively in the Level 5 module.
include_directories("${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/include")
include_directories("${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Direct3D11RenderCore/include")
include_directories("${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Viewport3D/include")
include_directories("${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/include")
include_directories("${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/KeyframesAndTemporalAutomation/include")
include_directories("${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorCorrection/include")
include_directories("${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorGrading/include")

# Keep every engine, tool, and test target on the same CRT as static vcpkg libraries.
if(MSVC)
    set(GPLATFORM_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    set(CMAKE_MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
endif()

option(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(GPLATFORM_BUILD_STRESS_TESTS "Build opt-in runtime stress and lifecycle tests" OFF)
set(GPLATFORM_SANITIZER "NONE" CACHE STRING "Sanitizer profile: NONE or ADDRESS")
set_property(CACHE GPLATFORM_SANITIZER PROPERTY STRINGS NONE ADDRESS)
string(TOUPPER "${GPLATFORM_SANITIZER}" GPLATFORM_SANITIZER)

if(NOT GPLATFORM_SANITIZER STREQUAL "NONE" AND NOT GPLATFORM_SANITIZER STREQUAL "ADDRESS")
    message(FATAL_ERROR "Unsupported GPLATFORM_SANITIZER='${GPLATFORM_SANITIZER}'. Supported values: NONE, ADDRESS.")
endif()

if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
    if(NOT MSVC)
        message(FATAL_ERROR "The ADDRESS profile currently requires the supported MSVC toolchain.")
    endif()
    # MSVC AddressSanitizer requires the dynamic CRT; the default build remains /MT.
    set(GPLATFORM_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    set(CMAKE_MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
endif()

# The audio library is a first-class target, not a private source file of Runtime.
add_subdirectory(Levels/Level_7_Audio_Engine_and_Audio_Workstation)
add_subdirectory(Levels/Level_8_Video_Editing_Studio/AudioVideoSynchronization)
add_subdirectory(Levels/Level_1_Foundation/EventBus)

# Foundation owns the diagnostics target before Runtime consumes it.
add_subdirectory(Levels/Level_1_Foundation/MemoryResources)
add_subdirectory(Levels/Level_1_Foundation)
if(GPLATFORM_BUILD_TESTS)
    enable_testing()
endif()
add_subdirectory(Levels/Level_8_Video_Editing_Studio/KeyframesAndTemporalAutomation)
add_subdirectory(Levels/Level_3_3D_World_and_Scenes/TransactionalSceneSave)
add_subdirectory(Levels/Level_4_3D_Content_Creation_and_Editing/MeshEditing)
add_subdirectory(Levels/Level_4_3D_Content_Creation_and_Editing/MeshSerialization)
add_subdirectory(Levels/Level_4_3D_Content_Creation_and_Editing/MeshOperations)
add_subdirectory(Levels/Level_4_3D_Content_Creation_and_Editing/GeometryUndoRedo)
add_subdirectory(Levels/Level_8_Video_Editing_Studio/ColorCorrection)
add_subdirectory(Levels/Level_8_Video_Editing_Studio/ColorGrading)
add_subdirectory(Levels/Level_9_Screen_Recording_and_Content_Creation)
add_subdirectory(src)
target_link_libraries(GPlatformRuntime PUBLIC GPlatformColorCorrection GPlatformColorGrading GPlatformAudioVideoSynchronization)
add_subdirectory(Levels/Level_6_Game_Runtime_and_Execution/RuntimeSystemScheduler)
add_subdirectory(Levels/Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization)
add_subdirectory(Levels/Level_3_3D_World_and_Scenes/WorldStreaming)
add_subdirectory(Levels/Level_3_3D_World_and_Scenes/WorldStateSynchronization)

# Make the shipped environment profiles available from the build/portable working directory.
file(COPY "${PROJECT_SOURCE_DIR}/Config/Profiles" DESTINATION "${PROJECT_BINARY_DIR}/Config")

if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
    foreach(target IN ITEMS GPlatformAudio GPlatformJobSystem GPlatformLevel1EventBus GPlatformCoreEngineRuntime GPlatformDiagnostics GPlatformRuntime GPlatformD3D11RenderCore GPlatformModelRendering GPlatformD3D11RuntimeRenderer GPlatform GPlatformPlayer GPlatformCooker)
        if(TARGET ${target})
            target_compile_options(${target} PRIVATE /fsanitize=address)
            get_target_property(target_type ${target} TYPE)
            if(target_type STREQUAL "EXECUTABLE")
                target_link_options(${target} PRIVATE /fsanitize=address)
            endif()
        endif()
    endforeach()
endif()

option(GPLATFORM_BUILD_TESTS "Build GPlatform core tests" OFF)

if(GPLATFORM_BUILD_TESTS)
    enable_testing()

    add_executable(GPlatformSubsystemDependencyTests
        Levels/Level_1_Foundation/DependencyGraph/tests/SubsystemDependencyGraphTests.cpp
    )
    target_include_directories(GPlatformSubsystemDependencyTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformSubsystemDependencyTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.SubsystemDependencies COMMAND GPlatformSubsystemDependencyTests)

    add_executable(GPlatformCommandDependencyGraphTests
        tests/Core/CommandDependencyGraphTests.cpp
    )
    target_include_directories(GPlatformCommandDependencyGraphTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformCommandDependencyGraphTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.CommandDependencyGraph COMMAND GPlatformCommandDependencyGraphTests)

    add_executable(GPlatformCommandSchedulingTests
        tests/Core/CommandSchedulingTests.cpp
        src/Scene/SceneCommandProcessor.cpp
    )
    target_include_directories(GPlatformCommandSchedulingTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformCommandSchedulingTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(GPlatformCommandSchedulingTests PRIVATE GPlatformRuntime)
    target_compile_options(GPlatformCommandSchedulingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.CommandScheduling COMMAND GPlatformCommandSchedulingTests)

    add_executable(GPlatformStateMachineTests tests/Core/StateMachineTests.cpp)
    target_include_directories(GPlatformStateMachineTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformStateMachineTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.RuntimeStateMachine COMMAND GPlatformStateMachineTests)

    add_executable(GPlatformCoreTests
        Levels/Level_1_Foundation/JobSystem/Tests/Integration/JobSystemTests.cpp
    )
    target_include_directories(GPlatformCoreTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_link_libraries(GPlatformCoreTests PRIVATE GPlatformJobSystem)
    target_compile_options(GPlatformCoreTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    add_test(NAME GPlatform.JobSystem COMMAND GPlatformCoreTests)

    add_executable(GPlatformJobSynchronizationTests
        Levels/Level_1_Foundation/JobSystem/Tests/Concurrency/JobSynchronizationTests.cpp
    )
    target_include_directories(GPlatformJobSynchronizationTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformJobSynchronizationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformJobSynchronizationTests PRIVATE GPlatformJobSystem)
    add_test(NAME GPlatform.JobSynchronization COMMAND GPlatformJobSynchronizationTests)

    add_executable(GPlatformJobContinuationTests
        Levels/Level_1_Foundation/JobSystem/Tests/Unit/JobContinuationTests.cpp
    )
    target_include_directories(GPlatformJobContinuationTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformJobContinuationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformJobContinuationTests PRIVATE GPlatformJobSystem)
    add_test(NAME GPlatform.JobContinuation COMMAND GPlatformJobContinuationTests)

    add_executable(GPlatformConfigurationSecurityTests
        tests/Core/ConfigurationSecurityTests.cpp
    )
    target_include_directories(GPlatformConfigurationSecurityTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformConfigurationSecurityTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformConfigurationSecurityTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformConfigurationSecurityTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.ConfigurationSecurity COMMAND GPlatformConfigurationSecurityTests)

    add_executable(GPlatformConfigurationValidationTests
        tests/Core/ConfigurationValidationTests.cpp
    )
    target_include_directories(GPlatformConfigurationValidationTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformConfigurationValidationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformConfigurationValidationTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.ConfigurationValidation COMMAND GPlatformConfigurationValidationTests)

    add_executable(GPlatformConfigurationProfilesTests
        tests/Core/ConfigurationProfilesTests.cpp
    )
    target_include_directories(GPlatformConfigurationProfilesTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformConfigurationProfilesTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformConfigurationProfilesTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.ConfigurationProfiles COMMAND GPlatformConfigurationProfilesTests)

    add_executable(GPlatformConfigurationLayerStackTests
        tests/Core/ConfigurationLayerStackTests.cpp
    )
    target_include_directories(GPlatformConfigurationLayerStackTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformConfigurationLayerStackTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformConfigurationLayerStackTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.ConfigurationLayerStack COMMAND GPlatformConfigurationLayerStackTests)

    add_executable(GPlatformAtomicConfigurationPersistenceTests
        tests/Core/AtomicConfigurationPersistenceTests.cpp
    )
    target_include_directories(GPlatformAtomicConfigurationPersistenceTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformAtomicConfigurationPersistenceTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformAtomicConfigurationPersistenceTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformAtomicConfigurationPersistenceTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.AtomicConfigurationPersistence COMMAND GPlatformAtomicConfigurationPersistenceTests)

    add_executable(GPlatformConfigurationTestingFrameworkTests
        tests/Core/ConfigurationTestingFrameworkTests.cpp
    )
    target_include_directories(GPlatformConfigurationTestingFrameworkTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformConfigurationTestingFrameworkTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformConfigurationTestingFrameworkTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformConfigurationTestingFrameworkTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.ConfigurationTestingFramework COMMAND GPlatformConfigurationTestingFrameworkTests)

    add_executable(GPlatformEntityRelationshipTests
        Levels/Level_3_3D_World_and_Scenes/EntityRelationshipManager/tests/EntityRelationshipManagerTests.cpp
    )
    target_include_directories(GPlatformEntityRelationshipTests PRIVATE
        "${PROJECT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/EntityRelationshipManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
    )
    target_compile_options(GPlatformEntityRelationshipTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformEntityRelationshipTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.EntityRelationships COMMAND GPlatformEntityRelationshipTests)

    add_subdirectory(Levels/Level_3_3D_World_and_Scenes/SceneWorldTransition)

    add_executable(GPlatformWorldHierarchyTests
        Levels/Level_10_Studio_Interface_and_User_Experience/Hierarchy/tests/WorldHierarchyManagerTests.cpp
    )
    target_include_directories(GPlatformWorldHierarchyTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformWorldHierarchyTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldHierarchyTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.WorldHierarchy COMMAND GPlatformWorldHierarchyTests)

    add_executable(GPlatformTransformSystemTests
        Levels/Level_3_3D_World_and_Scenes/TransformSystem/src/TransformSystem.cpp
        Levels/Level_3_3D_World_and_Scenes/TransformSystem/tests/TransformSystemTests.cpp
    )
    target_include_directories(GPlatformTransformSystemTests PRIVATE
        "${PROJECT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
    )
    target_compile_options(GPlatformTransformSystemTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTransformSystemTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.TransformSystem COMMAND GPlatformTransformSystemTests)

    add_executable(GPlatformSceneInstancingTests
        Levels/Level_3_3D_World_and_Scenes/SceneInstancing/tests/SceneInstancingSystemTests.cpp
    )
    target_include_directories(GPlatformSceneInstancingTests PRIVATE
        "${PROJECT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneInstancing/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/Hierarchy/include"
    )
    target_compile_options(GPlatformSceneInstancingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformSceneInstancingTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.SceneInstancing COMMAND GPlatformSceneInstancingTests)
    set_tests_properties(GPlatform.SceneInstancing PROPERTIES LABELS "scene;instancing;integration" TIMEOUT 60)

    add_executable(GPlatformWorldResourceOwnershipTests
        Levels/Level_1_Foundation/MemoryResources/Tests/Integration/WorldResourceOwnershipTests.cpp
    )
    target_include_directories(GPlatformWorldResourceOwnershipTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformWorldResourceOwnershipTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldResourceOwnershipTests PRIVATE GPlatformRuntime GPlatformLevel1MemoryResources)
    add_test(NAME GPlatform.WorldResourceOwnership COMMAND GPlatformWorldResourceOwnershipTests)
    set_tests_properties(GPlatform.WorldResourceOwnership PROPERTIES LABELS "world;resources;lifecycle" TIMEOUT 60)

    add_executable(GPlatformUnknownComponentPreservationTests
        Levels/Level_3_3D_World_and_Scenes/ECSWorld/tests/UnknownComponentPreservationTests.cpp
    )
    target_include_directories(GPlatformUnknownComponentPreservationTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformUnknownComponentPreservationTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformUnknownComponentPreservationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformUnknownComponentPreservationTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.UnknownComponentPreservation COMMAND GPlatformUnknownComponentPreservationTests)
    set_tests_properties(GPlatform.UnknownComponentPreservation PROPERTIES LABELS "scene;serialization;compatibility" TIMEOUT 60)

    add_executable(GPlatformComponentReflectionTests
        Levels/Level_3_3D_World_and_Scenes/ECSWorld/tests/ComponentReflectionTests.cpp
    )
    target_include_directories(GPlatformComponentReflectionTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformComponentReflectionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformComponentReflectionTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.ComponentReflection COMMAND GPlatformComponentReflectionTests)

    add_executable(GPlatformCoreSystemsTests
        tests/Core/CoreSystemsTests.cpp
        src/Scene/SceneManager.cpp
    )
    target_include_directories(GPlatformCoreSystemsTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformCoreSystemsTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformCoreSystemsTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    target_link_libraries(GPlatformCoreSystemsTests PRIVATE GPlatformRuntime ole32 windowscodecs)
    add_test(NAME GPlatform.CoreSystems COMMAND GPlatformCoreSystemsTests)

    add_executable(GPlatformRuntimeSystemsTests tests/Core/RuntimeSystemsTests.cpp)
    target_include_directories(GPlatformRuntimeSystemsTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformRuntimeSystemsTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformRuntimeSystemsTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    target_link_libraries(GPlatformRuntimeSystemsTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.RuntimeSystems COMMAND GPlatformRuntimeSystemsTests)

    add_executable(GPlatformAsyncLoggerTests
        Levels/Level_1_Foundation/LoggingDiagnostics/tests/Engine/AsyncLoggerTests.cpp
        src/Core/Logger.cpp
    )
    target_include_directories(GPlatformAsyncLoggerTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformAsyncLoggerTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformAsyncLoggerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.AsyncLogger COMMAND GPlatformAsyncLoggerTests)
    set_tests_properties(GPlatform.AsyncLogger PROPERTIES TIMEOUT 60)




    add_executable(GPlatformTracingTests
        Levels/Level_1_Foundation/TracingProfiling/tests/TracingTests.cpp
        src/Core/Logger.cpp
    )
    target_include_directories(GPlatformTracingTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformTracingTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTracingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.Tracing COMMAND GPlatformTracingTests)
    set_tests_properties(GPlatform.Tracing PROPERTIES TIMEOUT 60)

    add_executable(GPlatformFrameExecutionPipelineTests
        tests/Core/FrameExecutionPipelineTests.cpp
    )
    target_include_directories(GPlatformFrameExecutionPipelineTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformFrameExecutionPipelineTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformFrameExecutionPipelineTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformFrameExecutionPipelineTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.FrameExecutionPipeline COMMAND GPlatformFrameExecutionPipelineTests)

    add_executable(GPlatformRuntimeDiagnosticsTests Levels/Level_1_Foundation/LoggingDiagnostics/tests/Runtime/RuntimeDiagnosticsTests.cpp)
    target_include_directories(GPlatformRuntimeDiagnosticsTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformRuntimeDiagnosticsTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformRuntimeDiagnosticsTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformRuntimeDiagnosticsTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.RuntimeDiagnostics COMMAND GPlatformRuntimeDiagnosticsTests)

    add_library(GPlatformTestRuntimePlugin MODULE Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/tests/RuntimePluginTestPlugin.cpp)
    target_include_directories(GPlatformTestRuntimePlugin PRIVATE
        "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/tests")
    target_compile_definitions(GPlatformTestRuntimePlugin PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTestRuntimePlugin PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)

    add_executable(GPlatformRuntimePluginTests Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/tests/RuntimePluginTests.cpp)
    target_include_directories(GPlatformRuntimePluginTests PRIVATE
        "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/tests")
    target_compile_definitions(GPlatformRuntimePluginTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformRuntimePluginTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformRuntimePluginTests PRIVATE GPlatformRuntime)
    add_dependencies(GPlatformRuntimePluginTests GPlatformTestRuntimePlugin)
    add_test(NAME GPlatform.RuntimePlugins COMMAND GPlatformRuntimePluginTests "$<TARGET_FILE:GPlatformTestRuntimePlugin>")

    add_executable(GPlatformAudioTests Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Integration/AudioTests.cpp)
    target_compile_definitions(GPlatformAudioTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformAudioTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformAudioTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.Audio COMMAND GPlatformAudioTests)

    add_executable(GPlatformAudioSceneTests Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Integration/AudioSceneTests.cpp)
    target_include_directories(GPlatformAudioSceneTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformAudioSceneTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformAudioSceneTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformAudioSceneTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.AudioScene COMMAND GPlatformAudioSceneTests)

    add_executable(GPlatformRuntimeAudioSourceTests Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Integration/RuntimeAudioSourceTests.cpp)
    target_include_directories(GPlatformRuntimeAudioSourceTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformRuntimeAudioSourceTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformRuntimeAudioSourceTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformRuntimeAudioSourceTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.RuntimeAudioSources COMMAND GPlatformRuntimeAudioSourceTests)

    add_executable(GPlatformScenePickingTests tests/Core/ScenePickingTests.cpp)
    target_include_directories(GPlatformScenePickingTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformScenePickingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ScenePicking COMMAND GPlatformScenePickingTests)

    add_executable(GPlatformEditorEditIsolationTests Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/tests/EditorEditIsolationTests.cpp)
    target_include_directories(GPlatformEditorEditIsolationTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformEditorEditIsolationTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformEditorEditIsolationTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformEditorEditIsolationTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.EditorEditIsolation COMMAND GPlatformEditorEditIsolationTests)

    add_executable(GPlatformEditTransactionTests tests/Core/EditTransactionTests.cpp)
    target_include_directories(GPlatformEditTransactionTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformEditTransactionTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.EditTransactions COMMAND GPlatformEditTransactionTests)

    add_executable(GPlatformSceneChangeHistoryTests tests/Core/SceneChangeHistoryTests.cpp)
    target_include_directories(GPlatformSceneChangeHistoryTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformSceneChangeHistoryTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.SceneChangeHistory COMMAND GPlatformSceneChangeHistoryTests)


    add_executable(GPlatformSceneSchemaMigrationTests Levels/Level_3_3D_World_and_Scenes/WorldPersistence/tests/SceneSchemaMigrationTests.cpp)
    target_include_directories(GPlatformSceneSchemaMigrationTests PRIVATE
        "${PROJECT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/include"
    )
    target_compile_options(GPlatformSceneSchemaMigrationTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.SceneSchemaMigration COMMAND GPlatformSceneSchemaMigrationTests)

    add_executable(GPlatformSceneIntegrationStressTests tests/Core/SceneIntegrationStressTests.cpp)
    target_include_directories(GPlatformSceneIntegrationStressTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformSceneIntegrationStressTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformSceneIntegrationStressTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformSceneIntegrationStressTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.SceneIntegrationStress COMMAND GPlatformSceneIntegrationStressTests)
    set_tests_properties(GPlatform.SceneIntegrationStress PROPERTIES LABELS "scene;integration;stress" TIMEOUT 120)

    # End-to-end performance and large-scene round-trip stress coverage.
    add_executable(GPlatformSerializationBenchmarkStressTests tests/Core/SerializationBenchmarkStressTests.cpp)
    target_include_directories(GPlatformSerializationBenchmarkStressTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformSerializationBenchmarkStressTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformSerializationBenchmarkStressTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformSerializationBenchmarkStressTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.SerializationBenchmarkStress COMMAND GPlatformSerializationBenchmarkStressTests)
    set_tests_properties(GPlatform.SerializationBenchmarkStress PROPERTIES LABELS "scene;serialization;benchmark;stress" TIMEOUT 180)

    add_executable(GPlatformSceneProfilerTests Levels/Level_1_Foundation/TracingProfiling/tests/SceneProfilerTests.cpp)
    target_include_directories(GPlatformSceneProfilerTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformSceneProfilerTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformSceneProfilerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformSceneProfilerTests PRIVATE GPlatformRuntime GPlatformLevel1TracingProfiling)
    add_test(NAME GPlatform.SceneProfiler COMMAND GPlatformSceneProfilerTests)
    set_tests_properties(GPlatform.SceneProfiler PROPERTIES LABELS "scene;profiling;diagnostics;integration" TIMEOUT 60)

    add_executable(GPlatformRuntimeApiTests tests/Core/RuntimeApiTests.cpp)
    target_include_directories(GPlatformRuntimeApiTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformRuntimeApiTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformRuntimeApiTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    target_link_libraries(GPlatformRuntimeApiTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.RuntimeApi COMMAND GPlatformRuntimeApiTests)

    add_executable(GPlatformContentBrowserTests Levels/Level_10_Studio_Interface_and_User_Experience/ContentBrowser/tests/ContentBrowserTests.cpp)
    target_include_directories(GPlatformContentBrowserTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformContentBrowserTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformContentBrowserTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformContentBrowserTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.ContentBrowser COMMAND GPlatformContentBrowserTests)

    add_executable(GPlatformProjectPersistenceTests Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/tests/ProjectPersistenceTests.cpp)
    target_include_directories(GPlatformProjectPersistenceTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformProjectPersistenceTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformProjectPersistenceTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformProjectPersistenceTests PRIVATE GPlatformRuntime ole32)
    add_test(NAME GPlatform.ProjectPersistence COMMAND GPlatformProjectPersistenceTests)

    add_executable(GPlatformTimelineEngineTests Levels/Level_8_Video_Editing_Studio/TimelineClips/tests/TimelineEngineTests.cpp)
    target_include_directories(GPlatformTimelineEngineTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformTimelineEngineTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTimelineEngineTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTimelineEngineTests PRIVATE GPlatformRuntime ole32)
    add_test(NAME GPlatform.TimelineEngine COMMAND GPlatformTimelineEngineTests)

    add_executable(GPlatformPlaybackControllerTests Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/tests/PlaybackControllerTests.cpp)
    target_include_directories(GPlatformPlaybackControllerTests PRIVATE "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/include" "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include")
    target_compile_definitions(GPlatformPlaybackControllerTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformPlaybackControllerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformPlaybackControllerTests PRIVATE ole32)
    add_test(NAME GPlatform.PlaybackController COMMAND GPlatformPlaybackControllerTests)

    add_executable(GPlatformMediaFoundationDecoderTests Levels/Level_8_Video_Editing_Studio/MediaFoundationDecoder/tests/MediaFoundationDecoderTests.cpp)
    target_include_directories(GPlatformMediaFoundationDecoderTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformMediaFoundationDecoderTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformMediaFoundationDecoderTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformMediaFoundationDecoderTests PRIVATE GPlatformRuntime ole32 mfplat mfreadwrite mfuuid)
    add_test(NAME GPlatform.MediaFoundationDecoder COMMAND GPlatformMediaFoundationDecoderTests)

    add_executable(GPlatformAudioVideoSynchronizationTests Levels/Level_8_Video_Editing_Studio/AudioVideoSynchronization/tests/AudioVideoSynchronizationTests.cpp)
    target_include_directories(GPlatformAudioVideoSynchronizationTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_link_libraries(GPlatformAudioVideoSynchronizationTests PRIVATE GPlatformAudioVideoSynchronization)
    target_compile_options(GPlatformAudioVideoSynchronizationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.AudioVideoSynchronization COMMAND GPlatformAudioVideoSynchronizationTests)

    add_executable(GPlatformTimelineVideoCompositionTests Levels/Level_8_Video_Editing_Studio/VideoComposition/tests/TimelineVideoCompositionTests.cpp)
    target_include_directories(GPlatformTimelineVideoCompositionTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformTimelineVideoCompositionTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTimelineVideoCompositionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTimelineVideoCompositionTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.TimelineVideoComposition COMMAND GPlatformTimelineVideoCompositionTests)

    add_executable(GPlatformTimelineColorCorrectionTests Levels/Level_8_Video_Editing_Studio/ColorCorrection/tests/TimelineColorCorrectionTests.cpp)
    target_include_directories(GPlatformTimelineColorCorrectionTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformTimelineColorCorrectionTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTimelineColorCorrectionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTimelineColorCorrectionTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.TimelineColorCorrection COMMAND GPlatformTimelineColorCorrectionTests)

    add_executable(GPlatformTimelineColorGradingTests Levels/Level_8_Video_Editing_Studio/ColorGrading/tests/TimelineColorGradingTests.cpp)
    target_include_directories(GPlatformTimelineColorGradingTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformTimelineColorGradingTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTimelineColorGradingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTimelineColorGradingTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.TimelineColorGrading COMMAND GPlatformTimelineColorGradingTests)

    add_executable(GPlatformTimelineOfflineRendererTests Levels/Level_8_Video_Editing_Studio/TimelineOfflineRenderer/tests/TimelineOfflineRendererTests.cpp)
    target_include_directories(GPlatformTimelineOfflineRendererTests PRIVATE "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineOfflineRenderer/include" "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include")
    target_compile_definitions(GPlatformTimelineOfflineRendererTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTimelineOfflineRendererTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTimelineOfflineRendererTests PRIVATE GPlatformRuntime ole32 mfplat mfreadwrite mfuuid)
    add_test(NAME GPlatform.TimelineOfflineRenderer COMMAND GPlatformTimelineOfflineRendererTests)

    add_executable(GPlatformTimelinePlaybackIntegrationTests
        Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/tests/TimelinePlaybackIntegrationTests.cpp
        Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/src/TimelinePlaybackRuntime.cpp
        Levels/Level_5_Rendering_and_3D_Engine/Viewport3D/src/D3D11Viewport.cpp
    )
    target_include_directories(GPlatformTimelinePlaybackIntegrationTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformTimelinePlaybackIntegrationTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTimelinePlaybackIntegrationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTimelinePlaybackIntegrationTests PRIVATE
        GPlatformRuntime GPlatformD3D11RenderCore GPlatformModelRendering
        d3d11 dxgi d3dcompiler windowscodecs ole32 mfplat mfreadwrite mfuuid
    )
    add_test(NAME GPlatform.TimelinePlaybackIntegration COMMAND GPlatformTimelinePlaybackIntegrationTests)
    set_tests_properties(GPlatform.TimelinePlaybackIntegration PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)

    # Full Timeline -> Scheduler/Decoder -> Composition/Mixer -> MP4 encode/readback.
    # Return code 77 is reserved for machines without an available MF H.264/AAC encoder.
    add_executable(GPlatformTimelineExportIntegrationTests
        Levels/Level_8_Video_Editing_Studio/TimelineClips/tests/TimelineExportIntegrationTests.cpp
    )
    target_include_directories(GPlatformTimelineExportIntegrationTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformTimelineExportIntegrationTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTimelineExportIntegrationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTimelineExportIntegrationTests PRIVATE GPlatformRuntime ole32 mfplat mfreadwrite mfuuid)
    add_test(NAME GPlatform.TimelineExportIntegration COMMAND GPlatformTimelineExportIntegrationTests)
    set_tests_properties(GPlatform.TimelineExportIntegration PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    add_executable(GPlatformMediaProcessingTests Levels/Level_2_Project_Asset_Content_Management/AsyncMediaProcessing/tests/MediaProcessingTests.cpp)
    target_include_directories(GPlatformMediaProcessingTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformMediaProcessingTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformMediaProcessingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformMediaProcessingTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.MediaProcessing COMMAND GPlatformMediaProcessingTests)

    add_executable(GPlatformThemeTests
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/tests/ThemeTests.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/Theme.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeDesigner.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeTokens.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeDesignerModel.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeChangeDispatcher.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemePreviewSession.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/WidgetStylingEngine.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/Win32WidgetStylingAdapter.cpp
    )
    target_include_directories(GPlatformThemeTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformThemeTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformThemeTests PRIVATE /W4 /permissive- /Zc:cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformThemeTests PRIVATE comctl32 comdlg32 user32 gdi32)
    add_test(NAME GPlatform.Theme COMMAND GPlatformThemeTests)

    add_executable(GPlatformThemeDesignerTests
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/tests/ThemeDesignerTests.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/Theme.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeDesigner.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeTokens.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeDesignerModel.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeChangeDispatcher.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemePreviewSession.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/WidgetStylingEngine.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/Win32WidgetStylingAdapter.cpp
    )
    target_include_directories(GPlatformThemeDesignerTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformThemeDesignerTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformThemeDesignerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformThemeDesignerTests PRIVATE comctl32 comdlg32 user32 gdi32 ole32)
    add_test(NAME GPlatform.ThemeDesigner COMMAND GPlatformThemeDesignerTests)

    add_executable(GPlatformThemePreviewTests
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/tests/ThemePreviewTests.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/Theme.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeDesigner.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeDesignerModel.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeTokens.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeChangeDispatcher.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemePreviewSession.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/WidgetStylingEngine.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/Win32WidgetStylingAdapter.cpp
    )
    target_include_directories(GPlatformThemePreviewTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformThemePreviewTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformThemePreviewTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformThemePreviewTests PRIVATE comctl32 comdlg32 user32 gdi32 ole32)
    add_test(NAME GPlatform.ThemePreview COMMAND GPlatformThemePreviewTests)

    add_executable(GPlatformThemeProfileTests
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/tests/ThemeProfileTests.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/Theme.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeDesigner.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeTokens.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeProfile.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeRepository.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeDesignerModel.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeChangeDispatcher.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemePreviewSession.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/WidgetStylingEngine.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/Win32WidgetStylingAdapter.cpp
    )
    target_include_directories(GPlatformThemeProfileTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformThemeProfileTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformThemeProfileTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformThemeProfileTests PRIVATE comctl32 comdlg32 user32 gdi32 ole32)
    add_test(NAME GPlatform.ThemeProfiles COMMAND GPlatformThemeProfileTests)

    add_executable(GPlatformWin32WidgetStylingAdapterTests
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/tests/Win32WidgetStylingAdapterTests.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/Win32WidgetStylingAdapter.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/WidgetStylingEngine.cpp
    )
    target_include_directories(GPlatformWin32WidgetStylingAdapterTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformWin32WidgetStylingAdapterTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformWin32WidgetStylingAdapterTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWin32WidgetStylingAdapterTests PRIVATE comctl32 user32 gdi32)
    add_test(NAME GPlatform.Win32WidgetStylingAdapter COMMAND GPlatformWin32WidgetStylingAdapterTests)

    add_executable(GPlatformThemeLayoutTests Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/tests/ThemeLayoutTests.cpp)
    target_include_directories(GPlatformThemeLayoutTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformThemeLayoutTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ThemeLayout COMMAND GPlatformThemeLayoutTests)

    add_executable(GPlatformThemeTokenTests
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/tests/ThemeTokenTests.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ThemeTokens.cpp
    )
    target_include_directories(GPlatformThemeTokenTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformThemeTokenTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformThemeTokenTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.ThemeTokens COMMAND GPlatformThemeTokenTests)

    add_executable(GPlatformWidgetStylingEngineTests
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/tests/WidgetStylingEngineTests.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/WidgetStylingEngine.cpp
        Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/Win32WidgetStylingAdapter.cpp
    )
    target_include_directories(GPlatformWidgetStylingEngineTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformWidgetStylingEngineTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformWidgetStylingEngineTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.WidgetStylingEngine COMMAND GPlatformWidgetStylingEngineTests)

    add_executable(GPlatformSceneCommandParserTests
        tests/Core/SceneCommandParserTests.cpp
        src/Scene/SceneCommandProcessor.cpp
    )
    target_include_directories(GPlatformSceneCommandParserTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformSceneCommandParserTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformSceneCommandParserTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.SceneCommandParser COMMAND GPlatformSceneCommandParserTests)

    add_executable(GPlatformEntityTargetResolutionTests
        Levels/Level_3_3D_World_and_Scenes/ECSWorld/tests/EntityTargetResolutionTests.cpp
        src/Scene/SceneCommandProcessor.cpp
    )
    target_include_directories(GPlatformEntityTargetResolutionTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformEntityTargetResolutionTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformEntityTargetResolutionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformEntityTargetResolutionTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.EntityTargetResolution COMMAND GPlatformEntityTargetResolutionTests)
endif()

if(GPLATFORM_SANITIZER STREQUAL "ADDRESS" AND GPLATFORM_BUILD_TESTS)
    foreach(target IN ITEMS GPlatformCoreTests GPlatformConfigurationValidationTests GPlatformCoreSystemsTests GPlatformRuntimeSystemsTests GPlatformRuntimePluginTests GPlatformTestRuntimePlugin GPlatformAudioTests GPlatformAudioSceneTests GPlatformRuntimeAudioSourceTests GPlatformScenePickingTests GPlatformEditorEditIsolationTests GPlatformEditTransactionTests GPlatformRuntimeApiTests GPlatformContentBrowserTests GPlatformProjectPersistenceTests GPlatformMediaProcessingTests GPlatformTimelineEngineTests GPlatformPlaybackControllerTests GPlatformMediaFoundationDecoderTests GPlatformAudioVideoSynchronizationTests GPlatformTimelinePlaybackIntegrationTests GPlatformTimelineExportIntegrationTests GPlatformConfigurationProfilesTests GPlatformConfigurationLayerStackTests GPlatformAtomicConfigurationPersistenceTests GPlatformConfigurationTestingFrameworkTests GPlatformTimelineOfflineRendererTests GPlatformTimelineColorCorrectionTests GPlatformTimelineColorGradingTests GPlatformThemeTests GPlatformThemeDesignerTests GPlatformThemeProfileTests GPlatformThemeLayoutTests GPlatformThemeTokenTests GPlatformWidgetStylingEngineTests GPlatformWin32WidgetStylingAdapterTests GPlatformSceneCommandParserTests)
        if(TARGET ${target})
            target_compile_options(${target} PRIVATE /fsanitize=address)
            target_link_options(${target} PRIVATE /fsanitize=address)
        endif()
    endforeach()
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformRuntimeFaultRecoveryTests
        tests/Core/RuntimeFaultRecoveryTests.cpp
    )
    target_include_directories(GPlatformRuntimeFaultRecoveryTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformRuntimeFaultRecoveryTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformRuntimeFaultRecoveryTests PRIVATE GPlatformJobSystem)
    add_test(NAME GPlatform.RuntimeFaultRecovery COMMAND GPlatformRuntimeFaultRecoveryTests)
endif()

if(GPLATFORM_BUILD_STRESS_TESTS)
    enable_testing()

    add_executable(GPlatformStressTests
        tests/Core/StressSanitizerTests.cpp
        src/Core/Logger.cpp
        src/Scene/SceneManager.cpp
    )
    target_include_directories(GPlatformStressTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformStressTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformStressTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    target_link_libraries(GPlatformStressTests PRIVATE GPlatformRuntime ole32 psapi)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformStressTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformStressTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.StressSanitizer COMMAND GPlatformStressTests --profile smoke)
    set_tests_properties(GPlatform.StressSanitizer PROPERTIES LABELS "stress;sanitizer-ready" TIMEOUT 180)
 

    add_executable(GPlatformECSStressIntegrationTests
        Levels/Level_3_3D_World_and_Scenes/ECSWorld/tests/ECSStressIntegrationTests.cpp
    )
    target_include_directories(GPlatformECSStressIntegrationTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformECSStressIntegrationTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformECSStressIntegrationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformECSStressIntegrationTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformECSStressIntegrationTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformECSStressIntegrationTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.ECSStressIntegration COMMAND GPlatformECSStressIntegrationTests)
    set_tests_properties(GPlatform.ECSStressIntegration PROPERTIES LABELS "stress;ecs;integration" TIMEOUT 120)
endif()


add_subdirectory(Levels/Level_3_3D_World_and_Scenes/AsyncSceneLoading)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformWorldLifecycleTests
        tests/Core/WorldLifecycleTests.cpp
    )
    target_include_directories(GPlatformWorldLifecycleTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformWorldLifecycleTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformWorldLifecycleTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldLifecycleTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformWorldLifecycleTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformWorldLifecycleTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.WorldLifecycle COMMAND GPlatformWorldLifecycleTests)
endif()


if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformWorldStreamingTests
        Levels/Level_3_3D_World_and_Scenes/WorldStreaming/tests/WorldStreamingSystemTests.cpp
    )
    target_include_directories(GPlatformWorldStreamingTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformWorldStreamingTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformWorldStreamingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldStreamingTests PRIVATE GPlatformRuntime GPlatformWorldStreaming)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformWorldStreamingTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformWorldStreamingTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.WorldStreaming COMMAND GPlatformWorldStreamingTests)
    set_tests_properties(GPlatform.WorldStreaming PROPERTIES LABELS "world;streaming;integration" TIMEOUT 60)
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformMultiWorldManagerTests
        tests/Core/MultiWorldManagerTests.cpp
    )
    target_include_directories(GPlatformMultiWorldManagerTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformMultiWorldManagerTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformMultiWorldManagerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformMultiWorldManagerTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformMultiWorldManagerTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformMultiWorldManagerTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.MultiWorldManager COMMAND GPlatformMultiWorldManagerTests)
    set_tests_properties(GPlatform.MultiWorldManager PROPERTIES LABELS "world;multi-world;integration" TIMEOUT 60)
endif()


if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformDifferentialSceneSnapshotTests
        Levels/Level_3_3D_World_and_Scenes/DifferentialSceneSnapshots/tests/DifferentialSceneSnapshotSystemTests.cpp
    )
    target_include_directories(GPlatformDifferentialSceneSnapshotTests PRIVATE
        "${PROJECT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/Hierarchy/include"
    )
    target_compile_definitions(GPlatformDifferentialSceneSnapshotTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformDifferentialSceneSnapshotTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformDifferentialSceneSnapshotTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformDifferentialSceneSnapshotTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformDifferentialSceneSnapshotTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.DifferentialSceneSnapshots COMMAND GPlatformDifferentialSceneSnapshotTests)
    set_tests_properties(GPlatform.DifferentialSceneSnapshots PROPERTIES
        LABELS "scene;snapshots;differential;integration" TIMEOUT 60)
endif()


if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformWorldPersistenceTests
        Levels/Level_3_3D_World_and_Scenes/WorldPersistence/tests/WorldPersistenceSystemTests.cpp
    )
    target_include_directories(GPlatformWorldPersistenceTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformWorldPersistenceTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformWorldPersistenceTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldPersistenceTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformWorldPersistenceTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformWorldPersistenceTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.WorldPersistence COMMAND GPlatformWorldPersistenceTests)
    set_tests_properties(GPlatform.WorldPersistence PROPERTIES LABELS "world;persistence;integration" TIMEOUT 60)
endif()


if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformWorldStateSynchronizationTests
        Levels/Level_3_3D_World_and_Scenes/WorldStateSynchronization/tests/WorldStateSynchronizationTests.cpp
    )
    target_include_directories(GPlatformWorldStateSynchronizationTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformWorldStateSynchronizationTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformWorldStateSynchronizationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldStateSynchronizationTests PRIVATE GPlatformRuntime GPlatformWorldStateSynchronization)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformWorldStateSynchronizationTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformWorldStateSynchronizationTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.WorldStateSynchronization COMMAND GPlatformWorldStateSynchronizationTests)
    set_tests_properties(GPlatform.WorldStateSynchronization PROPERTIES LABELS "world;synchronization;concurrency" TIMEOUT 60)
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformSceneRecoveryTests
        Levels/Level_3_3D_World_and_Scenes/SceneRecovery/tests/SceneRecoverySystemTests.cpp
    )
    target_include_directories(GPlatformSceneRecoveryTests PRIVATE
        "${PROJECT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneRecovery/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldPersistence/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/Hierarchy/include"
    )
    target_compile_definitions(GPlatformSceneRecoveryTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformSceneRecoveryTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformSceneRecoveryTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformSceneRecoveryTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformSceneRecoveryTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.SceneRecovery COMMAND GPlatformSceneRecoveryTests)
    set_tests_properties(GPlatform.SceneRecovery PROPERTIES LABELS "scene;recovery;backup;validation;integration" TIMEOUT 60)
endif()


if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformWorldIntegrationStressTests
        tests/Core/WorldIntegrationStressTests.cpp
    )
    target_include_directories(GPlatformWorldIntegrationStressTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformWorldIntegrationStressTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformWorldIntegrationStressTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformWorldIntegrationStressTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformWorldIntegrationStressTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformWorldIntegrationStressTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.WorldIntegrationStress COMMAND GPlatformWorldIntegrationStressTests)
    set_tests_properties(GPlatform.WorldIntegrationStress PROPERTIES
        LABELS "world;integration;stress;concurrency" TIMEOUT 180)
endif()


if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformAdditiveSceneLoadingTests
        tests/Core/AdditiveSceneLoadingTests.cpp
    )
    target_include_directories(GPlatformAdditiveSceneLoadingTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformAdditiveSceneLoadingTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformAdditiveSceneLoadingTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformAdditiveSceneLoadingTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformAdditiveSceneLoadingTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformAdditiveSceneLoadingTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.AdditiveSceneLoading COMMAND GPlatformAdditiveSceneLoadingTests)
    set_tests_properties(GPlatform.AdditiveSceneLoading PROPERTIES
        LABELS "scene;additive;async;integration" TIMEOUT 90)
endif()


if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformAsyncSceneSavePipelineTests
        tests/Core/AsyncSceneSavePipelineTests.cpp
    )
    target_include_directories(GPlatformAsyncSceneSavePipelineTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformAsyncSceneSavePipelineTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformAsyncSceneSavePipelineTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformAsyncSceneSavePipelineTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformAsyncSceneSavePipelineTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformAsyncSceneSavePipelineTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.AsyncSceneSavePipeline COMMAND GPlatformAsyncSceneSavePipelineTests)
    set_tests_properties(GPlatform.AsyncSceneSavePipeline PROPERTIES
        LABELS "scene;serialization;async;save;integration" TIMEOUT 90)
endif()


if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformSceneReferenceManagementTests
        Levels/Level_3_3D_World_and_Scenes/SceneReferenceManagement/tests/SceneReferenceManagementTests.cpp
    )
    target_include_directories(GPlatformSceneReferenceManagementTests PRIVATE
        "${PROJECT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneReferenceManagement/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
    )
    target_compile_options(GPlatformSceneReferenceManagementTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformSceneReferenceManagementTests PRIVATE ole32)
    add_test(NAME GPlatform.SceneReferenceManagement COMMAND GPlatformSceneReferenceManagementTests)
endif()


if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformAssetReferenceResolutionTests
        Levels/Level_2_Project_Asset_Content_Management/AssetReferenceResolution/tests/AssetReferenceResolutionTests.cpp
    )
    target_include_directories(GPlatformAssetReferenceResolutionTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformAssetReferenceResolutionTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformAssetReferenceResolutionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformAssetReferenceResolutionTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.AssetReferenceResolution COMMAND GPlatformAssetReferenceResolutionTests)
    set_tests_properties(GPlatform.AssetReferenceResolution PROPERTIES
        LABELS "assets;references;recovery;integration" TIMEOUT 60)
endif()


if(GPLATFORM_BUILD_TESTS)
endif()


if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformCommandHistoryStoreTests
        tests/Core/CommandHistoryStoreTests.cpp
    )
    target_include_directories(GPlatformCommandHistoryStoreTests PRIVATE "\${PROJECT_SOURCE_DIR}/include")
    target_compile_options(GPlatformCommandHistoryStoreTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.CommandHistoryStore COMMAND GPlatformCommandHistoryStoreTests)
    set_tests_properties(GPlatform.CommandHistoryStore PROPERTIES
        LABELS "scene;commands;history;persistence" TIMEOUT 30)
endif()


if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformCommandPermissionSystemTests
        tests/Core/CommandPermissionSystemTests.cpp
        src/Scene/SceneCommandProcessor.cpp
    )
    target_include_directories(GPlatformCommandPermissionSystemTests PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(GPlatformCommandPermissionSystemTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformCommandPermissionSystemTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformCommandPermissionSystemTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.CommandPermissionSystem COMMAND GPlatformCommandPermissionSystemTests)
    set_tests_properties(GPlatform.CommandPermissionSystem PROPERTIES
        LABELS "scene;commands;security;authorization" TIMEOUT 60)
endif()



if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformJobSystemFailureRecoveryTests
        Levels/Level_1_Foundation/JobSystem/Tests/FailureRecovery/JobSystemFailureRecoveryTests.cpp
    )
    target_link_libraries(GPlatformJobSystemFailureRecoveryTests PRIVATE GPlatformJobSystem)
    target_compile_options(GPlatformJobSystemFailureRecoveryTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.JobSystemFailureRecovery COMMAND GPlatformJobSystemFailureRecoveryTests)

    add_executable(GPlatformJobSystemStressTests
        Levels/Level_1_Foundation/JobSystem/Tests/Stress/JobSystemStressTests.cpp
    )
    target_link_libraries(GPlatformJobSystemStressTests PRIVATE GPlatformJobSystem)
    target_compile_options(GPlatformJobSystemStressTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.JobSystemStress COMMAND GPlatformJobSystemStressTests)
    set_tests_properties(GPlatform.JobSystemStress PROPERTIES LABELS "jobs;stress;concurrency" TIMEOUT 120)
endif()


if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformDependencyExtractionTests
        Levels/Level_2_Project_Asset_Content_Management/DependencyExtraction/tests/DependencyExtractorRegistryTests.cpp
    )
    target_include_directories(GPlatformDependencyExtractionTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/DependencyExtraction/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include"
    )
    target_link_libraries(GPlatformDependencyExtractionTests PRIVATE GPlatformDependencyExtraction)
    target_compile_definitions(GPlatformDependencyExtractionTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformDependencyExtractionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.DependencyExtraction COMMAND GPlatformDependencyExtractionTests)
endif()

