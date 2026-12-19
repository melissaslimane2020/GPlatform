#include "GPlatform/Configuration/ConfigurationRecovery.hpp"
#include "GPlatform/Configuration/ConfigurationDeserializer.hpp"
#include "GPlatform/Configuration/ConfigurationIntegrity.hpp"

#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <variant>
#include <utility>
#include <string_view>

namespace GPlatform::Configuration {
namespace {
constexpr std::uintmax_t kMaximumRecoveryFileBytes = 16u * 1024u * 1024u;
constexpr std::string_view kHeaderV1 = "GPCS1\n";
constexpr std::string_view kHeaderV2 = "GPCS2\n";
constexpr std::string_view kHeaderV3 = "GPCS3\n";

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
    const bool hasV3Header = payload.substr(0, kHeaderV3.size()) == kHeaderV3;
    constexpr std::string_view integrityMarker = "\nGPCS3-INTEGRITY-SHA256-V1=";
    if (hasV3Header) {
        const auto trailer = payload.rfind(integrityMarker);
        if (trailer == std::string_view::npos) {
            snapshot.integrity_upgrade_required = true;
        } else {
            const auto suppliedDigest = payload.substr(trailer + integrityMarker.size());
            if (suppliedDigest.size() != 64 ||
                suppliedDigest != Integrity::Sha256Hex(payload.substr(0, trailer)))
                return ConfigurationResult<ConfigurationSnapshot>::Failure(
                    ConfigurationErrorCode::Corrupt, "Recovery candidate integrity verification failed", path);
            payload = payload.substr(0, trailer);
            snapshot.integrity_upgrade_required = false;
        }
    } else {
        snapshot.integrity_upgrade_required = true;
    }
    const bool v3 = payload.substr(0, kHeaderV3.size()) == kHeaderV3;
    const bool v2 = payload.substr(0, kHeaderV2.size()) == kHeaderV2;
    const bool v1 = payload.substr(0, kHeaderV1.size()) == kHeaderV1;
    if (v1 || v2 || v3) {
        std::size_t cursor = v3 ? kHeaderV3.size() : (v2 ? kHeaderV2.size() : kHeaderV1.size());
        const auto revisionEnd = payload.find('\n', cursor);
        if (revisionEnd == std::string_view::npos || revisionEnd == cursor)
            return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt, "Recovery revision metadata is malformed", path);
        const auto revisionText = payload.substr(cursor, revisionEnd - cursor);
        const auto revisionResult = std::from_chars(revisionText.data(), revisionText.data() + revisionText.size(), snapshot.revision);
        if (revisionResult.ec != std::errc{} || revisionResult.ptr != revisionText.data() + revisionText.size())
            return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt, "Recovery revision metadata is invalid", path);
        cursor = revisionEnd + 1;
        if (v2 || v3) {
            const auto versionEnd = payload.find('\n', cursor);
            if (versionEnd == std::string_view::npos || versionEnd == cursor)
                return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt, "Recovery format version is malformed", path);
            const auto versionText = payload.substr(cursor, versionEnd - cursor);
            const auto versionResult = std::from_chars(versionText.data(), versionText.data() + versionText.size(), snapshot.format_version);
            if (versionResult.ec != std::errc{} || versionResult.ptr != versionText.data() + versionText.size() || snapshot.format_version == 0)
                return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt, "Recovery format version is invalid", path);
            cursor = versionEnd + 1;
        }
        if (v3) {
            const auto sizeEnd = payload.find('\n', cursor);
            if (sizeEnd == std::string_view::npos || sizeEnd == cursor)
                return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt, "Recovery metadata length is malformed", path);
            std::size_t metadataSize{};
            const auto sizeText = payload.substr(cursor, sizeEnd - cursor);
            const auto sizeResult = std::from_chars(sizeText.data(), sizeText.data() + sizeText.size(), metadataSize);
            cursor = sizeEnd + 1;
            if (sizeResult.ec != std::errc{} || sizeResult.ptr != sizeText.data() + sizeText.size() ||
                metadataSize > kMaximumRecoveryFileBytes || metadataSize > payload.size() - cursor)
                return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt, "Recovery metadata length is invalid", path);
            ConfigurationDeserializer metadataDeserializer;
            auto metadata = metadataDeserializer.Deserialize(payload.substr(cursor, metadataSize));
            if (!metadata) return metadata.Error();
            for (const auto& [key, value] : metadata.Value()) {
                const auto* textValue = std::get_if<std::string>(&value.Data());
                if (!textValue) return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt, "Recovery metadata value is not a string", path);
                if (key == "active_profile") snapshot.active_profile = *textValue;
                else if (key.rfind("source:", 0) == 0) snapshot.value_sources.emplace(key.substr(7), *textValue);
            }
            cursor += metadataSize;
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
