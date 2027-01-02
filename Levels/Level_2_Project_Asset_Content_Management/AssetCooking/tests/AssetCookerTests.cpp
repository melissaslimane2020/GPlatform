#include "GPlatform/Project/AssetCooker.hpp"

#include <array>
#include <chrono>
#include <cstdio>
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
        constexpr std::array<char, 8> magic{'G','P','A','C','K','0','1','\0'};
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

    bool WriteVersionThreePackage(const std::filesystem::path& package, bool corruptDigest)
    {
        std::ofstream output(package, std::ios::binary | std::ios::trunc);
        if (!output) return false;
        constexpr std::array<char, 8> magic{'G','P','A','C','K','0','1','\0'};
        constexpr std::uint32_t version = 3;
        constexpr std::uint32_t entryCount = 1;
        const std::string entryPath = "Assets/version-three.bin";
        const std::string payload = "version-three-payload";
        const std::string digest = corruptDigest
            ? std::string(64, '0')
            : "669e202014fb0bde14e986c12b6f7d8680d1afc294cde77abd07f50d0e097687";
        const auto pathSize = static_cast<std::uint32_t>(entryPath.size());
        const auto payloadSize = static_cast<std::uint64_t>(payload.size());
        constexpr std::array<char, 4> manifestMarker{'G','P','M','F'};
        constexpr std::uint64_t emptyManifestSize = 0;
        const std::string emptyManifestDigest =
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
        output.write(magic.data(), static_cast<std::streamsize>(magic.size()));
        if (!WriteValue(output, version) || !WriteValue(output, entryCount) ||
            !WriteValue(output, pathSize) || !WriteValue(output, payloadSize))
            return false;
        output.write(digest.data(), static_cast<std::streamsize>(digest.size()));
        output.write(entryPath.data(), static_cast<std::streamsize>(entryPath.size()));
        output.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        if (!WriteValue(output, manifestMarker) || !WriteValue(output, emptyManifestSize))
            return false;
        output.write(emptyManifestDigest.data(), static_cast<std::streamsize>(emptyManifestDigest.size()));
        output.flush();
        return output.good();
    }

    bool WriteVersionFourPackage(const std::filesystem::path& package, bool corruptDigest)
    {
        std::ofstream output(package, std::ios::binary | std::ios::trunc);
        if (!output) return false;
        constexpr std::array<char, 8> magic{'G','P','A','C','K','0','1','\0'};
        constexpr std::uint32_t version = 4;
        constexpr std::uint32_t entryCount = 1;
        const std::string entryPath = "Assets/version-four.bin";
        const std::string payload = "version-four-payload";
        const std::string digest = corruptDigest
            ? std::string(64, '0')
            : "e1ce2f87c22cc5e631face6a91c76902715db0746a4036528c30e2c5d461e7b3";
        const auto pathSize = static_cast<std::uint32_t>(entryPath.size());
        const auto payloadSize = static_cast<std::uint64_t>(payload.size());
        output.write(magic.data(), static_cast<std::streamsize>(magic.size()));
        if (!WriteValue(output, version) || !WriteValue(output, entryCount) ||
            !WriteValue(output, pathSize) || !WriteValue(output, payloadSize))
            return false;
        output.write(digest.data(), static_cast<std::streamsize>(digest.size()));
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
    const auto trace = [](const char* stage) { std::fprintf(stderr, "[AssetCooking.PackageExtraction] %s\\n", stage); };
    trace("begin");
    const auto root = MakeTestRoot();
    std::error_code cleanupError;
    trace("create test root");
    std::filesystem::create_directories(root);
    const auto cleanup = [&] { std::filesystem::remove_all(root, cleanupError); };

    const auto validPackage = root / "valid.gpack";
    const auto validOutput = root / "valid-output";
    trace("write legacy package");
    if (!WriteLegacyPackage(validPackage, "Assets/payload.bin", "asset-cooking-round-trip"))
    { cleanup(); return 1; }

    std::string error;
    trace("extract legacy package");
    if (!GPlatform::Project::AssetCooker::ExtractPackage(validPackage, validOutput, &error))
    { cleanup(); return 2; }
    if (!ReadEquals(validOutput / "Assets/payload.bin", "asset-cooking-round-trip"))
    { cleanup(); return 3; }

    // Version 2 intentionally has no embedded manifest or per-entry digest.
    const auto versionTwoPackage = root / "version-two.gpack";
    const auto versionTwoOutput = root / "version-two-output";
    trace("write version 2 package");
    if (!WriteLegacyPackage(versionTwoPackage, "Assets/version-two.bin", "version-two-payload", 2))
    { cleanup(); return 9; }
    error.clear();
    trace("extract version 2 package");
    if (!GPlatform::Project::AssetCooker::ExtractPackage(versionTwoPackage, versionTwoOutput, &error))
    { cleanup(); return 10; }
    if (!ReadEquals(versionTwoOutput / "Assets/version-two.bin", "version-two-payload"))
    { cleanup(); return 11; }

    const auto versionThreePackage = root / "version-three.gpack";
    const auto versionThreeOutput = root / "version-three-output";
    trace("write version 3 package");
    if (!WriteVersionThreePackage(versionThreePackage, false))
    { cleanup(); return 12; }
    error.clear();
    trace("extract version 3 package");
    if (!GPlatform::Project::AssetCooker::ExtractPackage(versionThreePackage, versionThreeOutput, &error))
    { cleanup(); return 13; }
    if (!ReadEquals(versionThreeOutput / "Assets/version-three.bin", "version-three-payload"))
    { cleanup(); return 14; }

    const auto corruptVersionThreePackage = root / "corrupt-version-three.gpack";
    const auto corruptVersionThreeOutput = root / "corrupt-version-three-output";
    if (!WriteVersionThreePackage(corruptVersionThreePackage, true))
    { cleanup(); return 15; }
    error.clear();
    if (GPlatform::Project::AssetCooker::ExtractPackage(
        corruptVersionThreePackage, corruptVersionThreeOutput, &error))
    { cleanup(); return 16; }
    if (std::filesystem::exists(corruptVersionThreeOutput))
    { cleanup(); return 17; }

    const auto versionFourPackage = root / "version-four.gpack";
    const auto versionFourOutput = root / "version-four-output";
    trace("write version 4 package");
    if (!WriteVersionFourPackage(versionFourPackage, false))
    { cleanup(); return 18; }
    error.clear();
    trace("extract version 4 package");
    if (!GPlatform::Project::AssetCooker::ExtractPackage(versionFourPackage, versionFourOutput, &error))
    { cleanup(); return 19; }
    if (!ReadEquals(versionFourOutput / "Assets/version-four.bin", "version-four-payload"))
    { cleanup(); return 20; }

    const auto corruptVersionFourPackage = root / "corrupt-version-four.gpack";
    const auto corruptVersionFourOutput = root / "corrupt-version-four-output";
    if (!WriteVersionFourPackage(corruptVersionFourPackage, true))
    { cleanup(); return 21; }
    error.clear();
    if (GPlatform::Project::AssetCooker::ExtractPackage(
        corruptVersionFourPackage, corruptVersionFourOutput, &error))
    { cleanup(); return 22; }
    if (std::filesystem::exists(corruptVersionFourOutput))
    { cleanup(); return 23; }

    const auto traversalPackage = root / "traversal.gpack";
    const auto traversalOutput = root / "traversal-output";
    trace("write traversal package");
    if (!WriteLegacyPackage(traversalPackage, "../escaped.bin", "must-not-escape"))
    { cleanup(); return 4; }
    error.clear();
    trace("reject traversal package");
    if (GPlatform::Project::AssetCooker::ExtractPackage(traversalPackage, traversalOutput, &error))
    { cleanup(); return 5; }
    if (std::filesystem::exists(root / "escaped.bin") || std::filesystem::exists(traversalOutput))
    { cleanup(); return 6; }

    const auto existingOutput = root / "existing-output";
    std::filesystem::create_directories(existingOutput);
    error.clear();
    trace("reject existing destination");
    if (GPlatform::Project::AssetCooker::ExtractPackage(validPackage, existingOutput, &error))
    { cleanup(); return 7; }
    if (!std::filesystem::is_directory(existingOutput))
    { cleanup(); return 8; }

    trace("cleanup and success");
    cleanup();
    return 0;
}
