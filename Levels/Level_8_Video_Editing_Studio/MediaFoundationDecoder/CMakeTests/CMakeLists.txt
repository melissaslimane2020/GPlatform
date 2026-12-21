# Test targets owned by Level_8_Video_Editing_Studio / MediaFoundationDecoder; included only by the repository test configuration.

    add_executable(GPlatformMediaFoundationDecoderTests ${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/MediaFoundationDecoder/tests/MediaFoundationDecoderTests.cpp)
    target_compile_definitions(GPlatformMediaFoundationDecoderTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformMediaFoundationDecoderTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformMediaFoundationDecoderTests PRIVATE GPlatformRuntime ole32 mfplat mfreadwrite mfuuid)
    add_test(NAME GPlatform.MediaFoundationDecoder COMMAND GPlatformMediaFoundationDecoderTests)
