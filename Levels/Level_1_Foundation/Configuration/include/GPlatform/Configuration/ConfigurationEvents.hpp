#pragma once
#include "ConfigurationValue.hpp"
#include "ConfigurationApply.hpp"
#include <cstdint>
#include <string>

namespace GPlatform::Configuration {

enum class ConfigurationChangeOperation {
    Set,
    Erase
};

struct ConfigurationChangedEvent {
    std::string key;
    ConfigurationValue old_value;
    ConfigurationValue new_value;
    std::uint64_t revision{};
    ConfigurationChangeOperation operation{ConfigurationChangeOperation::Set};
    ConfigurationApplyState application_state{ConfigurationApplyState::Applied};
    std::vector<ConfigurationApplyConsumerResult> application_results;
};

}
