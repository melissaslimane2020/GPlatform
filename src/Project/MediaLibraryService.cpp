#include "GPlatform/Project/MediaLibraryService.hpp"
#include <algorithm>
#include <cctype>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <utility>
#include <system_error>

namespace GPlatform::Project
{
    namespace
    {
        bool IsSafeLeaf(const std::filesystem::path& value)
        {
            if (value.empty() || value.has_parent_path() || value == "." || value == "..")
                return false;
            const auto text = value.native();
            return text.find_first_of(L"\\/:") == std::filesystem::path::string_type::npos;
        }
    }

    MediaLibraryService::MediaLibraryService(std::filesystem::path projectRoot,
        std::filesystem::path assetDirectory, AssetRegistry& registry)
        : m_projectRoot(std::filesystem::absolute(std::move(projectRoot)).lexically_normal()),
          m_assetRoot((m_projectRoot / std::move(assetDirectory)).lexically_normal()),
          m_trashRoot(m_projectRoot / L".gplatform-trash"), m_registry(registry)
    {
    }

    bool MediaLibraryService::IsWithin(const std::filesystem::path& path,
        const std::filesystem::path& parent) const
    {
        std::error_code error;
        const auto candidate = std::filesystem::weakly_canonical(path, error);
        if (error) return false;
        const auto base = std::filesystem::weakly_canonical(parent, error);
        if (error) return false;
        auto childIt = candidate.begin();
        auto parentIt = base.begin();
        for (; parentIt != base.end(); ++parentIt, ++childIt)
        {
            if (childIt == candidate.end()) return false;
#ifdef _WIN32
            auto left = childIt->wstring(), right = parentIt->wstring();
            std::transform(left.begin(), left.end(), left.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
            std::transform(right.begin(), right.end(), right.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
            if (left != right) return false;
#else
            if (*childIt != *parentIt) return false;
#endif
        }
        return true;
    }

    bool MediaLibraryService::Refresh(std::string& error)
    {
        if (!IsWithin(m_assetRoot, m_projectRoot))
        {
            error = "Configured asset directory escapes the project root.";
            return false;
        }
        if (!m_registry.Scan(m_projectRoot, m_assetRoot.lexically_relative(m_projectRoot)))
        {
            error = "Asset registry refresh failed after filesystem operation.";
            return false;
        }
        return true;
    }

    bool MediaLibraryService::ResolveAsset(const std::string& id,
        std::filesystem::path& absolute, std::filesystem::path& relative) const
    {
        const auto* record = m_registry.FindById(id);
        if (!record) return false;
        relative = record->relativePath.lexically_normal();
        absolute = (m_projectRoot / relative).lexically_normal();
        return IsWithin(m_assetRoot, m_projectRoot) && IsWithin(absolute, m_assetRoot) &&
            std::filesystem::is_regular_file(absolute);
    }

    std::filesystem::path MediaLibraryService::UniquePath(
        const std::filesystem::path& directory, const std::filesystem::path& filename,
        std::error_code& error) const
    {
        auto candidate = directory / filename;
        if (!std::filesystem::exists(candidate, error))
            return error ? std::filesystem::path{} : candidate;
        if (error) return {};
        const auto stem = filename.stem().wstring();
        const auto extension = filename.extension().wstring();
        for (std::uint32_t suffix = 2; suffix != 0; ++suffix)
        {
            candidate = directory / (stem + L" (" + std::to_wstring(suffix) + L")" + extension);
            error.clear();
            if (!std::filesystem::exists(candidate, error))
                return error ? std::filesystem::path{} : candidate;
            if (error) return {};
        }
        return {};
    }

    MediaOperationResult MediaLibraryService::Import(const std::filesystem::path& source)
    {
        std::error_code error;
        if (!IsWithin(m_assetRoot, m_projectRoot))
            return {false, {}, "Configured asset directory escapes the project root."};
        if (!std::filesystem::is_regular_file(source, error) || error)
            return {false, {}, "Import source is not a readable regular file."};
        std::filesystem::create_directories(m_assetRoot, error);
        if (error) return {false, {}, error.message()};
        if (IsWithin(source, m_assetRoot))
            return {false, {}, "Source is already inside the project asset library."};
        const auto destination = UniquePath(m_assetRoot, source.filename(), error);
        if (destination.empty() || error) return {false, {}, error ? error.message() : "No safe destination name available."};
        if (!std::filesystem::copy_file(source, destination, std::filesystem::copy_options::none, error) || error)
            return {false, {}, error ? error.message() : "Import copy failed."};
        std::string refreshError;
        if (!Refresh(refreshError))
        {
            std::filesystem::remove(destination, error);
            return {false, {}, refreshError};
        }
        return {true, destination, {}};
    }

    MediaOperationResult MediaLibraryService::Rename(const std::string& assetId,
        const std::filesystem::path& newName)
    {
        if (!IsSafeLeaf(newName)) return {false, {}, "Rename requires a single safe filename."};
        std::filesystem::path source, relative;
        if (!ResolveAsset(assetId, source, relative)) return {false, {}, "Asset was not found in the project library."};
        const auto destination = source.parent_path() / newName;
        std::error_code error;
        if (std::filesystem::exists(destination, error) || error)
            return {false, {}, error ? error.message() : "Destination already exists."};
        std::filesystem::rename(source, destination, error);
        if (error) return {false, {}, error.message()};
        std::string refreshError;
        if (!Refresh(refreshError))
        {
            std::error_code rollback;
            std::filesystem::rename(destination, source, rollback);
            return {false, {}, refreshError + (rollback ? " Rollback failed: " + rollback.message() : "")};
        }
        return {true, destination, {}};
    }

    MediaOperationResult MediaLibraryService::Move(const std::string& assetId,
        const std::filesystem::path& destinationDirectory)
    {
        std::filesystem::path source, relative;
        if (!ResolveAsset(assetId, source, relative)) return {false, {}, "Asset was not found in the project library."};
        const auto directory = (m_projectRoot / destinationDirectory).lexically_normal();
        if (!IsWithin(directory, m_assetRoot)) return {false, {}, "Move destination must remain inside the asset library."};
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        if (error) return {false, {}, error.message()};
        const auto destination = directory / source.filename();
        if (std::filesystem::exists(destination, error) || error)
            return {false, {}, error ? error.message() : "Destination already exists."};
        std::filesystem::rename(source, destination, error);
        if (error) return {false, {}, error.message()};
        std::string refreshError;
        if (!Refresh(refreshError))
        {
            std::error_code rollback;
            std::filesystem::rename(destination, source, rollback);
            return {false, {}, refreshError + (rollback ? " Rollback failed: " + rollback.message() : "")};
        }
        return {true, destination, {}};
    }

    MediaOperationResult MediaLibraryService::Copy(const std::string& assetId,
        const std::filesystem::path& destinationDirectory)
    {
        std::filesystem::path source, relative;
        if (!ResolveAsset(assetId, source, relative)) return {false, {}, "Asset was not found in the project library."};
        const auto directory = (m_projectRoot / destinationDirectory).lexically_normal();
        if (!IsWithin(directory, m_assetRoot)) return {false, {}, "Copy destination must remain inside the asset library."};
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        if (error) return {false, {}, error.message()};
        const auto destination = UniquePath(directory, source.filename(), error);
        if (destination.empty() || error) return {false, {}, error ? error.message() : "No safe destination name available."};
        if (!std::filesystem::copy_file(source, destination, std::filesystem::copy_options::none, error) || error)
            return {false, {}, error ? error.message() : "Copy failed."};
        std::string refreshError;
        if (!Refresh(refreshError))
        {
            std::filesystem::remove(destination, error);
            return {false, {}, refreshError};
        }
        return {true, destination, {}};
    }

    MediaOperationResult MediaLibraryService::Trash(const std::string& assetId)
    {
        if (!IsWithin(m_assetRoot, m_projectRoot) || !IsWithin(m_trashRoot, m_projectRoot))
            return {false, {}, "Asset or trash directory escapes the project root."};
        std::filesystem::path source, relative;
        if (!ResolveAsset(assetId, source, relative)) return {false, {}, "Asset was not found in the project library."};
        const auto entryDirectory = m_trashRoot / assetId;
        std::error_code error;
        if (std::filesystem::exists(entryDirectory, error) || error)
            return {false, {}, error ? error.message() : "A trash entry already exists for this asset."};
        std::filesystem::create_directories(entryDirectory, error);
        if (error) return {false, {}, error.message()};
        const auto destination = entryDirectory / source.filename();
        std::filesystem::rename(source, destination, error);
        if (error)
        {
            const auto message = error.message();
            std::error_code cleanup;
            std::filesystem::remove_all(entryDirectory, cleanup);
            return {false, {}, message};
        }
        {
            std::ofstream origin(entryDirectory / L".origin", std::ios::binary | std::ios::trunc);
            const auto encoded = relative.generic_u8string();
            if (!origin || !origin.write(reinterpret_cast<const char*>(encoded.data()),
                static_cast<std::streamsize>(encoded.size())))
            {
                std::error_code rollback;
                std::filesystem::rename(destination, source, rollback);
                std::filesystem::remove_all(entryDirectory, rollback);
                return {false, {}, "Could not persist trash restore metadata."};
            }
        }
        std::string refreshError;
        if (!Refresh(refreshError)) return {false, {}, refreshError};
        return {true, destination, {}};
    }

    std::vector<TrashRecord> MediaLibraryService::ListTrash(std::string& error) const
    {
        std::vector<TrashRecord> records;
        error.clear();
        if (!IsWithin(m_trashRoot, m_projectRoot))
        {
            error = "Configured trash directory escapes the project root.";
            return records;
        }

        std::error_code iterationError;
        if (!std::filesystem::exists(m_trashRoot, iterationError))
        {
            if (iterationError) error = iterationError.message();
            return records;
        }

        std::filesystem::directory_iterator iterator(m_trashRoot, iterationError);
        const std::filesystem::directory_iterator end;
        while (!iterationError && iterator != end)
        {
            const auto entryDirectory = iterator->path();
            std::error_code entryError;
            if (iterator->is_directory(entryError) && !entryError &&
                IsWithin(entryDirectory, m_trashRoot))
            {
                const auto id = entryDirectory.filename().string();
                if (!id.empty() && IsSafeLeaf(entryDirectory.filename()))
                {
                    std::ifstream origin(entryDirectory / L".origin", std::ios::binary);
                    if (origin)
                    {
                        std::string encoded((std::istreambuf_iterator<char>(origin)),
                            std::istreambuf_iterator<char>());
                        const std::u8string utf8(reinterpret_cast<const char8_t*>(encoded.data()), encoded.size());
                        const auto relative = std::filesystem::path(utf8).lexically_normal();
                        const auto destination = (m_projectRoot / relative).lexically_normal();
                        if (!encoded.empty() && IsWithin(destination, m_assetRoot))
                        {
                            for (const auto& item : std::filesystem::directory_iterator(entryDirectory, entryError))
                            {
                                if (entryError) break;
                                if (!item.is_regular_file(entryError) || entryError ||
                                    item.path().filename() == L".origin") continue;
                                const auto size = item.file_size(entryError);
                                if (entryError) { entryError.clear(); continue; }
                                records.push_back({id, relative, item.path(), size});
                            }
                        }
                    }
                }
            }
            iterator.increment(iterationError);
        }
        if (iterationError) error = iterationError.message();
        std::sort(records.begin(), records.end(), [](const TrashRecord& left, const TrashRecord& right)
        {
            return left.assetId < right.assetId;
        });
        return records;
    }

    MediaOperationResult MediaLibraryService::Restore(const std::string& assetId)
    {
        if (!IsSafeLeaf(std::filesystem::path(assetId)))
            return {false, {}, "Invalid trash entry identifier."};
        if (!IsWithin(m_assetRoot, m_projectRoot))
            return {false, {}, "Configured asset directory escapes the project root."};
        const auto entryDirectory = m_trashRoot / assetId;
        if (!IsWithin(entryDirectory, m_trashRoot))
            return {false, {}, "Trash entry path escapes the trash directory."};
        const auto originFile = entryDirectory / L".origin";
        std::ifstream origin(originFile, std::ios::binary);
        if (!origin) return {false, {}, "Trash entry or restore metadata was not found."};
        std::string encoded((std::istreambuf_iterator<char>(origin)), std::istreambuf_iterator<char>());
        const std::u8string utf8(reinterpret_cast<const char8_t*>(encoded.data()), encoded.size());
        const auto relative = std::filesystem::path(utf8).lexically_normal();
        const auto destination = (m_projectRoot / relative).lexically_normal();
        if (!IsWithin(destination, m_assetRoot)) return {false, {}, "Stored restore path escapes the asset library."};
        std::error_code error;
        if (std::filesystem::exists(destination, error) || error)
            return {false, {}, error ? error.message() : "Original path is occupied; restore will not overwrite it."};
        std::filesystem::create_directories(destination.parent_path(), error);
        if (error) return {false, {}, error.message()};
        std::filesystem::path trashed;
        for (const auto& entry : std::filesystem::directory_iterator(entryDirectory, error))
            if (entry.is_regular_file() && entry.path().filename() != L".origin") { trashed = entry.path(); break; }
        if (error || trashed.empty()) return {false, {}, error ? error.message() : "Trashed file is missing."};
        std::filesystem::rename(trashed, destination, error);
        if (error) return {false, {}, error.message()};
        std::filesystem::remove_all(entryDirectory, error);
        std::string refreshError;
        if (!Refresh(refreshError)) return {false, {}, refreshError};
        return {true, destination, {}};
    }
}
