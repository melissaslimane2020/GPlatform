# Test targets owned by Level_8_Video_Editing_Studio / TimelinePlaybackRuntime; included only by the repository test configuration.

    add_executable(GPlatformPlaybackControllerTests ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/tests/PlaybackControllerTests.cpp)
    target_include_directories(GPlatformPlaybackControllerTests PRIVATE  "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/include" "${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include" "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include>" "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/KeyframesAndTemporalAutomation/include>" "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/CoreEngineRuntime/include>" "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorGrading/include>" "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/ColorCorrection/include>")
    target_compile_definitions(GPlatformPlaybackControllerTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformPlaybackControllerTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformPlaybackControllerTests PRIVATE ole32)
    add_test(NAME GPlatform.PlaybackController COMMAND GPlatformPlaybackControllerTests)

    add_executable(GPlatformTimelinePlaybackIntegrationTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/tests/TimelinePlaybackIntegrationTests.cpp
        ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelinePlaybackRuntime/src/TimelinePlaybackRuntime.cpp
        ${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Viewport3D/src/D3D11Viewport.cpp
    )
    target_include_directories(GPlatformTimelinePlaybackIntegrationTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_4_3D_Content_Creation_and_Editing/GeometryUndoRedo/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_5_Rendering_and_3D_Engine/Viewport3D/include"
    )
    target_compile_definitions(GPlatformTimelinePlaybackIntegrationTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformTimelinePlaybackIntegrationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformTimelinePlaybackIntegrationTests PRIVATE
        GPlatformRuntime GPlatformD3D11RenderCore GPlatformModelRendering GPlatformGeometryUndoRedo
        d3d11 dxgi d3dcompiler windowscodecs ole32 mfplat mfreadwrite mfuuid
    )
    add_test(NAME GPlatform.TimelinePlaybackIntegration COMMAND GPlatformTimelinePlaybackIntegrationTests)
    set_tests_properties(GPlatform.TimelinePlaybackIntegration PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)

    # Full Timeline -> Scheduler/Decoder -> Composition/Mixer -> MP4 encode/readback.
    # Return code 77 is reserved for machines without an available MF H.264/AAC encoder.
