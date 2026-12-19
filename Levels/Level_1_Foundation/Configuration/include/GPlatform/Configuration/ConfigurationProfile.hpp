#pragma once

#include "ConfigurationSchema.hpp"
#include "ConfigurationValue.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace GPlatform::Configuration {

// A portable, typed profile document. Values are ConfigurationValue instances,
// never untyped key=value strings. Parent order is significant only for
// independent parents; conflicting inherited values are rejected.
struct ConfigurationProfile {
    std::string name;
    ConfigurationValue::Object values;
    std::vector<std::string> parents;
    std::uint32_t format_version{1};
    std::uint32_t schema_contract_version{1};
    std::uint32_t minimum_reader_version{1};
    ConfigurationScope scope{ConfigurationScope::Global};
    std::string scope_id;
    std::string source{"local"};
    std::string owner;
    std::string description;
};

} // namespace GPlatform::Configuration
