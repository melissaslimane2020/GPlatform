#pragma once
#include "ConfigurationResult.hpp"
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GPlatform::Configuration {
class ConfigurationPath {
    std::vector<std::string> segments_;
    explicit ConfigurationPath(std::vector<std::string> segments)
        : segments_(std::move(segments)) {}
public:
    ConfigurationPath() = default;
    static ConfigurationResult<ConfigurationPath> Parse(std::string_view);
    static ConfigurationResult<ConfigurationPath> Create(std::vector<std::string> segments);
    const std::vector<std::string>& Segments() const noexcept { return segments_; }
    std::string ToString() const;
    bool Empty() const noexcept { return segments_.empty(); }
    ConfigurationResult<ConfigurationPath> Child(std::string segment) const;
    friend bool operator==(const ConfigurationPath&, const ConfigurationPath&) = default;
};
}
