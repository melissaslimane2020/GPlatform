#include "GPlatform/Project/AssetCooker.hpp"
#include "GPlatform/Project/ProjectManifest.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Timeline/TimelineSerializer.hpp"

#include <Windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cwctype>
#include <fstream>
#include <limits>
#include <set>
#include <string>
#include <vector>

namespace GPlatform::Project
{
    namespace
    {
        constexpr std::array<char, 8> PackageMagic{'G','P','A','C','K','0','1','\0'};
        constexpr std::uint32_t PackageVersion = 3;
        constexpr std::uint32_t IntegrityPackageVersion = 4;
        constexpr std::uint32_t LegacyPackageVersion = 1;
        constexpr std::uint32_t Sha256HexBytes = 64;
        constexpr std::uint32_t MaximumEntries = 100000;
        constexpr std::uint32_t MaximumPathBytes = 4096;
        constexpr std::uint64_t MaximumEntryBytes = 8ULL * 1024ULL * 1024ULL * 1024ULL;

        void SetError(std::string* error, const char* message) noexcept
        {
            if (error) *error = message;
        }

        template<class T>
        bool WriteValue(std::ostream& stream, const T& value)
        {
            stream.write(reinterpret_cast<const char*>(&value), sizeof(T));
            return stream.good();
        }

        template<class T>
        bool ReadValue(std::istream& stream, T& value)
        {
            stream.read(reinterpret_cast<char*>(&value), sizeof(T));
            return stream.good();
        }

        std::string ToUtf8(const std::filesystem::path& path)
        {
            const auto encoded = path.generic_u8string();
            return {reinterpret_cast<const char*>(encoded.data()), encoded.size()};
        }

        std::filesystem::path FromUtf8(const std::string& value)
        {
            const std::u8string encoded(reinterpret_cast<const char8_t*>(value.data()), value.size());
            return std::filesystem::path(encoded);
        }

        bool IsSafeRelative(const std::filesystem::path& path) noexcept
        {
            if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory())
                return false;
            for (const auto& part : path)
                if (part == L".." || part == L".") return false;
            return true;
        }

        bool IsWithin(const std::filesystem::path& root, const std::filesystem::path& candidate)
        {
            const auto relative = candidate.lexically_relative(root);
            if (relative.empty() || relative.is_absolute()) return false;
            for (const auto& part : relative)
                if (part == L"..") return false;
            return true;
        }

        class TemporaryFile final
        {
        public:
            explicit TemporaryFile(std::filesystem::path path) : m_path(std::move(path)) {}
            ~TemporaryFile() { if (!m_released) { std::error_code error; std::filesystem::remove(m_path, error); } }
            void Release() noexcept { m_released = true; }
        private:
            std::filesystem::path m_path;
            bool m_released = false;
        };

        class TemporaryDirectory final
        {
        public:
            explicit TemporaryDirectory(std::filesystem::path path) : m_path(std::move(path)) {}
            ~TemporaryDirectory() { if (!m_released) { std::error_code error; std::filesystem::remove_all(m_path, error); } }
            void Release() noexcept { m_released = true; }
        private:
            std::filesystem::path m_path;
            bool m_released = false;
        };

        std::string ComputeSha256(const std::filesystem::path& path)
        {
            BCRYPT_ALG_HANDLE algorithm = nullptr;
            BCRYPT_HASH_HANDLE hash = nullptr;
            DWORD objectLength = 0, returned = 0;
            std::vector<UCHAR> object;
            std::array<UCHAR, 32> digest{};
            if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return {};
            const auto close = [&] { if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0); };
            if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectLength),
                sizeof(objectLength), &returned, 0) < 0 || objectLength == 0) { close(); return {}; }
            object.resize(objectLength);
            if (BCryptCreateHash(algorithm, &hash, object.data(), objectLength, nullptr, 0, 0) < 0) { close(); return {}; }
            std::ifstream input(path, std::ios::binary);
            if (!input) { BCryptDestroyHash(hash); close(); return {}; }
            std::array<char, 1024 * 1024> buffer{};
            while (input)
            {
                input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
                const auto count = input.gcount();
                if (count > 0 && BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.data()),
                    static_cast<ULONG>(count), 0) < 0) { BCryptDestroyHash(hash); close(); return {}; }
            }
            if (!input.eof() || BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0)
            { BCryptDestroyHash(hash); close(); return {}; }
            BCryptDestroyHash(hash); close();
            constexpr char digits[] = "0123456789abcdef";
            std::string result(64, '0');
            for (std::size_t i = 0; i < digest.size(); ++i)
            { result[i * 2] = digits[digest[i] >> 4]; result[i * 2 + 1] = digits[digest[i] & 15]; }
            return result;
        }

        std::string ComputeSha256Bytes(const std::string& bytes)
        {
            BCRYPT_ALG_HANDLE algorithm = nullptr; BCRYPT_HASH_HANDLE hash = nullptr;
            DWORD objectLength = 0, returned = 0; std::vector<UCHAR> object; std::array<UCHAR, 32> digest{};
            if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return {};
            const auto close = [&] { if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0); };
            if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectLength), sizeof(objectLength), &returned, 0) < 0 || objectLength == 0) { close(); return {}; }
            object.resize(objectLength);
            if (BCryptCreateHash(algorithm, &hash, object.data(), objectLength, nullptr, 0, 0) < 0) { close(); return {}; }
            if (!bytes.empty() && BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())), static_cast<ULONG>(bytes.size()), 0) < 0) { BCryptDestroyHash(hash); close(); return {}; }
            if (BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0) { BCryptDestroyHash(hash); close(); return {}; }
            BCryptDestroyHash(hash); close(); constexpr char digits[] = "0123456789abcdef"; std::string result(64, '0');
            for (std::size_t i = 0; i < digest.size(); ++i) { result[i * 2] = digits[digest[i] >> 4]; result[i * 2 + 1] = digits[digest[i] & 15]; }
            return result;
        }

        class Sha256Hasher final
        {
        public:
            ~Sha256Hasher()
            {
                if (m_hash) BCryptDestroyHash(m_hash);
                if (m_algorithm) BCryptCloseAlgorithmProvider(m_algorithm, 0);
            }

            bool Initialize()
            {
                if (BCryptOpenAlgorithmProvider(&m_algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
                    return false;
                DWORD returned = 0;
                if (BCryptGetProperty(m_algorithm, BCRYPT_OBJECT_LENGTH,
                    reinterpret_cast<PUCHAR>(&m_objectLength), sizeof(m_objectLength), &returned, 0) < 0 ||
                    m_objectLength == 0)
                    return false;
                m_object.resize(m_objectLength);
                return BCryptCreateHash(m_algorithm, &m_hash, m_object.data(), m_objectLength,
                    nullptr, 0, 0) >= 0;
            }

            bool Update(const char* bytes, std::size_t size)
            {
                while (size != 0)
                {
                    const auto chunk = static_cast<ULONG>((std::min<std::size_t>)(size,
                        (std::numeric_limits<ULONG>::max)()));
                    if (BCryptHashData(m_hash,
                        const_cast<PUCHAR>(reinterpret_cast<const UCHAR*>(bytes)), chunk, 0) < 0)
                        return false;
                    bytes += chunk;
                    size -= chunk;
                }
                return true;
            }

            bool Finish(std::string& result)
            {
                std::array<UCHAR, 32> digest{};
                if (!m_hash || BCryptFinishHash(m_hash, digest.data(),
                    static_cast<ULONG>(digest.size()), 0) < 0)
                    return false;
                constexpr char digits[] = "0123456789abcdef";
                result.resize(Sha256HexBytes);
                for (std::size_t i = 0; i < digest.size(); ++i)
                {
                    result[i * 2] = digits[digest[i] >> 4];
                    result[i * 2 + 1] = digits[digest[i] & 15];
                }
                BCryptDestroyHash(m_hash);
                m_hash = nullptr;
                return true;
            }

        private:
            BCRYPT_ALG_HANDLE m_algorithm = nullptr;
            BCRYPT_HASH_HANDLE m_hash = nullptr;
            DWORD m_objectLength = 0;
            std::vector<UCHAR> m_object;
        };

        bool ValidatePackageFile(const std::filesystem::path& packagePath, std::string* error)
        {
            const auto fail = [&](const char* message) { SetError(error, message); return false; };
            std::ifstream input(packagePath, std::ios::binary);
            if (!input) return fail("Could not reopen temporary package for integrity verification");

            std::array<char, 8> magic{};
            std::uint32_t version = 0, count = 0;
            input.read(magic.data(), static_cast<std::streamsize>(magic.size()));
            if (!input.good() || magic != PackageMagic || !ReadValue(input, version) ||
                version < LegacyPackageVersion || version > IntegrityPackageVersion ||
                !ReadValue(input, count) || count > MaximumEntries)
                return fail("Cooked package header failed integrity verification");

            std::set<std::filesystem::path> paths;
            std::vector<char> buffer(1024 * 1024);
            for (std::uint32_t index = 0; index < count; ++index)
            {
                std::uint32_t pathSize = 0;
                std::uint64_t fileSize = 0;
                if (!ReadValue(input, pathSize) || !ReadValue(input, fileSize) ||
                    pathSize == 0 || pathSize > MaximumPathBytes || fileSize > MaximumEntryBytes)
                    return fail("Cooked package contains an invalid entry header");

                std::string expectedDigest;
                if (version >= PackageVersion)
                {
                    expectedDigest.resize(Sha256HexBytes);
                    input.read(expectedDigest.data(), static_cast<std::streamsize>(expectedDigest.size()));
                    if (!input.good()) return fail("Cooked package contains a truncated entry digest");
                }

                std::string encodedPath(pathSize, '\0');
                input.read(encodedPath.data(), static_cast<std::streamsize>(pathSize));
                if (!input.good()) return fail("Cooked package contains a truncated entry path");
                const auto relative = FromUtf8(encodedPath).lexically_normal();
                if (!IsSafeRelative(relative) || !paths.insert(relative).second)
                    return fail("Cooked package contains an unsafe or duplicate entry path");

                Sha256Hasher hasher;
                if (version >= PackageVersion && !hasher.Initialize())
                    return fail("Could not initialize package integrity hash");
                std::uint64_t remaining = fileSize;
                while (remaining != 0)
                {
                    const auto chunk = static_cast<std::streamsize>(
                        (std::min<std::uint64_t>)(remaining, buffer.size()));
                    input.read(buffer.data(), chunk);
                    if (input.gcount() != chunk)
                        return fail("Cooked package entry is truncated");
                    if (version >= PackageVersion &&
                        !hasher.Update(buffer.data(), static_cast<std::size_t>(chunk)))
                        return fail("Could not hash cooked package entry");
                    remaining -= static_cast<std::uint64_t>(chunk);
                }
                if (version >= PackageVersion)
                {
                    std::string actualDigest;
                    if (!hasher.Finish(actualDigest) || actualDigest != expectedDigest)
                        return fail("Cooked package entry failed SHA-256 integrity verification");
                }
            }

            if (version == PackageVersion)
            {
                std::array<char, 4> marker{};
                std::uint64_t manifestSize = 0;
                std::string expectedDigest(Sha256HexBytes, '\0');
                if (!ReadValue(input, marker) || marker != std::array<char, 4>{'G','P','M','F'} ||
                    !ReadValue(input, manifestSize) || manifestSize > 16ULL * 1024ULL * 1024ULL)
                    return fail("Cooked package embedded manifest header is invalid");
                input.read(expectedDigest.data(), static_cast<std::streamsize>(expectedDigest.size()));
                if (!input.good()) return fail("Cooked package embedded manifest digest is truncated");
                std::string manifest(static_cast<std::size_t>(manifestSize), '\0');
                if (manifestSize != 0)
                    input.read(manifest.data(), static_cast<std::streamsize>(manifestSize));
                if (!input.good() || ComputeSha256Bytes(manifest) != expectedDigest)
                    return fail("Cooked package embedded manifest failed SHA-256 integrity verification");
            }

            char trailing = 0;
            if (input.read(&trailing, 1)) return fail("Cooked package contains unexpected trailing data");
            if (!input.eof()) return fail("Could not verify the end of the cooked package");
            return true;
        }

        bool CollectTree(const std::filesystem::path& root, const std::filesystem::path& directory,
            std::set<std::filesystem::path>& files)
        {
            if (!std::filesystem::exists(directory)) return true;
            if (!std::filesystem::is_directory(directory)) return false;
            for (const auto& entry : std::filesystem::recursive_directory_iterator(directory))
            {
                if (!entry.is_regular_file()) continue;
                const auto canonical = std::filesystem::weakly_canonical(entry.path());
                if (!IsWithin(root, canonical)) return false;
                files.insert(std::filesystem::relative(canonical, root).lexically_normal());
                if (files.size() > MaximumEntries) return false;
            }
            return true;
        }
    }

    bool AssetCooker::CookProject(const std::filesystem::path& manifestPath,
        const std::filesystem::path& packagePath, std::string* error) noexcept
    {
        return CookProject(manifestPath, packagePath, AssetCookOptions{}, error);
    }

    bool AssetCooker::CookProject(const std::filesystem::path& manifestPath,
        const std::filesystem::path& packagePath, const AssetCookOptions& options, std::string* error) noexcept
    {
        try
        {
            if (manifestPath.empty() || packagePath.empty())
            { SetError(error, "Manifest and package paths are required"); return false; }
            ProjectManifest manifest;
            if (!ProjectManifest::Load(manifestPath, manifest))
            { SetError(error, "Project manifest is invalid"); return false; }

            const auto absoluteManifest = std::filesystem::weakly_canonical(std::filesystem::absolute(manifestPath));
            const auto root = absoluteManifest.parent_path();
            const std::filesystem::path assetDirectory(manifest.assetDirectory);
            const std::filesystem::path startScene(manifest.startScene);
            const std::filesystem::path startTimeline(manifest.startTimeline);
            if (!IsSafeRelative(assetDirectory) || !IsSafeRelative(startScene) ||
                !IsSafeRelative(startTimeline))
            { SetError(error, "Project manifest contains an unsafe relative path"); return false; }

            std::set<std::filesystem::path> files;
            files.insert(absoluteManifest.lexically_relative(root));
            const auto assetDatabase = root / L".gplatform-assets";
            if (std::filesystem::is_regular_file(assetDatabase)) files.insert(L".gplatform-assets");
            if (options.useExplicitAssetList)
            {
                // Explicit dependency selection applies to Assets only. Scenes and
                // Timelines are project documents and every one must survive export.
                if (!CollectTree(root, root / L"Scenes", files) ||
                    !CollectTree(root, root / L"Timelines", files))
                { SetError(error, "Project scene or Timeline directory contains an invalid entry"); return false; }
                const auto absoluteAssetRoot = std::filesystem::weakly_canonical(root / assetDirectory);
                for (const auto& relativeAsset : options.includedAssetPaths)
                {
                    if (!IsSafeRelative(relativeAsset))
                    { SetError(error, "Resolved dependency contains an unsafe relative path"); return false; }
                    const auto absoluteAsset = std::filesystem::weakly_canonical(root / relativeAsset);
                    if (!IsWithin(root, absoluteAsset) || !IsWithin(absoluteAssetRoot, absoluteAsset) ||
                        !std::filesystem::is_regular_file(absoluteAsset))
                    { SetError(error, "Resolved dependency is missing or escapes the configured asset directory"); return false; }
                    files.insert(std::filesystem::relative(absoluteAsset, root).lexically_normal());
                    if (files.size() > MaximumEntries)
                    { SetError(error, "Project contains too many package entries"); return false; }
                }
            }
            else
            {
                if (!CollectTree(root, root / assetDirectory, files))
                { SetError(error, "Project asset directory contains an invalid entry"); return false; }
                if (!CollectTree(root, root / L"Scenes", files) ||
                    !CollectTree(root, root / L"Timelines", files))
                { SetError(error, "Project scene or Timeline directory contains an invalid entry"); return false; }
            }
            const auto startupScene = root / startScene;
            if (!std::filesystem::is_regular_file(startupScene))
            { SetError(error, "Project startup scene is missing"); return false; }
            files.insert(startScene.lexically_normal());
            const auto startupTimeline = root / startTimeline;
            if (!std::filesystem::is_regular_file(startupTimeline))
            { SetError(error, "Project startup Timeline is missing"); return false; }
            files.insert(startTimeline.lexically_normal());

            Scene::Scene validatedScene;
            if (!Scene::SceneSerializer::Load(validatedScene, startupScene))
            { SetError(error, "Project startup scene is invalid or unreadable"); return false; }
            Timeline::TimelineEngine validatedTimeline;
            if (!Timeline::TimelineSerializer::Load(validatedTimeline, startupTimeline))
            { SetError(error, "Project startup Timeline is invalid or unreadable"); return false; }
            if (files.size() > MaximumEntries)
            { SetError(error, "Project contains too many package entries"); return false; }

            const auto temporary = std::filesystem::path(packagePath.wstring() + L".tmp");
            TemporaryFile temporaryGuard(temporary);
            if (!packagePath.parent_path().empty()) std::filesystem::create_directories(packagePath.parent_path());
            std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
            if (!output) { SetError(error, "Could not create package file"); return false; }
            output.write(PackageMagic.data(), static_cast<std::streamsize>(PackageMagic.size()));
            const auto count = static_cast<std::uint32_t>(files.size());
            const std::uint32_t packageVersion = options.embeddedManifestJson.empty()
                ? IntegrityPackageVersion : PackageVersion;
            if (!WriteValue(output, packageVersion) || !WriteValue(output, count))
            { SetError(error, "Could not write package header"); return false; }

            std::uint64_t totalBytes = options.embeddedManifestJson.size();
            for (const auto& relative : files)
            {
                const auto size = std::filesystem::file_size(root / relative);
                if (size > MaximumEntryBytes || totalBytes > UINT64_MAX - size) { SetError(error, "Project export size exceeds supported limits"); return false; }
                totalBytes += size;
            }
            std::uint64_t completedBytes = 0;
            if (options.onProgress && !options.onProgress(completedBytes, totalBytes)) { SetError(error, "Export cancelled"); return false; }
            std::vector<char> buffer(1024 * 1024);
            for (const auto& relative : files)
            {
                if (!IsSafeRelative(relative)) { SetError(error, "Unsafe project entry path"); return false; }
                const auto encodedPath = ToUtf8(relative);
                if (encodedPath.empty() || encodedPath.size() > MaximumPathBytes)
                { SetError(error, "Package entry path exceeds format limits"); return false; }
                const auto absolute = std::filesystem::weakly_canonical(root / relative);
                if (!IsWithin(root, absolute) || !std::filesystem::is_regular_file(absolute))
                { SetError(error, "Package entry escapes the project root"); return false; }
                const auto fileSize = std::filesystem::file_size(absolute);
                if (fileSize > MaximumEntryBytes)
                { SetError(error, "Package entry exceeds the supported size limit"); return false; }
                const auto pathSize = static_cast<std::uint32_t>(encodedPath.size());
                if (!WriteValue(output, pathSize) || !WriteValue(output, fileSize))
                { SetError(error, "Could not write package entry header"); return false; }

                // Versions 3 and 4 store a digest before the path. Reserve that field and
                // back-patch it after hashing the exact byte stream written below.
                // Version 2 has no per-entry digest field in its reader contract.
                const bool hasEntryDigest = packageVersion >= PackageVersion;
                const auto digestPosition = output.tellp();
                if (digestPosition == std::streampos(-1))
                { SetError(error, "Could not locate package entry digest field"); return false; }
                if (hasEntryDigest)
                {
                    const std::array<char, Sha256HexBytes> emptyDigest{};
                    output.write(emptyDigest.data(), static_cast<std::streamsize>(emptyDigest.size()));
                }
                output.write(encodedPath.data(), static_cast<std::streamsize>(encodedPath.size()));
                if (!output) { SetError(error, "Could not write package entry metadata"); return false; }

                std::ifstream input(absolute, std::ios::binary);
                if (!input) { SetError(error, "Could not read a project file"); return false; }
                Sha256Hasher hasher;
                if (hasEntryDigest && !hasher.Initialize())
                { SetError(error, "Could not initialize SHA-256 for package entry"); return false; }

                std::uint64_t remaining = fileSize;
                while (remaining > 0)
                {
                    const auto chunk = static_cast<std::streamsize>((std::min<std::uint64_t>)(remaining, buffer.size()));
                    input.read(buffer.data(), chunk);
                    if (input.gcount() != chunk) { SetError(error, "Project file changed or was truncated while cooking"); return false; }
                    if (hasEntryDigest && !hasher.Update(buffer.data(), static_cast<std::size_t>(chunk)))
                    { SetError(error, "Could not hash the package entry bytes"); return false; }
                    output.write(buffer.data(), chunk);
                    if (!output) { SetError(error, "Could not write package data"); return false; }
                    remaining -= static_cast<std::uint64_t>(chunk);
                    completedBytes += static_cast<std::uint64_t>(chunk);
                    if (options.onProgress && !options.onProgress(completedBytes, totalBytes)) { SetError(error, "Export cancelled"); return false; }
                }

                if (input.peek() != std::char_traits<char>::eof())
                { SetError(error, "Project file grew while cooking; source snapshot is inconsistent"); return false; }
                if (input.bad())
                { SetError(error, "Could not finish reading project file"); return false; }

                if (hasEntryDigest)
                {
                    std::string digest;
                    if (!hasher.Finish(digest))
                    { SetError(error, "Could not finalize SHA-256 for package entry"); return false; }
                    const auto payloadEnd = output.tellp();
                    if (payloadEnd == std::streampos(-1))
                    { SetError(error, "Could not locate package payload end"); return false; }
                    output.seekp(digestPosition);
                    output.write(digest.data(), static_cast<std::streamsize>(digest.size()));
                    output.seekp(payloadEnd);
                    if (!output) { SetError(error, "Could not commit package entry digest"); return false; }
                }
            }
            if (packageVersion == PackageVersion)
            {
                const std::array<char, 4> marker{'G','P','M','F'};
                const auto manifestSize = static_cast<std::uint64_t>(options.embeddedManifestJson.size());
                const auto digest = ComputeSha256Bytes(options.embeddedManifestJson);
                if (digest.size() != Sha256HexBytes || !WriteValue(output, marker) || !WriteValue(output, manifestSize)) { SetError(error, "Could not write embedded manifest header"); return false; }
                output.write(digest.data(), static_cast<std::streamsize>(digest.size()));
                output.write(options.embeddedManifestJson.data(), static_cast<std::streamsize>(options.embeddedManifestJson.size()));
                if (!output) { SetError(error, "Could not write embedded export manifest"); return false; }
                completedBytes += manifestSize;
                if (options.onProgress && !options.onProgress(completedBytes, totalBytes)) { SetError(error, "Export cancelled"); return false; }
            }
            output.flush();
            if (!output) { SetError(error, "Could not finalize package"); return false; }
            output.close();
            if (!output) { SetError(error, "Could not close completed package file"); return false; }
            if (!ValidatePackageFile(temporary, error)) return false;
            if (!MoveFileExW(temporary.c_str(), packagePath.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            { SetError(error, "Could not atomically publish package file; the previous package was preserved"); return false; }
            temporaryGuard.Release();
            if (error) error->clear();
            return true;
        }
        catch (...)
        {
            SetError(error, "Unexpected error while cooking project");
            return false;
        }
    }

    bool AssetCooker::ExtractPackage(const std::filesystem::path& packagePath,
        const std::filesystem::path& outputDirectory, std::string* error) noexcept
    {
        try
        {
            if (packagePath.empty() || outputDirectory.empty())
            { SetError(error, "Package and output directory are required"); return false; }
            std::ifstream input(packagePath, std::ios::binary);
            if (!input) { SetError(error, "Could not open package"); return false; }
            std::array<char, 8> magic{};
            input.read(magic.data(), static_cast<std::streamsize>(magic.size()));
            std::uint32_t version = 0, count = 0;
            if (!input.good() || magic != PackageMagic || !ReadValue(input, version) ||
                (version < LegacyPackageVersion || version > IntegrityPackageVersion) ||
                !ReadValue(input, count) || count > MaximumEntries)
            { SetError(error, "Invalid or unsupported package header"); return false; }

            std::error_code pathError;
            if (std::filesystem::exists(outputDirectory, pathError) || pathError)
            { SetError(error, "Extraction destination must not already exist; existing data is never overwritten"); return false; }
            const auto parent = outputDirectory.parent_path().empty()
                ? std::filesystem::current_path() : outputDirectory.parent_path();
            std::filesystem::create_directories(parent);
            const auto stagingDirectory = std::filesystem::path(outputDirectory.wstring() + L".tmp");
            if (std::filesystem::exists(stagingDirectory))
            { SetError(error, "A previous extraction staging directory already exists"); return false; }
            TemporaryDirectory stagingGuard(stagingDirectory);
            std::filesystem::create_directories(stagingDirectory);
            const auto root = std::filesystem::weakly_canonical(stagingDirectory);
            std::set<std::filesystem::path> written;
            std::vector<char> buffer(1024 * 1024);
            for (std::uint32_t index = 0; index < count; ++index)
            {
                std::uint32_t pathSize = 0;
                std::uint64_t fileSize = 0;
                if (!ReadValue(input, pathSize) || !ReadValue(input, fileSize) ||
                    pathSize == 0 || pathSize > MaximumPathBytes || fileSize > MaximumEntryBytes)
                { SetError(error, "Invalid package entry header"); return false; }
                std::string expectedDigest;
                if (version >= PackageVersion)
                {
                    expectedDigest.resize(Sha256HexBytes);
                    input.read(expectedDigest.data(), static_cast<std::streamsize>(expectedDigest.size()));
                    if (!input.good()) { SetError(error, "Truncated package SHA-256 digest"); return false; }
                }
                std::string encodedPath(pathSize, '\0');
                input.read(encodedPath.data(), static_cast<std::streamsize>(pathSize));
                if (!input.good()) { SetError(error, "Truncated package entry path"); return false; }
                const auto relative = FromUtf8(encodedPath).lexically_normal();
                if (!IsSafeRelative(relative) || !written.insert(relative).second)
                { SetError(error, "Package contains an unsafe or duplicate path"); return false; }
                const auto destination = root / relative;
                if (std::filesystem::is_symlink(destination))
                { SetError(error, "Package extraction refuses to overwrite a symbolic link"); return false; }
                std::filesystem::create_directories(destination.parent_path());
                const auto canonicalParent = std::filesystem::weakly_canonical(destination.parent_path());
                if (!IsWithin(root, canonicalParent))
                { SetError(error, "Package extraction path escapes the output directory"); return false; }
                std::ofstream output(destination, std::ios::binary | std::ios::trunc);
                if (!output) { SetError(error, "Could not create extracted file"); return false; }
                std::uint64_t remaining = fileSize;
                while (remaining > 0)
                {
                    const auto chunk = static_cast<std::streamsize>((std::min<std::uint64_t>)(remaining, buffer.size()));
                    input.read(buffer.data(), chunk);
                    if (input.gcount() != chunk) { SetError(error, "Package data is truncated"); return false; }
                    output.write(buffer.data(), chunk);
                    if (!output) { SetError(error, "Could not write extracted file"); return false; }
                    remaining -= static_cast<std::uint64_t>(chunk);
                }
                output.flush();
                if (!output) { SetError(error, "Could not flush extracted file"); return false; }
                output.close();
                if (!expectedDigest.empty() && ComputeSha256(destination) != expectedDigest)
                { SetError(error, "Extracted package entry failed SHA-256 integrity verification"); return false; }
            }
            if (version == PackageVersion)
            {
                std::array<char, 4> marker{}; std::uint64_t manifestSize = 0;
                std::string expectedDigest(Sha256HexBytes, '\0');
                if (!ReadValue(input, marker) || marker != std::array<char, 4>{'G','P','M','F'} || !ReadValue(input, manifestSize) || manifestSize > 16ULL * 1024ULL * 1024ULL)
                { SetError(error, "Embedded export manifest header is invalid"); return false; }
                input.read(expectedDigest.data(), static_cast<std::streamsize>(expectedDigest.size()));
                if (!input.good()) { SetError(error, "Embedded export manifest digest is truncated"); return false; }
                std::string manifest(static_cast<std::size_t>(manifestSize), '\0');
                if (manifestSize) input.read(manifest.data(), static_cast<std::streamsize>(manifestSize));
                if (!input.good() || ComputeSha256Bytes(manifest) != expectedDigest) { SetError(error, "Embedded export manifest failed SHA-256 verification"); return false; }
                const std::filesystem::path reservedPath(L"GPlatformExportManifest.json");
                if (written.contains(reservedPath)) { SetError(error, "Package collides with reserved embedded manifest path"); return false; }
                std::ofstream manifestFile(root / reservedPath, std::ios::binary | std::ios::trunc);
                if (!manifestFile) { SetError(error, "Could not materialize embedded export manifest"); return false; }
                manifestFile.write(manifest.data(), static_cast<std::streamsize>(manifest.size())); manifestFile.flush();
                if (!manifestFile) { SetError(error, "Could not flush embedded export manifest"); return false; }
            }
            char trailing = 0;
            if (input.read(&trailing, 1)) { SetError(error, "Package contains unexpected trailing data"); return false; }
            if (!input.eof()) { SetError(error, "Could not validate package end"); return false; }
            std::error_code publishError;
            std::filesystem::rename(stagingDirectory, outputDirectory, publishError);
            if (publishError)
            { SetError(error, "Could not atomically publish extracted project; the destination was not modified"); return false; }
            stagingGuard.Release();
            if (error) error->clear();
            return true;
        }
        catch (...)
        {
            SetError(error, "Unexpected error while extracting package");
            return false;
        }
    }
}
