#include "GPlatform/Editor/ThemeRepository.hpp"
#include "GPlatform/Core/Guid.hpp"
#include "GPlatform/Editor/ThemePreviewSession.hpp"

#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <map>
#include <sstream>
#include <system_error>
#include <utility>

namespace GPlatform::Editor
{
    namespace
    {
        std::int64_t NowSeconds() noexcept
        {
            return std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
        }

        bool IsSafeId(std::string_view id) noexcept
        {
            if (id.size() != 32) return false;
            for (const unsigned char ch : id)
                if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ||
                    (ch >= 'A' && ch <= 'F'))) return false;
            return true;
        }

        std::string HexEncode(std::string_view value)
        {
            static constexpr char digits[] = "0123456789ABCDEF";
            std::string result;
            result.reserve(value.size() * 2);
            for (const unsigned char ch : value)
            {
                result.push_back(digits[ch >> 4]);
                result.push_back(digits[ch & 15]);
            }
            return result;
        }

        bool HexDecode(std::string_view value, std::string& result)
        {
            if (value.size() % 2 != 0) return false;
            const auto nibble = [](char ch) -> int {
                if (ch >= '0' && ch <= '9') return ch - '0';
                if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
                if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
                return -1;
            };
            std::string decoded;
            decoded.reserve(value.size() / 2);
            for (std::size_t i = 0; i < value.size(); i += 2)
            {
                const int high = nibble(value[i]), low = nibble(value[i + 1]);
                if (high < 0 || low < 0) return false;
                decoded.push_back(static_cast<char>((high << 4) | low));
            }
            result = std::move(decoded);
            return true;
        }

        bool AtomicWrite(const std::filesystem::path& path, std::string_view contents)
        {
            if (path.empty()) return false;
            std::error_code error;
            std::filesystem::create_directories(path.parent_path(), error);
            if (error) return false;
            auto temporary = path;
            temporary += L".tmp";
            {
                std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
                if (!output) return false;
                output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
                output.flush();
                if (!output) { output.close(); std::filesystem::remove(temporary, error); return false; }
            }
            if (!MoveFileExW(temporary.c_str(), path.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                std::filesystem::remove(temporary, error);
                return false;
            }
            return true;
        }

        bool ReadKeyValues(const std::filesystem::path& path, std::map<std::string, std::string>& values)
        {
            std::ifstream input(path, std::ios::binary);
            if (!input) return false;
            std::map<std::string, std::string> parsed;
            std::string line;
            while (std::getline(input, line))
            {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty() || line.front() == '#' || line.front() == ';') continue;
                const auto separator = line.find('=');
                if (separator == std::string::npos || separator == 0) return false;
                const auto key = line.substr(0, separator);
                if (!parsed.emplace(key, line.substr(separator + 1)).second) return false;
            }
            if (input.bad()) return false;
            values = std::move(parsed);
            return true;
        }

        bool ToWideUtf8(std::string_view value, std::wstring& result)
        {
            if (value.empty()) return false;
            const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                value.data(), static_cast<int>(value.size()), nullptr, 0);
            if (count <= 0) return false;
            std::wstring converted(static_cast<std::size_t>(count), L'\0');
            if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                value.data(), static_cast<int>(value.size()), converted.data(), count))
                return false;
            result = std::move(converted);
            return true;
        }

        bool EqualNameInsensitive(std::string_view left, std::string_view right)
        {
            std::wstring leftWide, rightWide;
            if (!ToWideUtf8(left, leftWide) || !ToWideUtf8(right, rightWide)) return false;
            return CompareStringOrdinal(leftWide.data(), static_cast<int>(leftWide.size()),
                rightWide.data(), static_cast<int>(rightWide.size()), TRUE) == CSTR_EQUAL;
        }

        bool ParseInt64(const std::string& text, std::int64_t& value)
        {
            try
            {
                std::size_t consumed = 0;
                const auto parsed = std::stoll(text, &consumed, 10);
                if (consumed != text.size()) return false;
                value = parsed;
                return true;
            }
            catch (...) { return false; }
        }

        std::string Fnv1a64(std::string_view bytes)
        {
            std::uint64_t hash = 14695981039346656037ull;
            for (const unsigned char byte : bytes)
            {
                hash ^= byte;
                hash *= 1099511628211ull;
            }
            std::ostringstream output;
            output << std::hex << std::setfill('0') << std::setw(16) << hash;
            return output.str();
        }

        bool FileChecksum(const std::filesystem::path& path, std::string& checksum)
        {
            std::ifstream input(path, std::ios::binary);
            if (!input) return false;
            std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
            if (input.bad()) return false;
            checksum = Fnv1a64(bytes);
            return true;
        }

        std::string BuildProfileMetadataBody(const ThemeProfileInfo& info,
            std::string_view themeChecksum, bool isDefault)
        {
            return "profile_metadata_version=1\nprofile_id=" + info.profileId +
                "\nname_hex=" + HexEncode(info.name) +
                "\ncreated=" + std::to_string(info.createdUnixSeconds) +
                "\nmodified=" + std::to_string(info.modifiedUnixSeconds) +
                "\nis_default=" + (isDefault ? "1" : "0") +
                "\ntheme_checksum_fnv1a64=" + std::string(themeChecksum) + "\n";
        }

        bool WriteProfileMetadata(const std::filesystem::path& profileDirectory,
            const ThemeProfileInfo& info, const std::filesystem::path& themeFile,
            bool isDefault)
        {
            std::string themeChecksum;
            if (!IsSafeId(info.profileId) || info.name.empty() ||
                info.createdUnixSeconds < 0 || info.modifiedUnixSeconds < info.createdUnixSeconds ||
                !FileChecksum(themeFile, themeChecksum)) return false;
            const auto body = BuildProfileMetadataBody(info, themeChecksum, isDefault);
            return AtomicWrite(profileDirectory / L"profile.meta",
                body + "metadata_checksum_fnv1a64=" + Fnv1a64(body) + "\n");
        }

        bool ReadProfileMetadata(const std::filesystem::path& profileDirectory,
            std::string_view expectedId, const std::filesystem::path& themeFile,
            ThemeProfileInfo& info, bool& isDefault)
        {
            std::map<std::string, std::string> values;
            if (!ReadKeyValues(profileDirectory / L"profile.meta", values) || values.size() != 8 ||
                values["profile_metadata_version"] != "1" ||
                values["profile_id"] != expectedId || !IsSafeId(expectedId)) return false;
            for (const char* key : {"profile_metadata_version", "profile_id", "name_hex",
                "created", "modified", "is_default", "theme_checksum_fnv1a64",
                "metadata_checksum_fnv1a64"})
                if (values.find(key) == values.end()) return false;
            std::string name;
            std::int64_t created = 0, modified = 0;
            if (!HexDecode(values["name_hex"], name) || name.empty() || name.size() > 96 ||
                name == "." || name == ".." ||
                name.front() == ' ' || name.front() == '\t' ||
                name.back() == ' ' || name.back() == '\t' ||
                !ParseInt64(values["created"], created) || created < 0 ||
                !ParseInt64(values["modified"], modified) || modified < created ||
                (values["is_default"] != "0" && values["is_default"] != "1"))
                return false;
            std::wstring wideName;
            if (!ToWideUtf8(name, wideName)) return false;
            for (const unsigned char ch : name)
                if (ch < 32 || ch == 127 || ch == '=' || ch == '/' || ch == '\\\\') return false;
            const auto body = "profile_metadata_version=1\nprofile_id=" + std::string(expectedId) +
                "\nname_hex=" + values["name_hex"] +
                "\ncreated=" + values["created"] +
                "\nmodified=" + values["modified"] +
                "\nis_default=" + values["is_default"] +
                "\ntheme_checksum_fnv1a64=" + values["theme_checksum_fnv1a64"] + "\n";
            if (Fnv1a64(body) != values["metadata_checksum_fnv1a64"]) return false;
            std::string actualThemeChecksum;
            if (!FileChecksum(themeFile, actualThemeChecksum) ||
                actualThemeChecksum != values["theme_checksum_fnv1a64"]) return false;
            info.profileId = std::string(expectedId);
            info.name = std::move(name);
            info.createdUnixSeconds = created;
            info.modifiedUnixSeconds = modified;
            isDefault = values["is_default"] == "1";
            return true;
        }

        ThemeChangeSet CaptureChangeSet(const ThemeManager& manager)
        {
            ThemeChangeSet changes;
            changes.hasTokens = manager.ExportTokens(changes.tokens);
            changes.replaceWidgetStylesAndStates = true;
            changes.widgetStyles = manager.WidgetStyles();
            changes.widgetStates = manager.WidgetStateEntries();
            return changes;
        }
    }

    ThemeRepository::ThemeRepository(std::filesystem::path dataDirectory,
        ThemeManager& manager, ThemeChangeDispatcher& dispatcher)
        : m_dataDirectory(std::move(dataDirectory)), m_manager(&manager), m_dispatcher(&dispatcher)
    {
        if (!m_dataDirectory.empty())
        {
            std::error_code error;
            m_dataDirectory = std::filesystem::absolute(m_dataDirectory, error).lexically_normal();
            if (error) m_dataDirectory.clear();
        }
    }

    void ThemeRepository::SetError(std::string message) const
    {
        m_lastError = std::move(message);
    }

    std::string ThemeRepository::GetLastError() const
    {
        std::lock_guard lock(m_mutex);
        return m_lastError;
    }

    std::filesystem::path ThemeRepository::ProfileFile(std::string_view profileId) const
    {
        if (!IsSafeId(profileId)) return {};
        return m_dataDirectory / L"Profiles" / std::string(profileId) / L"theme.cfg";
    }

    ThemeProfileInfo* ThemeRepository::FindProfile(std::string_view profileId) noexcept
    {
        const auto found = std::find_if(m_profiles.begin(), m_profiles.end(),
            [&](const auto& item) { return item.profileId == profileId; });
        return found == m_profiles.end() ? nullptr : &*found;
    }

    const ThemeProfileInfo* ThemeRepository::FindProfile(std::string_view profileId) const noexcept
    {
        const auto found = std::find_if(m_profiles.begin(), m_profiles.end(),
            [&](const auto& item) { return item.profileId == profileId; });
        return found == m_profiles.end() ? nullptr : &*found;
    }

    bool ThemeRepository::ValidateName(std::string_view name, std::string* normalized) const
    {
        if (name.empty() || name.size() > 96) return false;
        std::string value(name);
        const auto first = value.find_first_not_of(" \t");
        if (first == std::string::npos) return false;
        const auto last = value.find_last_not_of(" \t");
        value = value.substr(first, last - first + 1);
        if (value.empty() || value == "." || value == "..") return false;
        for (const unsigned char ch : value)
            if (ch < 32 || ch == 127 || ch == '=' || ch == '/' || ch == '\\') return false;
        std::wstring validatedName;
        if (!ToWideUtf8(value, validatedName)) return false;
        if (normalized) *normalized = std::move(value);
        return true;
    }

    bool ThemeRepository::NameExists(std::string_view name, std::string_view exceptId) const
    {
        return std::any_of(m_profiles.begin(), m_profiles.end(), [&](const auto& profile) {
            if (!exceptId.empty() && profile.profileId == exceptId) return false;
            return EqualNameInsensitive(profile.name, name);
        });
    }

    bool ThemeRepository::ValidateThemeFile(const std::filesystem::path& path,
        ThemeProfileSnapshot* snapshot) const
    {
        if (!m_manager || path.empty()) return false;
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error) || error) return false;

        std::ifstream input(path, std::ios::binary);
        if (!input) return false;
        bool hasVersion = false;
        bool supportedVersion = false;
        std::string line;
        while (std::getline(input, line))
        {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("theme_version=", 0) == 0)
            {
                hasVersion = true;
                const auto version = line.substr(std::string("theme_version=").size());
                supportedVersion = version == "3" || version == "4";
                break;
            }
        }
        if (input.bad() || !hasVersion || !supportedVersion) return false;

        ThemeProfileSnapshot candidate;
        if (!candidate.Load(*m_manager, path)) return false;
        if (snapshot) *snapshot = std::move(candidate);
        return true;
    }

    bool ThemeRepository::WriteManifest()
    {
        struct PreviousMetadata
        {
            std::filesystem::path path;
            bool existed = false;
            std::string contents;
        };
        std::vector<PreviousMetadata> previousMetadata;
        previousMetadata.reserve(m_profiles.size());
        const auto restoreMetadata = [&]() {
            for (auto it = previousMetadata.rbegin(); it != previousMetadata.rend(); ++it)
            {
                if (it->existed) (void)AtomicWrite(it->path, it->contents);
                else
                {
                    std::error_code ignored;
                    std::filesystem::remove(it->path, ignored);
                }
            }
        };

        std::ostringstream manifest;
        manifest << "manifest_version=1\n";
        manifest << "active_profile_id=" << m_activeProfileId << "\n";
        manifest << "default_profile_id=" << m_defaultProfileId << "\n";
        manifest << "profile_count=" << m_profiles.size() << "\n";
        for (std::size_t index = 0; index < m_profiles.size(); ++index)
        {
            const auto& profile = m_profiles[index];
            const auto profileDirectory = ProfileFile(profile.profileId).parent_path();
            const auto metadataPath = profileDirectory / L"profile.meta";
            PreviousMetadata previous;
            previous.path = metadataPath;
            {
                std::ifstream input(metadataPath, std::ios::binary);
                if (input)
                {
                    previous.existed = true;
                    previous.contents.assign(std::istreambuf_iterator<char>(input),
                        std::istreambuf_iterator<char>());
                    if (input.bad())
                    {
                        restoreMetadata();
                        SetError("Could not preserve existing profile metadata before updating it.");
                        return false;
                    }
                }
            }
            previousMetadata.push_back(std::move(previous));
            if (!WriteProfileMetadata(profileDirectory, profile, ProfileFile(profile.profileId),
                profile.profileId == m_defaultProfileId))
            {
                restoreMetadata();
                SetError("Could not atomically persist metadata for profile " + profile.profileId + ".");
                return false;
            }

            const auto prefix = "profile_" + std::to_string(index) + "_";
            manifest << prefix << "id=" << profile.profileId << "\n";
            manifest << prefix << "name_hex=" << HexEncode(profile.name) << "\n";
            manifest << prefix << "created=" << profile.createdUnixSeconds << "\n";
            manifest << prefix << "modified=" << profile.modifiedUnixSeconds << "\n";
            std::string checksum;
            if (!FileChecksum(ProfileFile(profile.profileId), checksum))
            {
                restoreMetadata();
                SetError("A profile file could not be checksummed while writing the manifest.");
                return false;
            }
            manifest << prefix << "checksum_fnv1a64=" << checksum << "\n";
        }

        const auto activePath = m_dataDirectory / L"active-theme.cfg";
        const auto manifestPath = m_dataDirectory / L"manifest.cfg";
        std::string previousActiveContents;
        {
            std::ifstream previous(activePath, std::ios::binary);
            if (previous)
                previousActiveContents.assign(std::istreambuf_iterator<char>(previous),
                    std::istreambuf_iterator<char>());
            if (previous.bad())
            {
                restoreMetadata();
                SetError("Could not preserve active-theme.cfg before updating it.");
                return false;
            }
        }
        const std::string activeContents =
            "active_theme_version=1\nactive_profile_id=" + m_activeProfileId +
            "\ndefault_profile_id=" + m_defaultProfileId + "\n";
        if (!AtomicWrite(activePath, activeContents))
        {
            restoreMetadata();
            SetError("Could not atomically update active-theme.cfg.");
            return false;
        }
        if (!AtomicWrite(manifestPath, manifest.str()))
        {
            if (!previousActiveContents.empty())
                (void)AtomicWrite(activePath, previousActiveContents);
            else
            {
                std::error_code ignored;
                std::filesystem::remove(activePath, ignored);
            }
            restoreMetadata();
            SetError("Could not atomically update manifest.cfg.");
            return false;
        }
        return true;
    }

    bool ThemeRepository::ReadManifest()
    {
        std::map<std::string, std::string> values;
        if (!ReadKeyValues(m_dataDirectory / L"manifest.cfg", values) ||
            values["manifest_version"] != "1")
            return false;
        std::int64_t countValue = 0;
        if (!ParseInt64(values["profile_count"], countValue) || countValue < 1 || countValue > 4096)
            return false;

        std::vector<ThemeProfileInfo> profiles;
        profiles.reserve(static_cast<std::size_t>(countValue));
        for (std::int64_t index = 0; index < countValue; ++index)
        {
            const auto prefix = "profile_" + std::to_string(index) + "_";
            ThemeProfileInfo info;
            info.profileId = values[prefix + "id"];
            std::string name;
            if (!IsSafeId(info.profileId) ||
                !HexDecode(values[prefix + "name_hex"], name) ||
                !ValidateName(name, &info.name) ||
                !ParseInt64(values[prefix + "created"], info.createdUnixSeconds) ||
                !ParseInt64(values[prefix + "modified"], info.modifiedUnixSeconds) ||
                !ValidateThemeFile(ProfileFile(info.profileId)))
                return false;
            ThemeProfileInfo metadataInfo;
            bool metadataDefault = false;
            if (!ReadProfileMetadata(ProfileFile(info.profileId).parent_path(),
                info.profileId, ProfileFile(info.profileId), metadataInfo, metadataDefault) ||
                metadataInfo.name != info.name ||
                metadataInfo.createdUnixSeconds != info.createdUnixSeconds ||
                metadataInfo.modifiedUnixSeconds != info.modifiedUnixSeconds)
                return false;
            std::string actualChecksum;
            if (!FileChecksum(ProfileFile(info.profileId), actualChecksum) ||
                values[prefix + "checksum_fnv1a64"] != actualChecksum)
                return false;
            if (std::any_of(profiles.begin(), profiles.end(), [&](const auto& existing) {
                return existing.profileId == info.profileId ||
                    EqualNameInsensitive(existing.name, info.name);
            })) return false;
            profiles.push_back(std::move(info));
        }

        const auto active = values["active_profile_id"];
        const auto defaultProfile = values["default_profile_id"];
        if (!IsSafeId(active) || !IsSafeId(defaultProfile) ||
            std::none_of(profiles.begin(), profiles.end(),
                [&](const auto& profile) { return profile.profileId == active; }) ||
            std::none_of(profiles.begin(), profiles.end(),
                [&](const auto& profile) { return profile.profileId == defaultProfile; }))
            return false;
        for (const auto& profile : profiles)
        {
            ThemeProfileInfo metadataInfo;
            bool metadataDefault = false;
            if (!ReadProfileMetadata(ProfileFile(profile.profileId).parent_path(),
                profile.profileId, ProfileFile(profile.profileId), metadataInfo, metadataDefault) ||
                metadataDefault != (profile.profileId == defaultProfile))
                return false;
        }
        m_profiles = std::move(profiles);
        m_activeProfileId = active;
        m_defaultProfileId = defaultProfile;
        return true;
    }

    bool ThemeRepository::InitializeRepository(const std::filesystem::path& legacyThemePath)
    {
        std::unique_lock lock(m_mutex);
        if (!m_manager || m_dataDirectory.empty())
        {
            SetError("Theme repository requires a valid application data directory and ThemeManager.");
            return false;
        }
        if (!m_dispatcher || !m_dispatcher->BindCurrentThread() || !m_dispatcher->IsUiThread())
        {
            SetError("Theme repository initialization must run on the editor UI thread.");
            return false;
        }
        std::error_code error;
        std::filesystem::create_directories(m_dataDirectory / L"Profiles", error);
        if (error) { SetError("Could not create the theme repository directory."); return false; }

        if (std::filesystem::exists(m_dataDirectory / L"manifest.cfg", error) && !error)
        {
            if (!ReadManifest())
            {
                SetError("The theme manifest is invalid; attempting profile recovery.");
                lock.unlock();
                return RecoverRepository();
            }
            const auto activePath = ProfileFile(m_activeProfileId);
            if (!m_manager->Load(activePath))
            {
                SetError("The active theme profile could not be loaded; attempting recovery.");
                lock.unlock();
                return RecoverRepository();
            }
            return true;
        }

        // A missing manifest can be the result of interruption after a profile
        // file was committed. Recover those independent files before creating
        // another Default profile and orphaning the existing data.
        bool hasRecoverableProfile = false;
        for (std::filesystem::directory_iterator it(m_dataDirectory / L"Profiles", error), end;
            !error && it != end; it.increment(error))
        {
            if (it->is_directory(error) && !error &&
                ValidateThemeFile(it->path() / L"theme.cfg"))
            {
                hasRecoverableProfile = true;
                break;
            }
        }
        if (error)
        {
            SetError("Could not inspect existing profiles before initialization.");
            return false;
        }
        if (hasRecoverableProfile)
        {
            SetError("Manifest is missing; recovering existing profile files.");
            lock.unlock();
            return RecoverRepository();
        }

        ThemeProfileInfo initial;
        initial.profileId = GPlatform::Core::NewGuid();
        initial.name = "Default";
        initial.createdUnixSeconds = initial.modifiedUnixSeconds = NowSeconds();
        const auto destination = ProfileFile(initial.profileId);
        std::filesystem::create_directories(destination.parent_path(), error);
        if (error) { SetError("Could not create the Default profile directory."); return false; }

        bool copiedLegacy = false;
        if (!legacyThemePath.empty() &&
            std::filesystem::is_regular_file(legacyThemePath, error) && !error &&
            ValidateThemeFile(legacyThemePath))
        {
            std::filesystem::copy_file(legacyThemePath, destination,
                std::filesystem::copy_options::overwrite_existing, error);
            copiedLegacy = !error;
        }
        if (!copiedLegacy && !m_manager->Save(destination))
        {
            SetError("Could not create the initial Default theme profile.");
            return false;
        }
        if (!ValidateThemeFile(destination))
        {
            SetError("The initial Default theme profile failed validation.");
            return false;
        }

        m_profiles = {initial};
        m_activeProfileId = initial.profileId;
        m_defaultProfileId = initial.profileId;
        if (!WriteManifest())
        {
            std::filesystem::remove_all(destination.parent_path(), error);
            return false;
        }
        if (!m_manager->Load(destination))
        {
            SetError("The initial Default theme profile could not be activated.");
            return false;
        }
        return true;
    }

    bool ThemeRepository::LoadRepository()
    {
        std::lock_guard lock(m_mutex);
        if (!ReadManifest())
        {
            SetError("The theme repository manifest is missing or invalid. Run recovery.");
            return false;
        }
        if (!m_manager->Load(ProfileFile(m_activeProfileId)))
        {
            SetError("The persisted active profile could not be loaded.");
            return false;
        }
        return true;
    }

    bool ThemeRepository::RecoverRepository()
    {
        std::lock_guard lock(m_mutex);
        if (!m_manager || m_dataDirectory.empty()) return false;
        std::vector<ThemeProfileInfo> recovered;
        m_defaultProfileId.clear();
        const auto profilesRoot = m_dataDirectory / L"Profiles";
        std::error_code error;
        std::filesystem::create_directories(profilesRoot, error);
        if (error) { SetError("Could not access the Profiles directory during recovery."); return false; }

        // A valid older manifest is a secondary metadata source when upgrading
        // repositories created before profile.meta existed. Its theme checksum
        // must match before any name or timestamp is trusted.
        std::map<std::string, std::string> previousManifest;
        std::int64_t previousManifestCount = 0;
        const bool previousManifestUsable =
            ReadKeyValues(m_dataDirectory / L"manifest.cfg", previousManifest) &&
            previousManifest["manifest_version"] == "1" &&
            ParseInt64(previousManifest["profile_count"], previousManifestCount) &&
            previousManifestCount > 0 && previousManifestCount <= 4096;

        for (std::filesystem::directory_iterator it(profilesRoot, error), end;
            !error && it != end; it.increment(error))
        {
            if (!it->is_directory(error) || error) continue;
            const auto id = it->path().filename().string();
            const auto themeFile = it->path() / L"theme.cfg";
            if (!IsSafeId(id) || !ValidateThemeFile(themeFile)) continue;
            ThemeProfileInfo info;
            bool isDefault = false;
            if (!ReadProfileMetadata(it->path(), id, themeFile, info, isDefault))
            {
                bool recoveredFromManifest = false;
                if (previousManifestUsable)
                {
                    std::string actualThemeChecksum;
                    if (FileChecksum(themeFile, actualThemeChecksum))
                    {
                        for (std::int64_t index = 0; index < previousManifestCount; ++index)
                        {
                            const auto itemPrefix = "profile_" + std::to_string(index) + "_";
                            if (previousManifest[itemPrefix + "id"] != id ||
                                previousManifest[itemPrefix + "checksum_fnv1a64"] != actualThemeChecksum)
                                continue;
                            std::string name;
                            ThemeProfileInfo manifestInfo;
                            if (HexDecode(previousManifest[itemPrefix + "name_hex"], name) &&
                                ValidateName(name, &manifestInfo.name) &&
                                ParseInt64(previousManifest[itemPrefix + "created"], manifestInfo.createdUnixSeconds) &&
                                ParseInt64(previousManifest[itemPrefix + "modified"], manifestInfo.modifiedUnixSeconds) &&
                                manifestInfo.createdUnixSeconds >= 0 &&
                                manifestInfo.modifiedUnixSeconds >= manifestInfo.createdUnixSeconds)
                            {
                                manifestInfo.profileId = id;
                                info = std::move(manifestInfo);
                                isDefault = previousManifest["default_profile_id"] == id;
                                recoveredFromManifest = true;
                            }
                            break;
                        }
                    }
                }
                if (!recoveredFromManifest)
                {
                    // Older repositories without a usable manifest or profile
                    // metadata retain their theme data with an explicit recovery name.
                    info.profileId = id;
                    info.name = "Recovered " + id.substr(0, 8);
                    info.createdUnixSeconds = info.modifiedUnixSeconds = NowSeconds();
                    isDefault = false;
                }
            }
            if (isDefault && m_defaultProfileId.empty()) m_defaultProfileId = id;
            const auto baseName = info.name;
            for (unsigned suffix = 2; std::any_of(recovered.begin(), recovered.end(),
                [&](const auto& existing) { return EqualNameInsensitive(existing.name, info.name); }); ++suffix)
                info.name = baseName + " " + std::to_string(suffix);
            if (!WriteProfileMetadata(it->path(), info, themeFile, isDefault))
            {
                SetError("Could not restore independent metadata for profile " + id + ".");
                return false;
            }
            recovered.push_back(std::move(info));
        }
        if (error) { SetError("Could not enumerate Profiles during recovery."); return false; }

        if (recovered.empty())
        {
            ThemeProfileInfo info;
            try { info.profileId = GPlatform::Core::NewGuid(); }
            catch (...) { SetError("Could not generate a profile ID during recovery."); return false; }
            info.name = "Default";
            info.createdUnixSeconds = info.modifiedUnixSeconds = NowSeconds();
            const auto file = ProfileFile(info.profileId);
            std::filesystem::create_directories(file.parent_path(), error);
            if (error || !m_manager->Save(file)) { SetError("Could not reconstruct a Default profile."); return false; }
            m_defaultProfileId = info.profileId;
            recovered.push_back(std::move(info));
        }

        std::string requestedActive, requestedDefault;
        std::map<std::string, std::string> activeValues;
        if (ReadKeyValues(m_dataDirectory / L"active-theme.cfg", activeValues))
        {
            requestedActive = activeValues["active_profile_id"];
            requestedDefault = activeValues["default_profile_id"];
        }
        m_profiles = std::move(recovered);
        const auto containsId = [&](std::string_view id) {
            return std::any_of(m_profiles.begin(), m_profiles.end(),
                [&](const auto& profile) { return profile.profileId == id; });
        };
        m_defaultProfileId = containsId(requestedDefault) ? requestedDefault :
            (containsId(m_defaultProfileId) ? m_defaultProfileId : m_profiles.front().profileId);
        m_activeProfileId = containsId(requestedActive) ? requestedActive : m_defaultProfileId;
        if (!WriteManifest()) return false;
        if (!m_manager->Load(ProfileFile(m_activeProfileId)))
        {
            SetError("Recovered active profile could not be loaded.");
            return false;
        }
        return true;
    }

    bool ThemeRepository::CreateProfile(std::string_view name)
    {
        std::lock_guard lock(m_mutex);
        if (m_activeProfileId.empty() || !FindProfile(m_activeProfileId))
        { SetError("Theme repository must be initialized before creating profiles."); return false; }
        if (!m_dispatcher || !m_dispatcher->IsUiThread())
        { SetError("Profile capture must run on the editor UI thread."); return false; }

        std::string normalized;
        if (ThemePreviewSession::HasActiveSession(*m_manager))
        { SetError("A profile cannot be captured while a Live Preview transaction is uncommitted."); return false; }
        if (!ValidateName(name, &normalized) || NameExists(normalized))
        { SetError("Profile name is empty, invalid, or already exists."); return false; }
        ThemeProfileInfo info;
        try { info.profileId = GPlatform::Core::NewGuid(); }
        catch (...) { SetError("Could not generate a unique profile ID."); return false; }
        info.name = std::move(normalized);
        info.createdUnixSeconds = info.modifiedUnixSeconds = NowSeconds();
        const auto file = ProfileFile(info.profileId);
        std::error_code error;
        std::filesystem::create_directories(file.parent_path(), error);
        if (error || !m_manager->Save(file) || !ValidateThemeFile(file))
        {
            std::filesystem::remove_all(file.parent_path(), error);
            SetError("Could not persist and validate the new profile snapshot.");
            return false;
        }
        m_profiles.push_back(info);
        if (!WriteManifest())
        {
            m_profiles.pop_back();
            std::filesystem::remove_all(file.parent_path(), error);
            return false;
        }
        return true;
    }

    bool ThemeRepository::DuplicateProfile(std::string_view profileId)
    {
        std::lock_guard lock(m_mutex);
        if (m_activeProfileId.empty() || !FindProfile(m_activeProfileId))
        { SetError("Theme repository must be initialized before duplicating profiles."); return false; }

        const auto* source = FindProfile(profileId);
        if (!source) { SetError("Source profile does not exist."); return false; }
        std::string name = source->name + " Copy";
        for (unsigned suffix = 2; NameExists(name); ++suffix)
            name = source->name + " Copy " + std::to_string(suffix);
        ThemeProfileInfo duplicate;
        try { duplicate.profileId = GPlatform::Core::NewGuid(); }
        catch (...) { SetError("Could not generate a unique profile ID."); return false; }
        duplicate.name = std::move(name);
        duplicate.createdUnixSeconds = duplicate.modifiedUnixSeconds = NowSeconds();
        const auto destination = ProfileFile(duplicate.profileId);
        std::error_code error;
        std::filesystem::create_directories(destination.parent_path(), error);
        if (error || !std::filesystem::copy_file(ProfileFile(profileId), destination,
            std::filesystem::copy_options::none, error) || error || !ValidateThemeFile(destination))
        {
            std::filesystem::remove_all(destination.parent_path(), error);
            SetError("Could not duplicate the complete profile file.");
            return false;
        }
        m_profiles.push_back(duplicate);
        if (!WriteManifest())
        {
            m_profiles.pop_back();
            std::filesystem::remove_all(destination.parent_path(), error);
            return false;
        }
        return true;
    }

    bool ThemeRepository::DeleteProfile(std::string_view profileId)
    {
        std::lock_guard lock(m_mutex);
        if (m_activeProfileId.empty() || !FindProfile(m_activeProfileId))
        { SetError("Theme repository must be initialized before deleting profiles."); return false; }

        if (profileId == m_activeProfileId)
        { SetError("The active profile cannot be deleted; activate another profile first."); return false; }
        const auto found = std::find_if(m_profiles.begin(), m_profiles.end(),
            [&](const auto& profile) { return profile.profileId == profileId; });
        if (found == m_profiles.end()) { SetError("Profile does not exist."); return false; }
        const auto originalDirectory = ProfileFile(profileId).parent_path();
        auto tombstone = originalDirectory;
        tombstone += L".deleting";
        std::error_code error;
        std::filesystem::remove_all(tombstone, error);
        error.clear();
        std::filesystem::rename(originalDirectory, tombstone, error);
        if (error) { SetError("Could not stage profile deletion."); return false; }
        const auto backup = *found;
        const auto previousDefault = m_defaultProfileId;
        const auto index = static_cast<std::size_t>(std::distance(m_profiles.begin(), found));
        m_profiles.erase(found);
        if (profileId == previousDefault) m_defaultProfileId = m_activeProfileId;
        if (!WriteManifest())
        {
            m_defaultProfileId = previousDefault;
            m_profiles.insert(m_profiles.begin() + static_cast<std::ptrdiff_t>(index), backup);
            std::filesystem::rename(tombstone, originalDirectory, error);
            return false;
        }
        std::filesystem::remove_all(tombstone, error);
        return !error;
    }

    bool ThemeRepository::RenameProfile(std::string_view profileId, std::string_view newName)
    {
        std::lock_guard lock(m_mutex);
        if (m_activeProfileId.empty() || !FindProfile(m_activeProfileId))
        { SetError("Theme repository must be initialized before renaming profiles."); return false; }

        std::string normalized;
        auto* profile = FindProfile(profileId);
        if (!profile || !ValidateName(newName, &normalized) || NameExists(normalized, profileId))
        { SetError("Profile does not exist or the new name is invalid or duplicated."); return false; }
        const auto previous = profile->name;
        const auto previousModified = profile->modifiedUnixSeconds;
        profile->name = std::move(normalized);
        profile->modifiedUnixSeconds = std::max(NowSeconds(), profile->createdUnixSeconds);
        if (!WriteManifest())
        {
            profile->name = previous;
            profile->modifiedUnixSeconds = previousModified;
            return false;
        }
        return true;
    }

    bool ThemeRepository::ActivateProfile(std::string_view profileId)
    {
        std::lock_guard lock(m_mutex);
        if (m_activeProfileId.empty() || !FindProfile(m_activeProfileId))
        { SetError("Theme repository must be initialized before activating profiles."); return false; }

        auto* target = FindProfile(profileId);
        if (!target) { SetError("Target profile does not exist."); return false; }
        if (target->profileId == m_activeProfileId) return true;
        if (!m_dispatcher || !m_dispatcher->BindCurrentThread() || !m_dispatcher->IsUiThread())
        { SetError("Profile activation must run on the Theme UI thread."); return false; }
        const auto targetPath = ProfileFile(profileId);
        if (!ValidateThemeFile(targetPath))
        { SetError("Target profile failed version validation."); return false; }
        ThemeProfile targetProfile(*target, targetPath);
        if (!targetProfile.LoadSnapshot(*m_manager) || !targetProfile.IsValid())
        { SetError("Target profile snapshot could not be loaded or validated."); return false; }
        const auto& snapshot = targetProfile.Snapshot();

        if (ThemePreviewSession::HasActiveSession(*m_manager))
        { SetError("Theme activation is blocked by an uncommitted Live Preview transaction."); return false; }
        const auto backupPath = m_dataDirectory / L".theme-activation-rollback.cfg";
        if (!m_manager->Save(backupPath))
        { SetError("Could not capture the current theme for activation rollback."); return false; }

        ThemePreviewSession transaction(*m_manager, *m_dispatcher);
        if (!transaction.Begin())
        {
            std::error_code ignored;
            std::filesystem::remove(backupPath, ignored);
            SetError("Theme activation is blocked by another active preview transaction.");
            return false;
        }

        const std::string previousActive = m_activeProfileId;
        const auto previousTargetModified = target->modifiedUnixSeconds;
        if (!m_manager->Load(ProfileFile(profileId)))
        {
            (void)transaction.Cancel();
            (void)m_manager->Load(backupPath);
            std::error_code ignored;
            std::filesystem::remove(backupPath, ignored);
            SetError("ThemeManager rejected the target profile.");
            return false;
        }

        ThemeChangeSet changes;
        changes.hasTokens = true;
        changes.tokens = snapshot.tokens;
        changes.replaceWidgetStylesAndStates = true;
        changes.widgetStyles = snapshot.widgetStyles;
        changes.widgetStates = snapshot.widgetStates;
        if (!transaction.ApplyPreview(changes))
        {
            (void)transaction.Cancel();
            (void)m_manager->Load(backupPath);
            m_dispatcher->Publish(CaptureChangeSet(*m_manager));
            std::error_code ignored;
            std::filesystem::remove(backupPath, ignored);
            SetError("Live theme application failed; the previous theme was restored.");
            return false;
        }

        m_activeProfileId = std::string(profileId);
        target->modifiedUnixSeconds = std::max(NowSeconds(), target->createdUnixSeconds);
        transaction.SetCommitPath(ProfileFile(profileId));
        if (!transaction.Commit())
        {
            m_activeProfileId = previousActive;
            target->modifiedUnixSeconds = previousTargetModified;
            (void)transaction.Cancel();
            (void)m_manager->Load(backupPath);
            m_dispatcher->Publish(CaptureChangeSet(*m_manager));
            std::error_code ignored;
            std::filesystem::remove(backupPath, ignored);
            SetError("Could not commit the activated profile to durable storage.");
            return false;
        }
        // Commit may migrate a legacy v3 profile to the current v4 writer.
        // Write the manifest only after the final profile bytes are durable so
        // its integrity checksum always describes the exact persisted file.
        if (!WriteManifest())
        {
            m_activeProfileId = previousActive;
            target->modifiedUnixSeconds = previousTargetModified;
            (void)m_manager->Load(backupPath);
            m_dispatcher->Publish(CaptureChangeSet(*m_manager));
            (void)WriteManifest();
            std::error_code ignored;
            std::filesystem::remove(backupPath, ignored);
            SetError("The active profile changed in memory but its manifest could not be committed; the previous theme was restored.");
            return false;
        }
        std::error_code ignored;
        std::filesystem::remove(backupPath, ignored);
        return true;
    }

    bool ThemeRepository::SaveActiveProfile()
    {
        std::lock_guard lock(m_mutex);
        if (m_activeProfileId.empty() || !m_manager)
        { SetError("There is no active theme profile to save."); return false; }
        if (!m_dispatcher || !m_dispatcher->IsUiThread())
        { SetError("Active profile persistence must run on the editor UI thread."); return false; }
        if (ThemePreviewSession::HasActiveSession(*m_manager))
        { SetError("The active profile cannot be persisted while Live Preview is uncommitted."); return false; }
        auto* active = FindProfile(m_activeProfileId);
        if (!active) { SetError("The active profile is missing from the manifest."); return false; }

        const auto file = ProfileFile(m_activeProfileId);
        auto temporary = file;
        temporary += L".tmp";
        auto backup = file;
        backup += L".bak";
        std::error_code error;
        std::filesystem::remove(temporary, error);
        error.clear();
        std::filesystem::remove(backup, error);
        error.clear();
        if (!std::filesystem::copy_file(file, backup,
            std::filesystem::copy_options::none, error) || error)
        { SetError("Could not preserve the current profile before saving."); return false; }

        if (!m_manager->Save(temporary) || !ValidateThemeFile(temporary) ||
            !MoveFileExW(temporary.c_str(), file.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            std::filesystem::remove(temporary, error);
            std::filesystem::remove(backup, error);
            SetError("Could not atomically save and validate the active profile.");
            return false;
        }

        const auto previousModified = active->modifiedUnixSeconds;
        active->modifiedUnixSeconds = std::max(NowSeconds(), active->createdUnixSeconds);
        if (!WriteManifest())
        {
            const bool restored = MoveFileExW(backup.c_str(), file.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
            active->modifiedUnixSeconds = previousModified;
            std::filesystem::remove(backup, error);
            if (!restored)
                SetError("Profile save failed and its previous theme bytes could not be restored.");
            return false;
        }
        std::filesystem::remove(backup, error);
        return true;
    }

    bool ThemeRepository::ImportProfile(const std::filesystem::path& path)
    {
        std::lock_guard lock(m_mutex);
        if (m_activeProfileId.empty() || !FindProfile(m_activeProfileId))
        { SetError("Theme repository must be initialized before importing profiles."); return false; }

        if (!ValidateThemeFile(path))
        { SetError("Imported file is not a supported, valid theme (supported versions: 3 and 4)."); return false; }
        std::string base = path.stem().string();
        if (base.empty()) base = "Imported Theme";
        if (!ValidateName(base)) base = "Imported Theme";
        std::string name = base;
        for (unsigned suffix = 2; NameExists(name); ++suffix)
            name = base + " " + std::to_string(suffix);

        ThemeProfileInfo info;
        try { info.profileId = GPlatform::Core::NewGuid(); }
        catch (...) { SetError("Could not generate a unique profile ID for import."); return false; }
        info.name = std::move(name);
        info.createdUnixSeconds = info.modifiedUnixSeconds = NowSeconds();
        const auto destination = ProfileFile(info.profileId);
        std::error_code error;
        std::filesystem::create_directories(destination.parent_path(), error);
        if (error || !std::filesystem::copy_file(path, destination,
            std::filesystem::copy_options::none, error) || error || !ValidateThemeFile(destination))
        {
            std::filesystem::remove_all(destination.parent_path(), error);
            SetError("Could not copy and validate the imported theme.");
            return false;
        }
        m_profiles.push_back(info);
        if (!WriteManifest())
        {
            m_profiles.pop_back();
            std::filesystem::remove_all(destination.parent_path(), error);
            return false;
        }
        return true;
    }

    bool ThemeRepository::ExportProfile(std::string_view profileId,
        const std::filesystem::path& path)
    {
        std::lock_guard lock(m_mutex);
        if (m_activeProfileId.empty() || !FindProfile(m_activeProfileId))
        { SetError("Theme repository must be initialized before exporting profiles."); return false; }

        if (!FindProfile(profileId) || path.empty() ||
            !ValidateThemeFile(ProfileFile(profileId)))
        { SetError("The requested profile or destination is invalid."); return false; }
        std::error_code error;
        const auto absoluteDestination = std::filesystem::absolute(path, error).lexically_normal();
        if (error || absoluteDestination == ProfileFile(profileId))
        { SetError("Export destination cannot overwrite the repository source profile."); return false; }
        auto temporary = absoluteDestination;
        temporary += L".tmp";
        std::filesystem::create_directories(absoluteDestination.parent_path(), error);
        if (error || !std::filesystem::copy_file(ProfileFile(profileId), temporary,
            std::filesystem::copy_options::overwrite_existing, error) || error ||
            !MoveFileExW(temporary.c_str(), absoluteDestination.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            std::filesystem::remove(temporary, error);
            SetError("Could not atomically export the profile.");
            return false;
        }
        return true;
    }

    std::vector<ThemeProfileInfo> ThemeRepository::ListProfiles() const
    {
        std::lock_guard lock(m_mutex);
        auto result = m_profiles;
        for (auto& profile : result) profile.active = profile.profileId == m_activeProfileId;
        return result;
    }

    ThemeProfileInfo ThemeRepository::GetActiveProfile() const
    {
        std::lock_guard lock(m_mutex);
        const auto* active = FindProfile(m_activeProfileId);
        if (!active) return {};
        auto result = *active;
        result.active = true;
        return result;
    }

    std::filesystem::path ThemeRepository::ActiveProfilePath() const
    {
        std::lock_guard lock(m_mutex);
        return ProfileFile(m_activeProfileId);
    }
}
