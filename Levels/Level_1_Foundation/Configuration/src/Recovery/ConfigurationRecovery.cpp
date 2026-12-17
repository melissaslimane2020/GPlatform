#include "GPlatform/Configuration/ConfigurationRecovery.hpp"
#include "GPlatform/Configuration/ConfigurationDeserializer.hpp"

#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace GPlatform::Configuration {
namespace {
constexpr std::uintmax_t kMaximumRecoveryFileBytes = 16u * 1024u * 1024u;
constexpr std::string_view kHeaderV1 = "GPCS1\n";
constexpr std::string_view kHeaderV2 = "GPCS2\n";

ConfigurationResult<ConfigurationSnapshot> ReadRecoveryCandidate(const std::string& path) {
    std::error_code sizeError;
    const auto size = std::filesystem::file_size(path, sizeError);
    if (sizeError) {
        return ConfigurationResult<ConfigurationSnapshot>::Failure(
            ConfigurationErrorCode::Io, sizeError.message(), path);
    }
    if (size > kMaximumRecoveryFileBytes) {
        return ConfigurationResult<ConfigurationSnapshot>::Failure(
            ConfigurationErrorCode::Corrupt, "Recovery candidate exceeds the 16 MiB limit", path);
    }

    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return ConfigurationResult<ConfigurationSnapshot>::Failure(
            ConfigurationErrorCode::Io, "Cannot open recovery candidate", path);
    }
    std::string data(static_cast<std::size_t>(size), '\0');
    if (size > 0) {
        file.read(data.data(), static_cast<std::streamsize>(size));
        if (file.gcount() != static_cast<std::streamsize>(size) || file.bad()) {
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Io, "Incomplete recovery candidate read", path);
        }
    }

    ConfigurationSnapshot snapshot;
    std::string_view payload(data);
    const bool v2 = payload.substr(0, kHeaderV2.size()) == kHeaderV2;
    const bool v1 = payload.substr(0, kHeaderV1.size()) == kHeaderV1;
    if (v1 || v2) {
        std::size_t cursor = v2 ? kHeaderV2.size() : kHeaderV1.size();
        const auto revisionEnd = payload.find('\n', cursor);
        if (revisionEnd == std::string_view::npos || revisionEnd == cursor) {
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Corrupt, "Recovery revision metadata is malformed", path);
        }
        const auto revisionText = payload.substr(cursor, revisionEnd - cursor);
        const auto revisionResult = std::from_chars(revisionText.data(), revisionText.data() + revisionText.size(),
                                                    snapshot.revision);
        if (revisionResult.ec != std::errc{} || revisionResult.ptr != revisionText.data() + revisionText.size()) {
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Corrupt, "Recovery revision metadata is invalid", path);
        }
        cursor = revisionEnd + 1;
        if (v2) {
            const auto versionEnd = payload.find('\n', cursor);
            if (versionEnd == std::string_view::npos || versionEnd == cursor) {
                return ConfigurationResult<ConfigurationSnapshot>::Failure(
                    ConfigurationErrorCode::Corrupt, "Recovery format version is malformed", path);
            }
            const auto versionText = payload.substr(cursor, versionEnd - cursor);
            const auto versionResult = std::from_chars(versionText.data(), versionText.data() + versionText.size(),
                                                        snapshot.format_version);
            if (versionResult.ec != std::errc{} || versionResult.ptr != versionText.data() + versionText.size() ||
                snapshot.format_version == 0) {
                return ConfigurationResult<ConfigurationSnapshot>::Failure(
                    ConfigurationErrorCode::Corrupt, "Recovery format version is invalid", path);
            }
            cursor = versionEnd + 1;
        }
        payload.remove_prefix(cursor);
    }

    ConfigurationDeserializer deserializer;
    auto values = deserializer.Deserialize(payload);
    if (!values) return values.Error();
    snapshot.values = std::move(values.Value());
    return snapshot;
}
}

ConfigurationResult<ConfigurationSnapshot> ConfigurationRecovery::Recover(
    const std::string& primary, const std::string& backup) const {
    auto primaryResult = ReadRecoveryCandidate(primary);
    if (primaryResult) return primaryResult;
    auto backupResult = ReadRecoveryCandidate(backup);
    if (backupResult) return backupResult;
    return ConfigurationResult<ConfigurationSnapshot>::Failure(
        ConfigurationErrorCode::Corrupt,
        "Neither primary nor backup configuration is readable; primary: " +
            primaryResult.Error().message + "; backup: " + backupResult.Error().message);
}
}
