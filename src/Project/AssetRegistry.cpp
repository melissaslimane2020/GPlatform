#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Project/MediaMetadataExtractor.hpp"
#include "GPlatform/Core/Guid.hpp"
#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <unordered_map>
#include <utility>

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

    namespace
    {
        constexpr char IndexHeader[] = "# GPLATFORM_ASSET_INDEX 2";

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

        struct KnownAsset
        {
            std::string id;
            AssetType type = AssetType::Unknown;
            std::uintmax_t sizeBytes = 0;
            std::int64_t modifiedTime = 0;
            AssetMetadata metadata;
        };

        void ReadMetadataTail(std::istringstream& record, AssetMetadata& metadata)
        {
            unsigned image = 0, media = 0;
            record >> metadata.duration100ns >> metadata.width >> metadata.height
                >> metadata.frameRateNumerator >> metadata.frameRateDenominator
                >> metadata.audioSampleRate >> metadata.audioChannels >> metadata.audioBitsPerSample
                >> std::quoted(metadata.videoCodec) >> std::quoted(metadata.audioCodec)
                >> image >> media;
            if (record) {
                metadata.imageMetadataAvailable = image != 0;
                metadata.mediaMetadataAvailable = media != 0;
            }
        }

        void WriteMetadataTail(std::ostream& file, const AssetMetadata& metadata)
        {
            file << ' ' << metadata.duration100ns << ' ' << metadata.width << ' ' << metadata.height
                << ' ' << metadata.frameRateNumerator << ' ' << metadata.frameRateDenominator
                << ' ' << metadata.audioSampleRate << ' ' << metadata.audioChannels
                << ' ' << metadata.audioBitsPerSample << ' ' << std::quoted(metadata.videoCodec)
                << ' ' << std::quoted(metadata.audioCodec) << ' '
                << (metadata.imageMetadataAvailable ? 1 : 0) << ' '
                << (metadata.mediaMetadataAvailable ? 1 : 0);
        }
    }

    bool AssetRegistry::Scan(const std::filesystem::path& projectRoot, const std::filesystem::path& assetDirectory)
    {
        try
        {
            const auto root = projectRoot / assetDirectory;
            std::filesystem::create_directories(root);
            const auto database = projectRoot / L".gplatform-assets";
            std::unordered_map<std::wstring, KnownAsset> known;
            {
                std::ifstream file(database, std::ios::binary);
                std::string recordLine;
                while (std::getline(file, recordLine))
                {
                    if (recordLine.empty() || recordLine[0] == '#') continue;
                    std::istringstream record(recordLine);
                    std::string path, id;
                    if (!(record >> std::quoted(path) >> std::quoted(id))) continue;
                    KnownAsset metadata{};
                    metadata.id = id;
                    unsigned storedType = 0;
                    if (record >> storedType >> metadata.sizeBytes >> metadata.modifiedTime) {
                        metadata.type = storedType <= static_cast<unsigned>(AssetType::Video)
                            ? static_cast<AssetType>(storedType) : AssetType::Unknown;
                        ReadMetadataTail(record, metadata.metadata);
                    }
                    known.insert_or_assign(PathFromUtf8(path), std::move(metadata));
                }
            }

            std::vector<AssetRecord> discovered;
            for (const auto& entry : std::filesystem::recursive_directory_iterator(root))
            {
                if (!entry.is_regular_file()) continue;
                const auto relative = std::filesystem::relative(entry.path(), projectRoot);
                const auto key = relative.generic_wstring();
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
                if (unchanged && (it->second.metadata.imageMetadataAvailable ||
                    it->second.metadata.mediaMetadataAvailable))
                    assetMetadata = it->second.metadata;
                else if (assetType == AssetType::Texture || assetType == AssetType::Audio ||
                    assetType == AssetType::Video)
                    (void)ExtractAssetMetadata(entry.path(), assetType, assetMetadata);

                discovered.push_back({it == known.end() ? Core::NewGuid() : it->second.id,
                    relative, assetType, safeSize, timestamp, std::move(assetMetadata)});
            }

            const auto temporary = projectRoot / (L".gplatform-assets." +
                std::filesystem::path(Core::NewGuid()).wstring() + L".tmp");
            {
                std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
                if (!file) return false;
                file << IndexHeader << '\n';
                std::unordered_map<std::wstring, bool> writtenPaths;
                for (const auto& asset : discovered)
                {
                    const std::string encodedPath = PathToUtf8(asset.relativePath);
                    file << std::quoted(encodedPath) << ' ' << std::quoted(asset.id) << ' '
                        << static_cast<unsigned>(asset.type) << ' ' << asset.sizeBytes << ' '
                        << asset.modifiedTime;
                    WriteMetadataTail(file, asset.metadata);
                    file << '\n';
                    writtenPaths.emplace(asset.relativePath.generic_wstring(), true);
                }
                // Keep path-to-GUID tombstones so restoring a trashed file to its
                // original location preserves its identifier and cached metadata.
                for (const auto& [storedPath, metadata] : known)
                {
                    if (writtenPaths.find(storedPath) != writtenPaths.end()) continue;
                    const std::string encodedPath = PathToUtf8(std::filesystem::path(storedPath));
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
            m_assets = std::move(discovered);
            return true;
        }
        catch (...) { return false; }
    }

    const AssetRecord* AssetRegistry::FindById(const std::string& id) const noexcept
    {
        for (const auto& asset : m_assets) if (asset.id == id) return &asset;
        return nullptr;
    }

    const AssetRecord* AssetRegistry::FindByPath(const std::filesystem::path& path) const
    {
        const auto normalized = path.lexically_normal();
        for (const auto& asset : m_assets)
            if (asset.relativePath.lexically_normal() == normalized) return &asset;
        return nullptr;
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
        result.reserve(m_assets.size());
        for (const auto& asset : m_assets)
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
            bool less = false;
            switch (query.sortBy)
            {
            case AssetSortField::Name:
                less = fold(PathToUtf8(left.relativePath.filename())) <
                    fold(PathToUtf8(right.relativePath.filename()));
                break;
            case AssetSortField::Type:
                less = static_cast<unsigned>(left.type) < static_cast<unsigned>(right.type);
                break;
            case AssetSortField::Size:
                less = left.sizeBytes < right.sizeBytes;
                break;
            case AssetSortField::ModifiedTime:
                less = left.modifiedTime < right.modifiedTime;
                break;
            case AssetSortField::Duration:
                less = left.metadata.duration100ns < right.metadata.duration100ns;
                break;
            }
            const auto equivalent = [&]()
            {
                switch (query.sortBy)
                {
                case AssetSortField::Name:
                    return fold(PathToUtf8(left.relativePath.filename())) ==
                        fold(PathToUtf8(right.relativePath.filename()));
                case AssetSortField::Type: return left.type == right.type;
                case AssetSortField::Size: return left.sizeBytes == right.sizeBytes;
                case AssetSortField::ModifiedTime: return left.modifiedTime == right.modifiedTime;
                case AssetSortField::Duration:
                    return left.metadata.duration100ns == right.metadata.duration100ns;
                }
                return false;
            }();
            if (equivalent) less = PathToUtf8(left.relativePath) < PathToUtf8(right.relativePath);
            return query.descending ? !less && !equivalent : less;
        };
        std::stable_sort(result.begin(), result.end(), compare);
        return result;
    }

    std::shared_ptr<std::vector<std::byte>> AssetRegistry::LoadBytesById(
        const std::string& id, const std::filesystem::path& projectRoot,
        Core::ResourceManager& resources) const
    {
        const auto* asset = FindById(id);
        if (!asset || projectRoot.empty()) return {};
        const auto absolutePath = projectRoot / asset->relativePath;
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
