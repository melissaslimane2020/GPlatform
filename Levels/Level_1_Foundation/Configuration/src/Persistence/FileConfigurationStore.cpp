#include "GPlatform/Configuration/ConfigurationStore.hpp"
#include "GPlatform/Configuration/ConfigurationSerializer.hpp"
#include "GPlatform/Configuration/ConfigurationDeserializer.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <utility>
#include <limits>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace GPlatform::Configuration {
namespace {
constexpr std::uintmax_t kMaximumConfigurationFileBytes = 16u * 1024u * 1024u;

class FileStore final : public ConfigurationStore {
    std::string path_;

public:
    explicit FileStore(std::string path) : path_(std::move(path)) {}

    ConfigurationResult<ConfigurationSnapshot> Load() override {
        std::error_code sizeError;
        const auto size = std::filesystem::file_size(path_, sizeError);
        if (sizeError) {
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Io, "Cannot determine configuration file size: " + sizeError.message(), path_);
        }
        if (size > kMaximumConfigurationFileBytes) {
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Corrupt, "Configuration file exceeds the 16 MiB limit", path_);
        }

        std::ifstream file(path_, std::ios::binary);
        if (!file) {
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Io, "Cannot open configuration file", path_);
        }

        std::string data(static_cast<std::size_t>(size), '\0');
        if (size > 0) {
            file.read(data.data(), static_cast<std::streamsize>(size));
            if (file.gcount() != static_cast<std::streamsize>(size) || file.bad()) {
                return ConfigurationResult<ConfigurationSnapshot>::Failure(
                    ConfigurationErrorCode::Io, "Failed or incomplete read of configuration file", path_);
            }
        }
        char unexpectedByte{};
        if (file.get(unexpectedByte)) {
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Corrupt, "Configuration file changed while being read", path_);
        }
        if (!file.eof() && file.fail()) {
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Io, "Failed while checking configuration file boundary", path_);
        }

        ConfigurationDeserializer deserializer;
        auto parsed = deserializer.Deserialize(data);
        if (!parsed) return parsed.Error();

        ConfigurationSnapshot snapshot;
        snapshot.values = std::move(parsed.Value());
        return snapshot;
    }

    ConfigurationResult<void> Save(const ConfigurationSnapshot& snapshot) override {
        ConfigurationSerializer serializer;
        auto data = serializer.Serialize(snapshot.values);
        if (!data) return data.Error();

        const auto temporaryPath = path_ + ".tmp";
        {
            std::ofstream file(temporaryPath, std::ios::binary | std::ios::trunc);
            if (!file) {
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Io, "Cannot create temporary configuration file", temporaryPath);
            }
            file.write(data.Value().data(), static_cast<std::streamsize>(data.Value().size()));
            file.flush();
            if (!file) {
                file.close();
                std::error_code cleanupError;
                std::filesystem::remove(temporaryPath, cleanupError);
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Io, "Failed writing temporary configuration file", temporaryPath);
            }
        }

#if defined(_WIN32)
        const std::filesystem::path temporaryFile(temporaryPath);
        const std::filesystem::path destinationFile(path_);
        if (!::MoveFileExW(temporaryFile.c_str(), destinationFile.c_str(),
                           MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            const auto error = ::GetLastError();
            std::error_code cleanupError;
            std::filesystem::remove(temporaryPath, cleanupError);
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Io,
                "Atomic configuration replacement failed with Win32 error " + std::to_string(error),
                path_);
        }
#else
        std::error_code renameError;
        std::filesystem::rename(temporaryPath, path_, renameError);
        if (renameError) {
            std::error_code cleanupError;
            std::filesystem::remove(temporaryPath, cleanupError);
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Io, renameError.message(), path_);
        }
#endif
        return ConfigurationResult<void>::Success();
    }
};
} // namespace

std::shared_ptr<ConfigurationStore> CreateFileConfigurationStore(std::string path) {
    return std::make_shared<FileStore>(std::move(path));
}
} // namespace GPlatform::Configuration
