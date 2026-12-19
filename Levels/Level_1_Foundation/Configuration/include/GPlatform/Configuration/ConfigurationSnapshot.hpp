#pragma once
#include "ConfigurationValue.hpp"
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace GPlatform::Configuration {
struct ConfigurationSnapshot {
    std::uint64_t revision{0};
    ConfigurationValue::Object values;
    unsigned format_version{1};
    std::string active_profile;
    std::map<std::string, std::string, std::less<>> value_sources;
    // Paths whose values are protected at rest. The file store persists this
    // metadata beside ciphertext and never infers sensitivity from key names.
    std::vector<std::string> secret_keys;
    // Set by the file store when an older supported key version was decrypted.
    // The service rewrites the snapshot with the current key before publishing it.
    bool secret_rotation_required{false};
    // True when a legacy snapshot has no modern integrity trailer and must be rewritten.
    bool integrity_upgrade_required{false};
    // True when the file store accepted a legacy unkeyed snapshot and must rewrite it with HMAC.
    bool authentication_upgrade_required{false};
};
}
