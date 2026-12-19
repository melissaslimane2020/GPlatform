#include "GPlatform/Configuration/PlatformPaths.hpp"

#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace GPlatform::Configuration;

int main() {
    const auto root = std::filesystem::temp_directory_path() /
        "gplatform_configuration_platform_paths_test";
    std::error_code error;
    std::filesystem::remove_all(root, error);
    error.clear();

    try {
        std::filesystem::create_directories(root);
        const auto valid = root / "private" / "nested";
        const auto prepared = Platform::PreparePrivateDirectory(valid);
        if (!prepared || !std::filesystem::is_directory(valid))
            throw std::runtime_error("safe nested configuration directory was not created");

#if !defined(_WIN32)
        const auto outside = root / "outside";
        std::filesystem::create_directory(outside);
        const auto link = root / "linked";
        std::filesystem::create_directory_symlink(outside, link);
        const auto redirected = Platform::PreparePrivateDirectory(link / "must-not-exist");
        if (redirected)
            throw std::runtime_error("configuration directory creation accepted a symlink component");
        if (std::filesystem::exists(outside / "must-not-exist"))
            throw std::runtime_error("configuration directory creation traversed a symlink");
#endif

        std::filesystem::remove_all(root, error);
        std::cout << "Configuration platform path tests passed.\n";
        return 0;
    } catch (const std::exception& exception) {
        std::filesystem::remove_all(root, error);
        std::cerr << exception.what() << '\n';
        return 1;
    }
}
