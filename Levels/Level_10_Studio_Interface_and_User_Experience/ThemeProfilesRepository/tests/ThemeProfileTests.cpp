#include "GPlatform/Editor/ThemeRepository.hpp"
#include "GPlatform/Editor/Theme.hpp"
#include "GPlatform/Editor/ThemeTokens.hpp"
#include "GPlatform/Core/Guid.hpp"

#include <algorithm>

#include <Windows.h>
#include <objbase.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
    struct TemporaryDirectory
    {
        std::filesystem::path path;
        ~TemporaryDirectory()
        {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
    };

    bool ReplaceVersion(const std::filesystem::path& path, const std::string& version)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input) return false;
        std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        const auto marker = bytes.find("theme_version=");
        if (marker == std::string::npos) return false;
        const auto end = bytes.find('\n', marker);
        bytes.replace(marker, end == std::string::npos ? bytes.size() - marker : end - marker,
            "theme_version=" + version);
        input.close();
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        return static_cast<bool>(output);
    }
}

int main()
{
    using namespace GPlatform::Editor;
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;

    const auto root = std::filesystem::temp_directory_path() /
        ("GPlatformThemeProfiles_" + GPlatform::Core::NewGuid());
    TemporaryDirectory cleanup{root};
    std::error_code error;
    std::filesystem::remove_all(root, error);
    auto& manager = ThemeManager::Instance();
    manager.Reset();
    ThemeChangeDispatcher dispatcher;
    ThemeRepository repository(root, manager, dispatcher);

    if (!repository.InitializeRepository()) return 2;
    if (repository.ListProfiles().size() != 1 || repository.GetActiveProfile().name != "Default") return 3;
    const auto defaultProfileId = repository.GetActiveProfile().profileId;
    if (repository.CreateProfile("") || repository.CreateProfile("Default")) return 4;

    ThemeTokenRegistry darkTokens;
    if (!manager.ExportTokens(darkTokens) ||
        !darkTokens.SetColor("accent", RGB(12, 34, 56)) ||
        !manager.ImportTokens(darkTokens)) return 5;
    ThemeWidgetStyle darkStyle{};
    darkStyle.background = RGB(21, 31, 41);
    if (!manager.SetWidgetStyle("profile.test.widget", darkStyle)) return 6;
    WidgetStylePatch darkHover{};
    darkHover.background = RGB(31, 41, 51);
    if (!manager.SetWidgetStateStyle("profile.test.widget", WidgetVisualState::Hover, darkHover)) return 7;
    if (!repository.CreateProfile("Dark")) return 8;
    const auto profilesAfterDark = repository.ListProfiles();
    const auto dark = std::find_if(profilesAfterDark.begin(), profilesAfterDark.end(),
        [](const auto& item) { return item.name == "Dark"; });
    if (dark == profilesAfterDark.end()) return 9;
    const auto darkId = dark->profileId;

    manager.Reset();
    ThemeTokenRegistry lightTokens;
    if (!manager.ExportTokens(lightTokens) ||
        !lightTokens.SetColor("accent", RGB(220, 180, 90)) ||
        !manager.ImportTokens(lightTokens)) return 10;
    if (!repository.CreateProfile("Light")) return 11;
    const auto profilesAfterLight = repository.ListProfiles();
    const auto light = std::find_if(profilesAfterLight.begin(), profilesAfterLight.end(),
        [](const auto& item) { return item.name == "Light"; });
    if (light == profilesAfterLight.end()) return 12;
    const auto lightId = light->profileId;

    if (!repository.ActivateProfile(darkId)) return 13;
    if (manager.Palette().accent != RGB(12, 34, 56)) return 14;
    const auto* activeDarkStyle = manager.FindWidgetStyle("profile.test.widget");
    const auto* activeDarkHover = manager.FindWidgetStateStyle("profile.test.widget", WidgetVisualState::Hover);
    if (!activeDarkStyle || activeDarkStyle->background != RGB(21, 31, 41) ||
        !activeDarkHover || activeDarkHover->background != RGB(31, 41, 51)) return 15;

    if (repository.DeleteProfile(darkId)) return 16;
    if (!repository.ActivateProfile(lightId)) return 17;
    if (manager.Palette().accent != RGB(220, 180, 90) ||
        manager.FindWidgetStyle("profile.test.widget") != nullptr ||
        manager.FindWidgetStateStyle("profile.test.widget", WidgetVisualState::Hover) != nullptr) return 18;

    // Invalid target data must be rejected before the current live theme changes.
    const auto darkFile = root / L"Profiles" / std::filesystem::path(darkId) / L"theme.cfg";
    std::ifstream darkInput(darkFile, std::ios::binary);
    const std::string darkBytes((std::istreambuf_iterator<char>(darkInput)), std::istreambuf_iterator<char>());
    darkInput.close();
    if (darkBytes.empty() || !ReplaceVersion(darkFile, "999")) return 36;
    if (repository.ActivateProfile(darkId) || manager.Palette().accent != RGB(220, 180, 90)) return 37;
    {
        std::ofstream restore(darkFile, std::ios::binary | std::ios::trunc);
        restore.write(darkBytes.data(), static_cast<std::streamsize>(darkBytes.size()));
        if (!restore) return 38;
    }
    if (!repository.ActivateProfile(darkId) || manager.Palette().accent != RGB(12, 34, 56)) return 39;
    if (!repository.ActivateProfile(lightId)) return 40;

    // A profile edit remains isolated until explicitly saved to that profile.
    ThemeTokenRegistry transient;
    if (!manager.ExportTokens(transient) || !transient.SetColor("accent", RGB(1, 2, 3)) ||
        !manager.ImportTokens(transient)) return 19;
    if (!repository.ActivateProfile(darkId) || manager.Palette().accent != RGB(12, 34, 56)) return 20;

    if (!repository.DuplicateProfile(darkId)) return 21;
    auto profiles = repository.ListProfiles();
    const auto duplicate = std::find_if(profiles.begin(), profiles.end(),
        [](const auto& item) { return item.name == "Dark Copy"; });
    if (duplicate == profiles.end()) return 22;
    const auto duplicateId = duplicate->profileId;
    if (!repository.RenameProfile(duplicateId, "Night") ||
        repository.RenameProfile(duplicateId, "Dark")) return 23;
    {
        const auto metadataPath = root / L"Profiles" / std::filesystem::path(duplicateId) / L"profile.meta";
        std::ifstream metadataInput(metadataPath, std::ios::binary);
        const std::string metadataBytes((std::istreambuf_iterator<char>(metadataInput)),
            std::istreambuf_iterator<char>());
        if (metadataBytes.find("name_hex=4E69676874") == std::string::npos ||
            metadataBytes.find("metadata_checksum_fnv1a64=") == std::string::npos) return 56;
    }
    if (!repository.ActivateProfile(duplicateId)) return 42;
    ThemeTokenRegistry duplicateTokens;
    if (!manager.ExportTokens(duplicateTokens) ||
        !duplicateTokens.SetColor("accent", RGB(77, 88, 99)) ||
        !manager.ImportTokens(duplicateTokens) || !repository.SaveActiveProfile()) return 43;
    if (!repository.ActivateProfile(darkId) || manager.Palette().accent != RGB(12, 34, 56)) return 44;
    if (!repository.ActivateProfile(duplicateId) || manager.Palette().accent != RGB(77, 88, 99)) return 45;
    if (!repository.ActivateProfile(darkId)) return 46;
    if (!repository.DeleteProfile(duplicateId)) return 24;

    const auto exported = root / L"dark-export.gtheme";
    if (!repository.ExportProfile(darkId, exported)) return 25;
    const auto legacyV3 = root / L"legacy-v3.gtheme";
    std::filesystem::copy_file(exported, legacyV3, std::filesystem::copy_options::overwrite_existing, error);
    if (error || !ReplaceVersion(legacyV3, "3") || !repository.ImportProfile(legacyV3)) return 26;
    const auto importedProfiles = repository.ListProfiles();
    const auto importedV3 = std::find_if(importedProfiles.begin(), importedProfiles.end(),
        [](const auto& item) { return item.name == "legacy-v3"; });
    if (importedV3 == importedProfiles.end() ||
        !repository.ActivateProfile(importedV3->profileId) ||
        manager.Palette().accent != RGB(12, 34, 56) ||
        !manager.FindWidgetStyle("profile.test.widget") ||
        !manager.FindWidgetStateStyle("profile.test.widget", WidgetVisualState::Hover) ||
        !repository.ActivateProfile(darkId)) return 41;

    const auto future = root / L"future.gtheme";
    std::filesystem::copy_file(exported, future, std::filesystem::copy_options::overwrite_existing, error);
    if (error || !ReplaceVersion(future, "999") || repository.ImportProfile(future)) return 27;
    const auto empty = root / L"empty.gtheme";
    { std::ofstream output(empty, std::ios::binary); }
    if (repository.ImportProfile(empty)) return 28;

    if (!repository.SaveActiveProfile()) return 29;
    const auto activeBeforeRestart = repository.GetActiveProfile().profileId;
    {
        ThemeRepository restarted(root, manager, dispatcher);
        if (!restarted.InitializeRepository()) return 30;
        if (restarted.GetActiveProfile().profileId != activeBeforeRestart) return 31;
        if (manager.Palette().accent != RGB(12, 34, 56)) return 32;
        if (!manager.FindWidgetStyle("profile.test.widget") ||
            !manager.FindWidgetStateStyle("profile.test.widget", WidgetVisualState::Hover)) return 33;
    }

    // Profile identity and timestamps must survive independently of manifest.cfg.
    const auto beforeRecovery = repository.ListProfiles();
    const auto darkBeforeRecovery = std::find_if(beforeRecovery.begin(), beforeRecovery.end(),
        [&](const auto& item) { return item.profileId == darkId; });
    if (darkBeforeRecovery == beforeRecovery.end()) return 50;
    const auto darkNameBeforeRecovery = darkBeforeRecovery->name;
    const auto darkCreatedBeforeRecovery = darkBeforeRecovery->createdUnixSeconds;
    const auto darkModifiedBeforeRecovery = darkBeforeRecovery->modifiedUnixSeconds;
    if (!std::filesystem::exists(root / L"Profiles" / std::filesystem::path(darkId) / L"profile.meta"))
        return 51;

    // A damaged manifest must recover from independently persisted profile metadata
    // and the last active-profile pointer rather than silently dropping themes.
    {
        std::ofstream corrupt(root / L"manifest.cfg", std::ios::binary | std::ios::trunc);
        corrupt << "manifest_version=broken\n";
    }
    ThemeRepository recovered(root, manager, dispatcher);
    if (!recovered.InitializeRepository()) return 34;
    if (recovered.GetActiveProfile().profileId != activeBeforeRestart ||
        recovered.ListProfiles().size() < 3) return 35;
    const auto recoveredProfiles = recovered.ListProfiles();
    const auto darkAfterRecovery = std::find_if(recoveredProfiles.begin(), recoveredProfiles.end(),
        [&](const auto& item) { return item.profileId == darkId; });
    if (darkAfterRecovery == recoveredProfiles.end() ||
        darkAfterRecovery->name != darkNameBeforeRecovery ||
        darkAfterRecovery->createdUnixSeconds != darkCreatedBeforeRecovery ||
        darkAfterRecovery->modifiedUnixSeconds != darkModifiedBeforeRecovery) return 52;

    // Corrupt per-profile metadata must be rejected and rebuilt from the valid
    // theme payload without allowing malformed metadata into the manifest.
    const auto darkMetadata = root / L"Profiles" / std::filesystem::path(darkId) / L"profile.meta";
    {
        std::ofstream damaged(darkMetadata, std::ios::binary | std::ios::trunc);
        damaged << "profile_metadata_version=broken\n";
    }
    ThemeRepository metadataRecovery(root, manager, dispatcher);
    if (!metadataRecovery.InitializeRepository()) return 54;
    const auto repairedProfiles = metadataRecovery.ListProfiles();
    const auto repairedDark = std::find_if(repairedProfiles.begin(), repairedProfiles.end(),
        [&](const auto& item) { return item.profileId == darkId; });
    if (repairedDark == repairedProfiles.end() ||
        repairedDark->name != darkNameBeforeRecovery ||
        repairedDark->createdUnixSeconds != darkCreatedBeforeRecovery ||
        repairedDark->modifiedUnixSeconds != darkModifiedBeforeRecovery ||
        !std::filesystem::exists(darkMetadata)) return 55;

    // If the last active profile is corrupt and active-theme.cfg is unavailable,
    // the per-profile Default marker remains sufficient to select the fallback.
    if (!ReplaceVersion(darkFile, "999")) return 47;
    std::filesystem::remove(root / L"active-theme.cfg", error);
    if (error) return 53;
    ThemeRepository fallback(root, manager, dispatcher);
    if (!fallback.InitializeRepository()) return 48;
    if (fallback.GetActiveProfile().profileId != defaultProfileId ||
        manager.Palette().accent != ThemePalette{}.accent) return 49;

    CoUninitialize();
    return 0;
}
