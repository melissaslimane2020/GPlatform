#include "GPlatform/Scene/SceneSerializer.hpp"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

namespace
{
    void Require(bool condition, const char* message)
    {
        if (!condition)
        {
            std::cerr << "Serialization benchmark failure: " << message << '\n';
            std::abort();
        }
    }
}

int main()
{
    using namespace GPlatform::Scene;
    using Clock = std::chrono::steady_clock;

    // This is an end-to-end benchmark: it exercises the production serializer,
    // checksum sealing/verification, parser, and reconstructed World.
    constexpr std::size_t entityCount = 25000;
    constexpr int rounds = 5;
    const auto output = std::filesystem::temp_directory_path() /
        "gplatform_serialization_benchmark.scene";

    Scene source;
    source.id = "serialization-benchmark";
    source.name = L"Serialization Benchmark";
    for (std::size_t i = 0; i < entityCount; ++i)
        (void)source.world.CreateEntity("BenchmarkEntity_" + std::to_string(i));

    double saveMilliseconds = 0.0;
    double loadMilliseconds = 0.0;
    std::uintmax_t archiveBytes = 0;

    for (int round = 0; round < rounds; ++round)
    {
        const auto saveStart = Clock::now();
        Require(SceneSerializer::Save(source, output), "production Save rejected generated scene");
        const auto saveEnd = Clock::now();

        archiveBytes = std::filesystem::file_size(output);
        Require(archiveBytes > 0, "saved archive is empty");

        Scene restored;
        const auto loadStart = Clock::now();
        Require(SceneSerializer::Load(restored, output), "production Load rejected saved scene");
        const auto loadEnd = Clock::now();

        Require(restored.world.EntityCount() == entityCount,
            "round-trip entity count differs from source");
        saveMilliseconds += std::chrono::duration<double, std::milli>(saveEnd - saveStart).count();
        loadMilliseconds += std::chrono::duration<double, std::milli>(loadEnd - loadStart).count();
    }

    const double averageSaveMs = saveMilliseconds / rounds;
    const double averageLoadMs = loadMilliseconds / rounds;
    const double mib = static_cast<double>(archiveBytes) / (1024.0 * 1024.0);
    const double saveMiBps = mib / (averageSaveMs / 1000.0);
    const double loadMiBps = mib / (averageLoadMs / 1000.0);

    std::cout << "Serialization benchmark (production SceneSerializer)\n"
              << "entities=" << entityCount << " rounds=" << rounds << '\n'
              << "archive_bytes=" << archiveBytes << '\n'
              << "avg_save_ms=" << averageSaveMs << " save_MiB_s=" << saveMiBps << '\n'
              << "avg_load_ms=" << averageLoadMs << " load_MiB_s=" << loadMiBps << '\n';

    std::error_code ignored;
    std::filesystem::remove(output, ignored);
    return EXIT_SUCCESS;
}
