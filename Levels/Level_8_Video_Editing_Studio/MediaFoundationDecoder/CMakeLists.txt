# System 77 owns the Media Foundation decoding implementation and API.
add_library(GPlatformMediaFoundationDecoderObjects OBJECT src/MediaFoundationDecoder.cpp)
gplatform_configure_runtime_object(GPlatformMediaFoundationDecoderObjects)
target_include_directories(GPlatformMediaFoundationDecoderObjects PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_sources(GPlatformRuntime PRIVATE $<TARGET_OBJECTS:GPlatformMediaFoundationDecoderObjects>)
add_library(GPlatformMediaFoundationDecoder INTERFACE)
target_include_directories(GPlatformMediaFoundationDecoder INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(GPlatformMediaFoundationDecoder INTERFACE
    ole32
    mfplat
    mfreadwrite
    mfuuid
)
