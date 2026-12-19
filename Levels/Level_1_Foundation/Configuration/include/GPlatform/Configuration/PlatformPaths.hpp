#pragma once
#include "ConfigurationResult.hpp"
#include <filesystem>
#include <string>
#include <string_view>

namespace GPlatform::Configuration::Platform {

#if defined(_WIN32)
std::wstring UserConfigurationDirectory();
#endif

// Android callers must supply Context.getFilesDir() (the app-private files root).
// Windows resolves the current user's known-folder location.
ConfigurationResult<std::filesystem::path> ResolveUserConfigurationDirectory(
    const std::filesystem::path& androidPrivateFilesRoot = {});
ConfigurationResult<std::filesystem::path> ResolveProjectConfigurationDirectory(
    const std::filesystem::path& configurationRoot, std::string_view projectId);
ConfigurationResult<void> PreparePrivateDirectory(const std::filesystem::path& directory);

}
