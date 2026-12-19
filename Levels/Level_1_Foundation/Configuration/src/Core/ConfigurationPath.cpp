#include "GPlatform/Configuration/ConfigurationPath.hpp"

namespace GPlatform::Configuration {
namespace {
bool IsValidSegment(std::string_view segment) noexcept {
    if (segment.empty()) return false;
    for (const unsigned char c : segment) {
        const bool alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        const bool digit = c >= '0' && c <= '9';
        if (!alpha && !digit && c != '_' && c != '-') return false;
    }
    return true;
}
}

ConfigurationResult<ConfigurationPath> ConfigurationPath::Parse(std::string_view input) {
    if (input.empty())
        return ConfigurationResult<ConfigurationPath>::Failure(
            ConfigurationErrorCode::InvalidPath, "Path is empty");
    std::vector<std::string> segments;
    std::size_t begin = 0;
    while (begin <= input.size()) {
        const auto separator = input.find('.', begin);
        const auto end = separator == std::string_view::npos ? input.size() : separator;
        const auto segment = input.substr(begin, end - begin);
        if (!IsValidSegment(segment))
            return ConfigurationResult<ConfigurationPath>::Failure(
                ConfigurationErrorCode::InvalidPath,
                "Path contains an empty segment or unsupported character");
        segments.emplace_back(segment);
        if (separator == std::string_view::npos) break;
        begin = separator + 1;
    }
    return ConfigurationPath(std::move(segments));
}

ConfigurationResult<ConfigurationPath> ConfigurationPath::Create(std::vector<std::string> segments) {
    if (segments.empty())
        return ConfigurationResult<ConfigurationPath>::Failure(
            ConfigurationErrorCode::InvalidPath, "Path must contain at least one segment");
    for (const auto& segment : segments) {
        if (!IsValidSegment(segment))
            return ConfigurationResult<ConfigurationPath>::Failure(
                ConfigurationErrorCode::InvalidPath,
                "Path segment contains an empty value or unsupported character");
    }
    return ConfigurationPath(std::move(segments));
}

std::string ConfigurationPath::ToString() const {
    std::string result;
    for (const auto& segment : segments_) {
        if (!result.empty()) result.push_back('.');
        result += segment;
    }
    return result;
}

ConfigurationResult<ConfigurationPath> ConfigurationPath::Child(std::string segment) const {
    if (segments_.empty() || !IsValidSegment(segment))
        return ConfigurationResult<ConfigurationPath>::Failure(
            ConfigurationErrorCode::InvalidPath,
            "Cannot append an invalid segment to an empty or invalid path");
    auto result = segments_;
    result.push_back(std::move(segment));
    return ConfigurationPath(std::move(result));
}
}
