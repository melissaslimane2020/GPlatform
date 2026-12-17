#include "GPlatform/Project/AssetCooker.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
    template<class T>
    bool WriteValue(std::ofstream& output, const T& value)
    {
        output.write(reinterpret_cast<const char*>(&value), sizeof(T));
        return output.good();
    }

    bool WriteLegacyPackage(const std::filesystem::path& package,
        const std::string& entryPath, const std::string& payload, std::uint32_t version = 1)
    {
        std::ofstream output(package, std::ios::binary | std::ios::trunc);
        if (!output) return false;
        constexpr std::array<char, 8> magic{'G','P','A','C','K','0','1','\\0'};
        output.write(magic.data(), static_cast<std::streamsize>(magic.size()));
        constexpr std::uint32_t entryCount = 1;
        const auto pathSize = static_cast<std::uint32_t>(entryPath.size());
        const auto payloadSize = static_cast<std::uint64_t>(payload.size());
        if (!WriteValue(output, version) || !WriteValue(output, entryCount) ||
            !WriteValue(output, pathSize) || !WriteValue(output, payloadSize))
            return false;
        output.write(entryPath.data(), static_cast<std::streamsize>(entryPath.size()));
        output.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        output.flush();
        return output.good();
    }

    std::filesystem::path MakeTestRoot()
    {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        return std::filesystem::temp_directory_path() /
            ("gplatform-asset-cooking-" + std::to_string(nonce));
    }

    bool ReadEquals(const std::filesystem::path& path, const std::string& expected)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input) return false;
        const std::string actual((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        return !input.bad() && actual == expected;
    }
}

int main()
{
    const auto root = MakeTestRoot();
    std::error_code cleanupError;
    std::filesystem::create_directories(root);
    const auto cleanup = [&] { std::filesystem::remove_all(root, cleanupError); };

    const auto validPackage = root / "valid.gpack";
    const auto validOutput = root / "valid-output";
    if (!WriteLegacyPackage(validPackage, "Assets/payload.bin", "asset-cooking-round-trip"))
    { cleanup(); return 1; }

    std::string error;
    if (!GPlatform::Project::AssetCooker::ExtractPackage(validPackage, validOutput, &error))
    { cleanup(); return 2; }
    if (!ReadEquals(validOutput / "Assets/payload.bin", "asset-cooking-round-trip"))
    { cleanup(); return 3; }

    // Version 2 intentionally has no embedded manifest or per-entry digest.
    const auto versionTwoPackage = root / "version-two.gpack";
    const auto versionTwoOutput = root / "version-two-output";
    if (!WriteLegacyPackage(versionTwoPackage, "Assets/version-two.bin", "version-two-payload", 2))
    { cleanup(); return 9; }
    error.clear();
    if (!GPlatform::Project::AssetCooker::ExtractPackage(versionTwoPackage, versionTwoOutput, &error))
    { cleanup(); return 10; }
    if (!ReadEquals(versionTwoOutput / "Assets/version-two.bin", "version-two-payload"))
    { cleanup(); return 11; }

    const auto traversalPackage = root / "traversal.gpack";
    const auto traversalOutput = root / "traversal-output";
    if (!WriteLegacyPackage(traversalPackage, "../escaped.bin", "must-not-escape"))
    { cleanup(); return 4; }
    error.clear();
    if (GPlatform::Project::AssetCooker::ExtractPackage(traversalPackage, traversalOutput, &error))
    { cleanup(); return 5; }
    if (std::filesystem::exists(root / "escaped.bin") || std::filesystem::exists(traversalOutput))
    { cleanup(); return 6; }

    const auto existingOutput = root / "existing-output";
    std::filesystem::create_directories(existingOutput);
    error.clear();
    if (GPlatform::Project::AssetCooker::ExtractPackage(validPackage, existingOutput, &error))
    { cleanup(); return 7; }
    if (!std::filesystem::is_directory(existingOutput))
    { cleanup(); return 8; }

    cleanup();
    return 0;
}
