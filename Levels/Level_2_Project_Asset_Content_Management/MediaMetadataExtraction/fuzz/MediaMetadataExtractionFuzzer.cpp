#include "GPlatform/Project/MediaMetadataExtractor.hpp"
#include <atomic>
#include <filesystem>
#include <fstream>
#include <stop_token>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using namespace GPlatform::Project;
    if (size == 0 || size > 4U * 1024U * 1024U) return 0;
    static std::atomic<std::uint64_t> sequence{0};
    const auto path = std::filesystem::temp_directory_path() /
        ("gplatform-media-fuzz-" + std::to_string(sequence.fetch_add(1)) + ".bin");
    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        if (!output) return 0;
        output.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    }
    MetadataExtractionRequest request{};
    request.sourcePath = path;
    request.options.maximumInputBytes = 4U * 1024U * 1024U;
    request.options.maximumMetadataBytes = 256U * 1024U;
    request.options.maximumTagCount = 256;
    request.options.maximumStreamCount = 32;
    request.options.maximumProvenanceFields = 512;
    request.options.maximumTagValueBytes = 16U * 1024U;
    request.options.maximumIccProfileBytes = 256U * 1024U;
    (void)ExtractMetadata(request);
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    return 0;
}
