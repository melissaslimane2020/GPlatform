# System 77: Media Foundation Decoder module contract.
# The implementation is compiled as part of GPlatformRuntime; this target owns
# its public include path and platform link dependencies.
add_library(GPlatformMediaFoundationDecoder INTERFACE)
target_include_directories(GPlatformMediaFoundationDecoder INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/include"
)
target_link_libraries(GPlatformMediaFoundationDecoder INTERFACE
    ole32
    mfplat
    mfreadwrite
    mfuuid
)
