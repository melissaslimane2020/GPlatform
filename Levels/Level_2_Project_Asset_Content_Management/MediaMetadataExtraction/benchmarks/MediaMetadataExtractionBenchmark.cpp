#include "GPlatform/Project/MediaMetadataExtractor.hpp"
#include <chrono>
#include <iostream>

int main(int argc, char** argv)
{
    using namespace GPlatform::Project;
    if (argc != 3) {
        std::cerr << "Usage: GPlatformMediaMetadataExtractionBenchmark <media-file> <iterations>\n";
        return 2;
    }
    const auto iterations = std::stoul(argv[2]);
    if (iterations == 0 || iterations > 100000) return 2;
    MetadataExtractionRequest request{};
    request.sourcePath = argv[1];
    request.options.maximumInputBytes = 4ULL * 1024ULL * 1024ULL * 1024ULL;
    const auto start = std::chrono::steady_clock::now();
    std::uint64_t usable = 0, metadataBytes = 0;
    for (std::size_t i = 0; i < iterations; ++i) {
        const auto result = ExtractMetadata(request);
        usable += result.HasUsableMetadata() ? 1 : 0;
        metadataBytes += result.metadataBytes;
    }
    const auto elapsed = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    std::cout << "iterations=" << iterations << " usable=" << usable
              << " total_ms=" << elapsed << " mean_ms=" << elapsed / iterations
              << " metadata_bytes_total=" << metadataBytes << '\n';
    return 0;
}
