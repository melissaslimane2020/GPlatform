# System 77 owns the Media Foundation decoding implementation and API.
add_library(GPlatformMediaFoundationDecoderObjects OBJECT src/MediaFoundationDecoder.cpp)
gplatform_configure_runtime_object(GPlatformMediaFoundationDecoderObjects)
target_include_directories(GPlatformMediaFoundationDecoderObjects PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformMediaFoundationDecoderObjects>)
add_library(GPlatformMediaFoundationDecoder INTERFACE)
add_library(GPlatform::MediaFoundationDecoder ALIAS GPlatformMediaFoundationDecoder)
set_target_properties(GPlatformMediaFoundationDecoder PROPERTIES EXPORT_NAME MediaFoundationDecoder)
target_include_directories(GPlatformMediaFoundationDecoder INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_8_Video_Editing_Studio/TimelineClips/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)
install(TARGETS GPlatformMediaFoundationDecoder EXPORT GPlatformRuntimeTargets)
target_link_libraries(GPlatformMediaFoundationDecoder INTERFACE
    ole32
    mfplat
    mfreadwrite
    mfuuid
)
