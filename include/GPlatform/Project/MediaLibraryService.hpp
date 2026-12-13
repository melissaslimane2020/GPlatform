#pragma once

#include "GPlatform/Project/AssetRegistry.hpp"
#include <filesystem>
#include <string>

namespace GPlatform::Project
{
    struct TrashRecord
    {
        std::string assetId;
        std::filesystem::path originalRelativePath;
        std::filesystem::path trashedPath;
        std::uintmax_t sizeBytes = 0;
    };

    struct MediaOperationResult
    {
        bool success = false;
        std::filesystem::path path;
        std::string error;
        explicit operator bool() const noexcept { return success; }
    };

    // Project-scoped file operations. Every destination is constrained to the
    // project asset directory and every copy uses no-overwrite semantics.
    class MediaLibraryService final
    {
    public:
        MediaLibraryService(std::filesystem::path projectRoot,
            std::filesystem::path assetDirectory, AssetRegistry& registry);

        [[nodiscard]] MediaOperationResult Import(const std::filesystem::path& source);
        [[nodiscard]] MediaOperationResult Rename(const std::string& assetId,
            const std::filesystem::path& newName);
        [[nodiscard]] MediaOperationResult Move(const std::string& assetId,
            const std::filesystem::path& destinationDirectory);
        [[nodiscard]] MediaOperationResult Copy(const std::string& assetId,
            const std::filesystem::path& destinationDirectory);
        [[nodiscard]] MediaOperationResult Trash(const std::string& assetId);
        // Reads the on-disk trash manifest. Results survive editor restarts.
        [[nodiscard]] std::vector<TrashRecord> ListTrash(std::string& error) const;
        [[nodiscard]] MediaOperationResult Restore(const std::string& assetId);

    private:
        [[nodiscard]] bool Refresh(std::string& error);
        [[nodiscard]] bool ResolveAsset(const std::string& id,
            std::filesystem::path& absolute, std::filesystem::path& relative) const;
        [[nodiscard]] bool IsWithin(const std::filesystem::path& path,
            const std::filesystem::path& parent) const;
        [[nodiscard]] std::filesystem::path UniquePath(
            const std::filesystem::path& directory,
            const std::filesystem::path& filename, std::error_code& error) const;

        std::filesystem::path m_projectRoot;
        std::filesystem::path m_assetRoot;
        std::filesystem::path m_trashRoot;
        AssetRegistry& m_registry;
    };
}
