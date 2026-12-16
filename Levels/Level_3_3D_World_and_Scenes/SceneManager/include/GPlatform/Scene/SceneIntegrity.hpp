#pragma once

#include <Windows.h>
#include <bcrypt.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <stdexcept>
#include <vector>

#pragma comment(lib, "bcrypt.lib")

namespace GPlatform::Scene
{
    // SHA-256 integrity trailer for persisted scene files. The digest covers every
    // byte before the trailer, so truncation, insertion, deletion and bit flips fail.
    class SceneIntegrity final
    {
    public:
        static constexpr const char* TrailerPrefix = "\nGPLATFORM_SHA256 ";
        // Hard cap is checked before allocating or hashing untrusted file contents.
        static constexpr std::uintmax_t MaximumSceneFileBytes = 256ull * 1024ull * 1024ull;

        static bool AppendChecksum(const std::filesystem::path& path, std::string* error = nullptr)
        {
            try
            {
                const auto size = std::filesystem::file_size(path);
                constexpr std::uintmax_t trailerBytes = sizeof(TrailerPrefix) - 1u + 64u + 1u;
                if (size > MaximumSceneFileBytes - trailerBytes)
                    throw std::runtime_error("Scene exceeds the maximum supported file size.");
                std::ifstream input(path, std::ios::binary);
                if (!input) throw std::runtime_error("Cannot open scene for checksum generation.");
                std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(input)), {});
                const std::string digest = Sha256(bytes);
                std::ofstream output(path, std::ios::binary | std::ios::app);
                if (!output) throw std::runtime_error("Cannot append scene checksum.");
                output << TrailerPrefix << digest << "\n";
                output.flush();
                if (!output) throw std::runtime_error("Failed to persist scene checksum.");
                return true;
            }
            catch (const std::exception& e) { if (error) *error = e.what(); return false; }
        }

        // Files written before checksums existed remain readable for migration.
        // Every newly written scene carries a mandatory, verified SHA-256 trailer.
        static bool Verify(const std::filesystem::path& path, bool* hasChecksum = nullptr,
            std::string* error = nullptr)
        {
            try
            {
                const auto size = std::filesystem::file_size(path);
                if (size > MaximumSceneFileBytes)
                    throw std::runtime_error("Scene exceeds the maximum supported file size.");
                std::ifstream input(path, std::ios::binary);
                if (!input) throw std::runtime_error("Cannot open scene for integrity verification.");
                std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(input)), {});
                const std::string all(bytes.begin(), bytes.end());
                const std::string marker = TrailerPrefix;
                const auto position = all.rfind(marker);
                if (position == std::string::npos)
                {
                    if (hasChecksum) *hasChecksum = false;
                    return true;
                }
                const auto digestStart = position + marker.size();
                const auto digestEnd = all.find('\n', digestStart);
                if (digestEnd == std::string::npos || digestEnd + 1 != all.size())
                    throw std::runtime_error("Scene checksum trailer is truncated or malformed.");
                const std::string stored = all.substr(digestStart, digestEnd - digestStart);
                if (stored.size() != 64)
                    throw std::runtime_error("Scene checksum has an invalid SHA-256 length.");
                bytes.resize(position);
                const std::string calculated = Sha256(bytes);
                if (!ConstantTimeEqual(stored, calculated))
                    throw std::runtime_error("Scene integrity check failed: SHA-256 mismatch.");
                if (hasChecksum) *hasChecksum = true;
                return true;
            }
            catch (const std::exception& e) { if (error) *error = e.what(); return false; }
        }

    private:
        static std::string Sha256(const std::vector<unsigned char>& bytes)
        {
            BCRYPT_ALG_HANDLE algorithm = nullptr;
            BCRYPT_HASH_HANDLE hash = nullptr;
            DWORD objectSize = 0, resultSize = 0, digestSize = 0;
            std::vector<unsigned char> object, digest;
            auto cleanup = [&] {
                if (hash) BCryptDestroyHash(hash);
                if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
            };
            NTSTATUS status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
            if (status < 0) throw std::runtime_error("SHA-256 provider initialization failed.");
            status = BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
                reinterpret_cast<PUCHAR>(&objectSize), sizeof(objectSize), &resultSize, 0);
            if (status < 0) { cleanup(); throw std::runtime_error("SHA-256 object sizing failed."); }
            status = BCryptGetProperty(algorithm, BCRYPT_HASH_LENGTH,
                reinterpret_cast<PUCHAR>(&digestSize), sizeof(digestSize), &resultSize, 0);
            if (status < 0 || digestSize != 32) { cleanup(); throw std::runtime_error("SHA-256 digest sizing failed."); }
            object.resize(objectSize);
            digest.resize(digestSize);
            status = BCryptCreateHash(algorithm, &hash, object.data(), objectSize, nullptr, 0, 0);
            if (status >= 0 && !bytes.empty())
                status = BCryptHashData(hash, const_cast<PUCHAR>(bytes.data()),
                    static_cast<ULONG>(bytes.size()), 0);
            if (status >= 0) status = BCryptFinishHash(hash, digest.data(), digestSize, 0);
            cleanup();
            if (status < 0) throw std::runtime_error("SHA-256 calculation failed.");
            static constexpr char hex[] = "0123456789abcdef";
            std::string result;
            result.reserve(64);
            for (unsigned char value : digest) {
                result.push_back(hex[value >> 4]);
                result.push_back(hex[value & 15]);
            }
            return result;
        }

        static bool ConstantTimeEqual(const std::string& a, const std::string& b) noexcept
        {
            if (a.size() != b.size()) return false;
            unsigned char difference = 0;
            for (std::size_t i = 0; i < a.size(); ++i)
                difference |= static_cast<unsigned char>(a[i] ^ b[i]);
            return difference == 0;
        }
    };
}
