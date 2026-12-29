#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Project/MediaMetadataExtractor.hpp"
#include "GPlatform/Core/Guid.hpp"
#include <Windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cwctype>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <mutex>
#include <limits>
#include <shared_mutex>
#include <unordered_map>
#include <utility>
#include <type_traits>

namespace GPlatform::Project
{
    AssetType DetectAssetType(const std::filesystem::path& path)
    {
        std::string extension = path.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
        if (extension == ".obj" || extension == ".fbx" || extension == ".gltf" || extension == ".glb") return AssetType::Model;
        if (extension == ".gpmesh") return AssetType::NativeMesh;
        if (extension == ".mtl") return AssetType::Material;
        if (extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".bmp" || extension == ".tif" || extension == ".tiff" || extension == ".gif" || extension == ".ico" || extension == ".webp") return AssetType::Texture;
        if (extension == ".wav" || extension == ".mp3" || extension == ".ogg" || extension == ".flac" || extension == ".aac" || extension == ".m4a" || extension == ".wma" || extension == ".aiff") return AssetType::Audio;
        if (extension == ".mp4" || extension == ".mov" || extension == ".mkv" || extension == ".avi" || extension == ".wmv" || extension == ".webm" || extension == ".m4v") return AssetType::Video;
        if (extension == ".hlsl" || extension == ".hlsli" || extension == ".fx") return AssetType::Shader;
        return AssetType::Unknown;
    }

    bool ExtractAssetMetadata(const std::filesystem::path& path, AssetType type, AssetMetadata& metadata)
    {
        MediaKind kind = MediaKind::Unknown;
        if (type == AssetType::Texture) kind = MediaKind::Image;
        else if (type == AssetType::Audio) kind = MediaKind::Audio;
        else if (type == AssetType::Video) kind = MediaKind::Video;
        if (kind == MediaKind::Unknown)
        {
            metadata = {};
            return false;
        }
        return ExtractAssetMetadata(path, kind, metadata);
    }


    namespace
    {
        constexpr char IndexHeader[] = "# GPLATFORM_ASSET_INDEX 7";

        std::wstring PathFromUtf8(const std::string& value)
        {
            const std::u8string encoded(reinterpret_cast<const char8_t*>(value.data()), value.size());
            return std::filesystem::path(encoded).generic_wstring();
        }

        std::string PathToUtf8(const std::filesystem::path& value)
        {
            const std::u8string encoded = value.generic_u8string();
            return std::string(reinterpret_cast<const char*>(encoded.data()), encoded.size());
        }

        std::wstring PathKey(const std::filesystem::path& path)
        {
            auto key = path.lexically_normal().generic_wstring();
            std::transform(key.begin(), key.end(), key.begin(),
                [](wchar_t value) { return static_cast<wchar_t>(std::towlower(value)); });
            return key;
        }

        std::string AssetIdKey(std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(),
                [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            return value;
        }

        bool IsValidAssetId(const std::string& value)
        {
            if (value.size() != 36) return false;
            for (std::size_t i = 0; i < value.size(); ++i)
            {
                if (i == 8 || i == 13 || i == 18 || i == 23)
                {
                    if (value[i] != '-') return false;
                }
                else
                {
                    const auto ch = static_cast<unsigned char>(value[i]);
                    if (!std::isxdigit(ch)) return false;
                }
            }
            return true;
        }

        bool IsValidSha256(const std::string& value)
        {
            if (value.empty()) return true;
            if (value.size() != 64) return false;
            return std::all_of(value.begin(), value.end(), [](unsigned char ch)
                { return std::isxdigit(ch) != 0; });
        }

        std::shared_ptr<std::mutex> ProjectScanMutex(const std::filesystem::path& canonicalRoot)
        {
            static std::mutex registryMutex;
            static std::unordered_map<std::wstring, std::weak_ptr<std::mutex>> mutexes;
            const auto key = PathKey(canonicalRoot);
            std::lock_guard lock(registryMutex);
            auto& weak = mutexes[key];
            auto shared = weak.lock();
            if (!shared)
            {
                shared = std::make_shared<std::mutex>();
                weak = shared;
            }
            return shared;
        }

        // Legacy pointer-returning lookups retain an immutable generation per
        // calling thread, preventing concurrent scans from invalidating results.
        thread_local std::unordered_map<const AssetRegistry*,
            std::shared_ptr<const AssetRegistrySnapshot>> legacyLookupSnapshots;

        bool IsSafeRelativePath(const std::filesystem::path& path)
        {
            if (path.empty() || path.is_absolute() || path.has_root_name() ||
                path.has_root_directory()) return false;
            const auto normalized = path.lexically_normal();
            if (normalized.empty() || normalized == L".") return false;
            for (const auto& component : normalized)
                if (component == L".." || component == L".") return false;
            return true;
        }

        bool IsWithinDirectory(const std::filesystem::path& directory,
            const std::filesystem::path& candidate)
        {
            const auto relative = candidate.lexically_relative(directory);
            return !relative.empty() && !relative.is_absolute() &&
                *relative.begin() != L"..";
        }

        bool IsAssetRelativePath(const std::filesystem::path& assetDirectory,
            const std::filesystem::path& candidate)
        {
            return IsSafeRelativePath(candidate) &&
                IsWithinDirectory(assetDirectory.lexically_normal(),
                    candidate.lexically_normal());
        }

        std::string ComputeSha256(const std::filesystem::path& path)
        {
            BCRYPT_ALG_HANDLE algorithm = nullptr;
            BCRYPT_HASH_HANDLE hash = nullptr;
            DWORD objectLength = 0, resultLength = 0;
            std::vector<UCHAR> object;
            std::array<UCHAR, 32> digest{};
            if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return {};
            const auto closeAlgorithm = [&] { if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0); };
            if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
                reinterpret_cast<PUCHAR>(&objectLength), sizeof(objectLength), &resultLength, 0) < 0 || objectLength == 0)
            { closeAlgorithm(); return {}; }
            object.resize(objectLength);
            if (BCryptCreateHash(algorithm, &hash, object.data(), objectLength, nullptr, 0, 0) < 0)
            { closeAlgorithm(); return {}; }
            std::ifstream input(path, std::ios::binary);
            if (!input) { BCryptDestroyHash(hash); closeAlgorithm(); return {}; }
            std::array<char, 1024 * 1024> buffer{};
            while (input)
            {
                input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
                const auto count = input.gcount();
                if (count > 0 && BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.data()),
                    static_cast<ULONG>(count), 0) < 0)
                { BCryptDestroyHash(hash); closeAlgorithm(); return {}; }
            }
            if (!input.eof() || BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0)
            { BCryptDestroyHash(hash); closeAlgorithm(); return {}; }
            BCryptDestroyHash(hash);
            closeAlgorithm();
            static constexpr char digits[] = "0123456789abcdef";
            std::string output; output.resize(digest.size() * 2);
            for (std::size_t i = 0; i < digest.size(); ++i)
            { output[i * 2] = digits[digest[i] >> 4]; output[i * 2 + 1] = digits[digest[i] & 0x0f]; }
            return output;
        }

        struct KnownAsset
        {
            std::string id;
            std::filesystem::path relativePath;
            AssetType type = AssetType::Unknown;
            std::uintmax_t sizeBytes = 0;
            std::int64_t modifiedTime = 0;
            AssetMetadata metadata;
        };

        std::string EncodeBytes(const std::vector<std::uint8_t>& bytes)
        {
            static constexpr char digits[] = "0123456789abcdef";
            std::string encoded(bytes.size() * 2, '\0');
            for (std::size_t i = 0; i < bytes.size(); ++i)
            {
                encoded[i * 2] = digits[bytes[i] >> 4];
                encoded[i * 2 + 1] = digits[bytes[i] & 0x0f];
            }
            return encoded;
        }

        bool DecodeBytes(const std::string& encoded, std::vector<std::uint8_t>& bytes)
        {
            if ((encoded.size() & 1U) != 0 || encoded.size() > 128U * 1024U * 1024U) return false;
            const auto digit = [](char value) -> int
            {
                if (value >= '0' && value <= '9') return value - '0';
                if (value >= 'a' && value <= 'f') return value - 'a' + 10;
                if (value >= 'A' && value <= 'F') return value - 'A' + 10;
                return -1;
            };
            bytes.resize(encoded.size() / 2);
            for (std::size_t i = 0; i < bytes.size(); ++i)
            {
                const int high = digit(encoded[i * 2]);
                const int low = digit(encoded[i * 2 + 1]);
                if (high < 0 || low < 0) return false;
                bytes[i] = static_cast<std::uint8_t>((high << 4) | low);
            }
            return true;
        }

        std::string EncodeString(const std::string& value)
        {
            return EncodeBytes(std::vector<std::uint8_t>(value.begin(), value.end()));
        }

        bool DecodeString(std::istringstream& record, std::string& value)
        {
            std::string encoded;
            std::vector<std::uint8_t> bytes;
            if (!(record >> std::quoted(encoded)) || !DecodeBytes(encoded, bytes)) return false;
            value.assign(bytes.begin(), bytes.end());
            return true;
        }

        void WriteEncodedString(std::ostream& file, const std::string& value)
        {
            file << ' ' << std::quoted(EncodeString(value));
        }

        bool ReadMetadataTail(std::istringstream& record, AssetMetadata& metadata, bool extended, bool streamExtended)
        {
            unsigned image = 0, media = 0;
            record >> metadata.duration100ns >> metadata.width >> metadata.height
                >> metadata.frameRateNumerator >> metadata.frameRateDenominator
                >> metadata.audioSampleRate >> metadata.audioChannels >> metadata.audioBitsPerSample
                >> std::quoted(metadata.videoCodec) >> std::quoted(metadata.audioCodec)
                >> image >> media;
            if (!record || image > 1 || media > 1) return false;
            metadata.imageMetadataAvailable = image != 0;
            metadata.mediaMetadataAvailable = media != 0;
            if (!(record >> std::quoted(metadata.sha256)) || !IsValidSha256(metadata.sha256)) return false;
            std::size_t tagCount = 0;
            if (!(record >> tagCount) || tagCount > 4096) return false;
            for (std::size_t i = 0; i < tagCount; ++i)
            {
                std::string key, value;
                if (extended)
                {
                    if (!DecodeString(record, key) || !DecodeString(record, value)) return false;
                }
                else if (!(record >> std::quoted(key) >> std::quoted(value))) return false;
                metadata.metadataTags.emplace_back(std::move(key), std::move(value));
            }
            std::size_t streamCount = 0;
            if (!(record >> streamCount) || streamCount > 4096) return false;
            for (std::size_t i = 0; i < streamCount; ++i)
            {
                MediaStreamMetadata stream{};
                if (!(record >> stream.streamIndex >> std::quoted(stream.majorType) >> std::quoted(stream.codec)
                    >> stream.width >> stream.height >> stream.frameRateNumerator >> stream.frameRateDenominator
                    >> stream.sampleRate >> stream.channels >> stream.bitsPerSample)) return false;
                if (streamExtended)
                {
                    unsigned hdr = 0;
                    if (!(record >> stream.averageBitrate >> stream.channelMask >> stream.duration100ns
                        >> std::quoted(stream.colorPrimaries) >> std::quoted(stream.transferFunction)
                        >> std::quoted(stream.yuvMatrix) >> std::quoted(stream.nominalRange) >> hdr) || hdr > 1)
                        return false;
                    stream.hdrTransfer = hdr != 0;
                }
                metadata.streams.push_back(std::move(stream));
            }
            if (!extended) { record >> std::ws; return record.eof(); }

            std::size_t typedCount = 0;
            if (!(record >> typedCount) || typedCount > 4096) return false;
            for (std::size_t i = 0; i < typedCount; ++i)
            {
                MetadataTag tag{};
                unsigned type = 0;
                if (!DecodeString(record, tag.nameSpace) || !DecodeString(record, tag.key) ||
                    !DecodeString(record, tag.sourceType) || !(record >> type)) return false;
                switch (type)
                {
                case 0:
                {
                    std::string value;
                    if (!DecodeString(record, value)) return false;
                    tag.value = std::move(value);
                    break;
                }
                case 1:
                {
                    std::int64_t value = 0;
                    if (!(record >> value)) return false;
                    tag.value = value;
                    break;
                }
                case 2:
                {
                    std::uint64_t value = 0;
                    if (!(record >> value)) return false;
                    tag.value = value;
                    break;
                }
                case 3:
                {
                    double value = 0;
                    if (!(record >> value)) return false;
                    tag.value = value;
                    break;
                }
                case 4:
                {
                    unsigned value = 0;
                    if (!(record >> value) || value > 1) return false;
                    tag.value = value != 0;
                    break;
                }
                case 5:
                {
                    std::string encoded;
                    std::vector<std::uint8_t> value;
                    if (!(record >> std::quoted(encoded)) || !DecodeBytes(encoded, value)) return false;
                    tag.value = std::move(value);
                    break;
                }
                default: return false;
                }
                if (!DecodeString(record, tag.rawText)) return false;
                metadata.typedMetadataTags.push_back(std::move(tag));
            }

            std::size_t provenanceCount = 0;
            if (!(record >> provenanceCount) || provenanceCount > 8192) return false;
            for (std::size_t i = 0; i < provenanceCount; ++i)
            {
                MetadataFieldProvenance field{};
                unsigned status = 0, hasStream = 0;
                if (!DecodeString(record, field.fieldName) || !DecodeString(record, field.providerId) ||
                    !DecodeString(record, field.sourceNamespace) || !DecodeString(record, field.sourceKey) ||
                    !DecodeString(record, field.rawValue) || !DecodeString(record, field.normalizedValue) ||
                    !DecodeString(record, field.unit) ||
                    !(record >> status >> hasStream >> field.sourceStreamIndex) ||
                    status > static_cast<unsigned>(MetadataFieldStatus::Invalid) || hasStream > 1) return false;
                field.status = static_cast<MetadataFieldStatus>(status);
                field.hasSourceStreamIndex = hasStream != 0;
                metadata.fieldProvenance.push_back(std::move(field));
            }
            record >> std::ws;
            return record.eof();
        }

        void WriteMetadataTail(std::ostream& file, const AssetMetadata& metadata)
        {
            file << ' ' << metadata.duration100ns << ' ' << metadata.width << ' ' << metadata.height
                << ' ' << metadata.frameRateNumerator << ' ' << metadata.frameRateDenominator
                << ' ' << metadata.audioSampleRate << ' ' << metadata.audioChannels
                << ' ' << metadata.audioBitsPerSample << ' ' << std::quoted(metadata.videoCodec)
                << ' ' << std::quoted(metadata.audioCodec) << ' '
                << (metadata.imageMetadataAvailable ? 1 : 0) << ' '
                << (metadata.mediaMetadataAvailable ? 1 : 0) << ' ' << std::quoted(metadata.sha256)
                << ' ' << metadata.metadataTags.size();
            for (const auto& [key, value] : metadata.metadataTags)
            {
                WriteEncodedString(file, key);
                WriteEncodedString(file, value);
            }
            file << ' ' << metadata.streams.size();
            for (const auto& stream : metadata.streams)
                file << ' ' << stream.streamIndex << ' ' << std::quoted(stream.majorType) << ' ' << std::quoted(stream.codec)
                    << ' ' << stream.width << ' ' << stream.height << ' ' << stream.frameRateNumerator
                    << ' ' << stream.frameRateDenominator << ' ' << stream.sampleRate << ' ' << stream.channels
                    << ' ' << stream.bitsPerSample << ' ' << stream.averageBitrate << ' ' << stream.channelMask
                    << ' ' << stream.duration100ns << ' ' << std::quoted(stream.colorPrimaries)
                    << ' ' << std::quoted(stream.transferFunction) << ' ' << std::quoted(stream.yuvMatrix)
                    << ' ' << std::quoted(stream.nominalRange) << ' ' << (stream.hdrTransfer ? 1 : 0);

            file << ' ' << metadata.typedMetadataTags.size();
            for (const auto& tag : metadata.typedMetadataTags)
            {
                WriteEncodedString(file, tag.nameSpace);
                WriteEncodedString(file, tag.key);
                WriteEncodedString(file, tag.sourceType);
                file << ' ' << tag.value.index() << ' ';
                std::visit([&file](const auto& value)
                {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, std::string>)
                        file << std::quoted(EncodeString(value));
                    else if constexpr (std::is_same_v<T, std::vector<std::uint8_t>>)
                        file << std::quoted(EncodeBytes(value));
                    else if constexpr (std::is_same_v<T, bool>)
                        file << (value ? 1 : 0);
                    else if constexpr (std::is_floating_point_v<T>)
                        file << std::setprecision(std::numeric_limits<T>::max_digits10) << value;
                    else
                        file << value;
                }, tag.value);
                WriteEncodedString(file, tag.rawText);
            }
            file << ' ' << metadata.fieldProvenance.size();
            for (const auto& field : metadata.fieldProvenance)
            {
                WriteEncodedString(file, field.fieldName);
                WriteEncodedString(file, field.providerId);
                WriteEncodedString(file, field.sourceNamespace);
                WriteEncodedString(file, field.sourceKey);
                WriteEncodedString(file, field.rawValue);
                WriteEncodedString(file, field.normalizedValue);
                WriteEncodedString(file, field.unit);
                file << ' ' << static_cast<unsigned>(field.status)
                    << ' ' << (field.hasSourceStreamIndex ? 1 : 0) << ' ' << field.sourceStreamIndex;
            }
        }

    }

    const AssetRecord* AssetRegistrySnapshot::FindById(const std::string& id) const noexcept
    {
        try
        {
            const auto found = byId.find(AssetIdKey(id));
            return found == byId.end() || found->second >= assets.size() ? nullptr : &assets[found->second];
        }
        catch (...) { return nullptr; }
    }

    const AssetRecord* AssetRegistrySnapshot::FindByPath(const std::filesystem::path& path) const noexcept
    {
        try
        {
            const auto found = byPath.find(PathKey(path));
            return found == byPath.end() || found->second >= assets.size() ? nullptr : &assets[found->second];
        }
        catch (...) { return nullptr; }
    }

    const std::vector<std::size_t>* AssetRegistrySnapshot::FindBySha256(const std::string& digest) const noexcept
    {
        try
        {
            std::string key = digest;
            for (auto& ch : key)
            {
                const auto value = static_cast<unsigned char>(ch);
                if (!std::isxdigit(value)) return nullptr;
                ch = static_cast<char>(std::tolower(value));
            }
            const auto found = bySha256.find(key);
            return found == bySha256.end() ? nullptr : &found->second;
        }
        catch (...) { return nullptr; }
    }

    bool AssetRegistry::ReplaceContentsFrom(AssetRegistry&& source) noexcept
    {
        if (this == &source) return true;
        try
        {
            std::scoped_lock lock(m_scanMutex, source.m_scanMutex, m_mutex, source.m_mutex);
            m_assets = std::move(source.m_assets);
            m_registryNamespace = std::move(source.m_registryNamespace);
            ++m_generation;
            source.m_assets.clear();
            source.m_registryNamespace = {};
            ++source.m_generation;
            return true;
        }
        catch (...) { return false; }
    }

    void AssetRegistry::Clear()
    {
        std::lock_guard scanLock(m_scanMutex);
        std::unique_lock lock(m_mutex);
        m_assets.clear();
        ++m_generation;
    }

    std::shared_ptr<const AssetRegistrySnapshot> AssetRegistry::CaptureSnapshot() const
    {
        auto snapshot = std::make_shared<AssetRegistrySnapshot>();
        {
            std::shared_lock lock(m_mutex);
            snapshot->generation = m_generation;
            snapshot->registryNamespace = m_registryNamespace;
            snapshot->assets = m_assets;
        }

        snapshot->byId.reserve(snapshot->assets.size());
        snapshot->byPath.reserve(snapshot->assets.size());
        snapshot->bySha256.reserve(snapshot->assets.size());
        for (std::size_t i = 0; i < snapshot->assets.size(); ++i)
        {
            const auto& asset = snapshot->assets[i];
            snapshot->byId.emplace(asset.id, i);
            snapshot->byPath.emplace(PathKey(asset.relativePath), i);

            if (asset.metadata.sha256.size() == 64)
            {
                std::string digest = asset.metadata.sha256;
                bool valid = true;
                for (auto& ch : digest)
                {
                    const auto value = static_cast<unsigned char>(ch);
                    if (!std::isxdigit(value)) { valid = false; break; }
                    ch = static_cast<char>(std::tolower(value));
                }
                if (valid) snapshot->bySha256[digest].push_back(i);
            }
        }
        return snapshot;
    }

    bool AssetRegistry::Scan(const std::filesystem::path& projectRoot, const std::filesystem::path& assetDirectory)
    {
        std::lock_guard scanLock(m_scanMutex);
        try
        {
            if (projectRoot.empty() || !IsSafeRelativePath(assetDirectory)) return false;
            std::error_code rootError;
            const auto canonicalProjectRoot = std::filesystem::canonical(projectRoot, rootError);
            if (rootError || !std::filesystem::is_directory(canonicalProjectRoot)) return false;
            const auto projectMutex = ProjectScanMutex(canonicalProjectRoot);
            std::lock_guard projectLock(*projectMutex);
            const auto normalizedAssetDirectory = assetDirectory.lexically_normal();
            const auto requestedAssetRoot = canonicalProjectRoot / normalizedAssetDirectory;
            std::filesystem::create_directories(requestedAssetRoot, rootError);
            if (rootError) return false;
            const auto root = std::filesystem::canonical(requestedAssetRoot, rootError);
            if (rootError || !IsWithinDirectory(canonicalProjectRoot, root)) return false;
            const auto database = canonicalProjectRoot / L".gplatform-assets";
            std::unordered_map<std::wstring, KnownAsset> known;
            std::unordered_map<std::string, bool> knownIds;
            RegistryNamespace registryNamespace{};
            std::error_code databaseError;
            const bool databaseExists = std::filesystem::exists(database, databaseError);
            if (databaseError) return false;
            if (databaseExists)
            {
                std::ifstream file(database, std::ios::binary);
                if (!file) return false;
                std::string recordLine;
                if (!std::getline(file, recordLine)) return false;

                const std::string previousHeader = "# GPLATFORM_ASSET_INDEX 6";
                const std::string legacyHeader = "# GPLATFORM_ASSET_INDEX 4";
                const std::string intermediateHeader = "# GPLATFORM_ASSET_INDEX 5";
                const bool streamExtended = recordLine == IndexHeader;
                const bool extendedMetadata = streamExtended || recordLine == previousHeader;
                if (extendedMetadata || recordLine == intermediateHeader)
                {
                    if (!std::getline(file, recordLine)) return false;
                    std::istringstream identity(recordLine);
                    if (!(identity >> std::quoted(registryNamespace.projectId.value)) ||
                        !registryNamespace.IsValid()) return false;
                }
                else if (recordLine != legacyHeader)
                {
                    // Unknown or damaged index headers must never silently generate a
                    // new identity and orphan references belonging to this project.
                    return false;
                }

                while (std::getline(file, recordLine))
                {
                    if (recordLine.empty() || recordLine[0] == '#') continue;
                    std::istringstream record(recordLine);
                    std::string path, id;
                    if (!(record >> std::quoted(path) >> std::quoted(id))) return false;
                    const auto storedPath = PathFromUtf8(path);
                    if (!IsAssetRelativePath(normalizedAssetDirectory, storedPath) ||
                        !IsValidAssetId(id)) return false;
                    KnownAsset metadata{};
                    id = AssetIdKey(std::move(id));
                    metadata.id = id;
                    metadata.relativePath = storedPath;
                    record >> std::ws;
                    if (record.peek() != std::char_traits<char>::eof())
                    {
                        unsigned storedType = 0;
                        if (!(record >> storedType >> metadata.sizeBytes >> metadata.modifiedTime) ||
                            storedType > static_cast<unsigned>(AssetType::Video)) return false;
                        metadata.type = static_cast<AssetType>(storedType);
                        record >> std::ws;
                        if (record.peek() != std::char_traits<char>::eof())
                        {
                            if (!ReadMetadataTail(record, metadata.metadata, extendedMetadata, streamExtended))
                                return false;
                        }
                        else if (extendedMetadata) return false;
                    }
                    else if (extendedMetadata) return false;
                    const auto key = PathKey(storedPath);
                    if (!known.emplace(key, std::move(metadata)).second ||
                        !knownIds.emplace(id, true).second) return false;
                }
            }

            // A v4 index predates project identity. Assign one exactly once and
            // persist it in the current v7 index; future scans reuse the persisted value.
            if (!registryNamespace.IsValid())
                registryNamespace.projectId.value = Core::NewGuid();
            if (!registryNamespace.IsValid()) return false;

            std::vector<AssetRecord> discovered;
            std::unordered_map<std::string, bool> assignedIds;
            assignedIds.reserve(knownIds.size());
            for (const auto& [id, unused] : knownIds)
            {
                (void)unused;
                assignedIds.emplace(id, true);
            }
            for (const auto& entry : std::filesystem::recursive_directory_iterator(root))
            {
                std::error_code entryError;
                const auto entryStatus = entry.symlink_status(entryError);
                if (entryError) return false;
                // Symlinks are deliberately excluded. In particular, a symlinked
                // regular file must not make Scan index bytes outside the asset root.
                if (std::filesystem::is_symlink(entryStatus)) continue;
                if (!std::filesystem::is_regular_file(entryStatus)) continue;
                const auto canonicalEntry = std::filesystem::canonical(entry.path(), entryError);
                if (entryError || !IsWithinDirectory(root, canonicalEntry)) return false;
                const auto relative = std::filesystem::relative(canonicalEntry, canonicalProjectRoot, entryError);
                if (entryError || !IsAssetRelativePath(normalizedAssetDirectory, relative)) return false;
                const auto key = PathKey(relative);
                const auto it = known.find(key);
                std::error_code metadataError;
                const auto size = entry.file_size(metadataError);
                const auto safeSize = metadataError ? (it == known.end() ? 0 : it->second.sizeBytes) : size;
                metadataError.clear();
                const auto modified = entry.last_write_time(metadataError);
                const auto timestamp = metadataError
                    ? (it == known.end() ? 0 : it->second.modifiedTime)
                    : static_cast<std::int64_t>(modified.time_since_epoch().count());
                const auto detectedType = DetectAssetType(relative);
                const auto assetType = detectedType != AssetType::Unknown ? detectedType
                    : (it == known.end() ? AssetType::Unknown : it->second.type);

                AssetMetadata assetMetadata{};
                const bool unchanged = it != known.end() &&
                    it->second.sizeBytes == safeSize && it->second.modifiedTime == timestamp;
                if (unchanged && (it->second.metadata.imageMetadataAvailable || it->second.metadata.mediaMetadataAvailable) &&
                    !it->second.metadata.fieldProvenance.empty())
                    assetMetadata = it->second.metadata;
                else if (assetType == AssetType::Texture || assetType == AssetType::Audio ||
                    assetType == AssetType::Video)
                {
                    const auto mediaKind = assetType == AssetType::Texture ? MediaKind::Image :
                        assetType == AssetType::Audio ? MediaKind::Audio : MediaKind::Video;
                    MetadataExtractionRequest request{};
                    request.sourcePath = entry.path();
                    request.declaredKind = mediaKind;
                    auto extraction = ExtractMetadata(request);
                    if (extraction.HasUsableMetadata())
                        assetMetadata = std::move(extraction.metadata);
                }
                // AssetRegistry is the sole content-identity owner and hashes current bytes.
                assetMetadata.sha256 = ComputeSha256(entry.path());

                std::string assetId;
                if (it != known.end())
                    assetId = it->second.id;
                else
                {
                    do { assetId = AssetIdKey(Core::NewGuid()); }
                    while (!IsValidAssetId(assetId) || assignedIds.find(assetId) != assignedIds.end());
                    assignedIds.emplace(assetId, true);
                }
                discovered.push_back({std::move(assetId), relative, assetType, safeSize,
                    timestamp, std::move(assetMetadata)});
            }

            // Canonical ordering makes the persistent index byte-stable across
            // rescans, which is required for transaction post-image verification.
            std::sort(discovered.begin(), discovered.end(),
                [](const AssetRecord& left, const AssetRecord& right)
                {
                    return left.relativePath.generic_wstring() < right.relativePath.generic_wstring();
                });

            const auto temporary = projectRoot / (L".gplatform-assets." +
                std::filesystem::path(Core::NewGuid()).wstring() + L".tmp");
            {
                std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
                if (!file) return false;
                file << IndexHeader << '\n'
                    << std::quoted(registryNamespace.projectId.value) << '\n';
                std::unordered_map<std::wstring, bool> writtenPaths;
                for (const auto& asset : discovered)
                {
                    const std::string encodedPath = PathToUtf8(asset.relativePath);
                    file << std::quoted(encodedPath) << ' ' << std::quoted(asset.id) << ' '
                        << static_cast<unsigned>(asset.type) << ' ' << asset.sizeBytes << ' '
                        << asset.modifiedTime;
                    WriteMetadataTail(file, asset.metadata);
                    file << '\n';
                    writtenPaths.emplace(PathKey(asset.relativePath), true);
                }
                // Keep path-to-GUID tombstones so restoring a trashed file to its
                // original location preserves its identifier and cached metadata.
                // Sort unordered-map keys so every scan produces deterministic bytes.
                std::vector<std::wstring> tombstonePaths;
                tombstonePaths.reserve(known.size());
                for (const auto& [storedPath, metadata] : known)
                {
                    (void)metadata;
                    if (writtenPaths.find(storedPath) == writtenPaths.end())
                        tombstonePaths.push_back(storedPath);
                }
                std::sort(tombstonePaths.begin(), tombstonePaths.end());
                for (const auto& storedPath : tombstonePaths)
                {
                    const auto& metadata = known.at(storedPath);
                    const std::string encodedPath = PathToUtf8(metadata.relativePath);
                    file << std::quoted(encodedPath) << ' ' << std::quoted(metadata.id) << ' '
                        << static_cast<unsigned>(metadata.type) << ' ' << metadata.sizeBytes << ' '
                        << metadata.modifiedTime;
                    WriteMetadataTail(file, metadata.metadata);
                    file << '\n';
                }
                file.flush();
                if (!file) {
                    file.close();
                    std::error_code cleanup;
                    std::filesystem::remove(temporary, cleanup);
                    return false;
                }
            }
            if (!MoveFileExW(temporary.c_str(), database.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                std::error_code cleanup;
                std::filesystem::remove(temporary, cleanup);
                return false;
            }
            {
                std::unique_lock lock(m_mutex);
                m_assets = std::move(discovered);
                m_registryNamespace = registryNamespace;
                ++m_generation;
            }
            return true;
        }
        catch (...) { return false; }
    }

    const AssetRecord* AssetRegistry::FindById(const std::string& id) const noexcept
    {
        try
        {
            auto snapshot = CaptureSnapshot();
            const auto* result = snapshot->FindById(id);
            legacyLookupSnapshots[this] = std::move(snapshot);
            return result;
        }
        catch (...) { return nullptr; }
    }

    const AssetRecord* AssetRegistry::FindByPath(const std::filesystem::path& path) const
    {
        try
        {
            auto snapshot = CaptureSnapshot();
            const auto* result = snapshot->FindByPath(path);
            legacyLookupSnapshots[this] = std::move(snapshot);
            return result;
        }
        catch (...) { return nullptr; }
    }

    std::vector<AssetRecord> AssetRegistry::QueryAssets(const AssetQuery& query) const
    {
        const auto fold = [](std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(),
                [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            return value;
        };
        const std::string needle = fold(query.searchText);
        std::vector<AssetRecord> result;
        const auto snapshot = CaptureSnapshot();
        result.reserve(snapshot->assets.size());
        for (const auto& asset : snapshot->assets)
        {
            if (query.type != AssetType::Unknown && asset.type != query.type) continue;
            if (!needle.empty())
            {
                std::string searchable = PathToUtf8(asset.relativePath);
                if (fold(std::move(searchable)).find(needle) == std::string::npos) continue;
            }
            result.push_back(asset);
        }

        const auto compare = [&](const AssetRecord& left, const AssetRecord& right)
        {
            int order = 0;
            switch (query.sortBy)
            {
            case AssetSortField::Name:
            {
                const auto leftName = fold(PathToUtf8(left.relativePath.filename()));
                const auto rightName = fold(PathToUtf8(right.relativePath.filename()));
                order = leftName < rightName ? -1 : (leftName > rightName ? 1 : 0);
                break;
            }
            case AssetSortField::Type:
                order = static_cast<unsigned>(left.type) < static_cast<unsigned>(right.type) ? -1 :
                    (static_cast<unsigned>(left.type) > static_cast<unsigned>(right.type) ? 1 : 0);
                break;
            case AssetSortField::Size:
                order = left.sizeBytes < right.sizeBytes ? -1 : (left.sizeBytes > right.sizeBytes ? 1 : 0);
                break;
            case AssetSortField::ModifiedTime:
                order = left.modifiedTime < right.modifiedTime ? -1 :
                    (left.modifiedTime > right.modifiedTime ? 1 : 0);
                break;
            case AssetSortField::Duration:
                order = left.metadata.duration100ns < right.metadata.duration100ns ? -1 :
                    (left.metadata.duration100ns > right.metadata.duration100ns ? 1 : 0);
                break;
            }
            if (order == 0)
            {
                const auto leftPath = PathToUtf8(left.relativePath);
                const auto rightPath = PathToUtf8(right.relativePath);
                order = leftPath < rightPath ? -1 : (leftPath > rightPath ? 1 : 0);
            }
            return query.descending ? order > 0 : order < 0;
        };
        std::stable_sort(result.begin(), result.end(), compare);
        return result;
    }

    std::vector<AssetRecord> AssetRegistry::FindDuplicatesBySha256(const std::string& assetId) const
    {
        const auto snapshot = CaptureSnapshot();
        const auto* selected = snapshot->FindById(assetId);
        if (!selected || selected->metadata.sha256.size() != 64) return {};
        std::string digest = selected->metadata.sha256;
        for (auto& ch : digest)
        {
            const auto value = static_cast<unsigned char>(ch);
            if (!std::isxdigit(value)) return {};
            ch = static_cast<char>(std::tolower(value));
        }
        const auto* matches = snapshot->FindBySha256(digest);
        if (!matches) return {};
        std::vector<AssetRecord> duplicates;
        for (const auto index : *matches)
            if (index < snapshot->assets.size() && snapshot->assets[index].id != selected->id)
                duplicates.push_back(snapshot->assets[index]);
        return duplicates;
    }

    std::shared_ptr<std::vector<std::byte>> AssetRegistry::LoadBytesById(
        const std::string& id, const std::filesystem::path& projectRoot,
        Core::ResourceManager& resources) const
    {
        const auto snapshot = CaptureSnapshot();
        const auto* asset = snapshot->FindById(id);
        if (!asset || projectRoot.empty() || !IsSafeRelativePath(asset->relativePath)) return {};
        std::error_code pathError;
        const auto canonicalRoot = std::filesystem::canonical(projectRoot, pathError);
        if (pathError) return {};
        const auto canonicalAsset = std::filesystem::canonical(canonicalRoot / asset->relativePath, pathError);
        if (pathError || !IsWithinDirectory(canonicalRoot, canonicalAsset) ||
            !std::filesystem::is_regular_file(canonicalAsset)) return {};
        const auto absolutePath = canonicalAsset;
        return resources.Load<std::vector<std::byte>>(absolutePath,
            [](const std::filesystem::path& path)
            {
                std::ifstream input(path, std::ios::binary | std::ios::ate);
                if (!input) return std::shared_ptr<std::vector<std::byte>>{};
                const auto end = input.tellg();
                if (end < 0) return std::shared_ptr<std::vector<std::byte>>{};
                auto bytes = std::make_shared<std::vector<std::byte>>(static_cast<std::size_t>(end));
                input.seekg(0, std::ios::beg);
                if (!bytes->empty())
                    input.read(reinterpret_cast<char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
                if (!input && !bytes->empty()) return std::shared_ptr<std::vector<std::byte>>{};
                return bytes;
            });
    }
}
