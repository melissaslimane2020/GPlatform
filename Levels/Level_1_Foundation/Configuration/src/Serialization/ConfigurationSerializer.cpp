#include "GPlatform/Configuration/ConfigurationSerializer.hpp"
#include "GPlatform/Configuration/ConfigurationDeserializer.hpp"

#include <charconv>
#include <algorithm>
#include <iterator>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>

namespace GPlatform::Configuration {
namespace {
constexpr std::size_t kMaximumDocumentBytes = 16u * 1024u * 1024u;
constexpr std::size_t kMaximumContainerEntries = 100000u;
constexpr std::size_t kMaximumNestingDepth = 64u;

void AppendUnsigned(std::string& out, std::size_t value) {
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    out.append(buffer, result.ptr);
}

void AppendSigned(std::string& out, std::int64_t value) {
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    out.append(buffer, result.ptr);
}

bool AppendDouble(std::string& out, double value) {
    if (!std::isfinite(value)) return false;
    char buffer[128];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value,
                                      std::chars_format::general,
                                      std::numeric_limits<double>::max_digits10);
    if (result.ec != std::errc{}) return false;
    out.append(buffer, result.ptr);
    return true;
}

bool EncodeString(std::string& out, std::string_view value) {
    out.push_back('s');
    AppendUnsigned(out, value.size());
    out.push_back(':');
    out.append(value);
    return out.size() <= kMaximumDocumentBytes;
}

bool EncodeValue(std::string& out, const ConfigurationValue& value, std::size_t depth) {
    if (depth > kMaximumNestingDepth) return false;
    const auto& data = value.Data();
    if (std::holds_alternative<std::monostate>(data)) {
        out.push_back('n');
    } else if (const auto* boolean = std::get_if<bool>(&data)) {
        out += *boolean ? "b1" : "b0";
    } else if (const auto* integer = std::get_if<std::int64_t>(&data)) {
        out.push_back('i');
        AppendSigned(out, *integer);
        out.push_back(';');
    } else if (const auto* number = std::get_if<double>(&data)) {
        out.push_back('d');
        if (!AppendDouble(out, *number)) return false;
        out.push_back(';');
    } else if (const auto* string = std::get_if<std::string>(&data)) {
        return EncodeString(out, *string);
    } else if (const auto* array = std::get_if<ConfigurationValue::Array>(&data)) {
        if (array->size() > kMaximumContainerEntries) return false;
        out.push_back('a');
        AppendUnsigned(out, array->size());
        out.push_back(':');
        for (const auto& item : *array) {
            if (!EncodeValue(out, item, depth + 1)) return false;
        }
    } else if (const auto* object = std::get_if<ConfigurationValue::Object>(&data)) {
        if (object->size() > kMaximumContainerEntries) return false;
        out.push_back('o');
        AppendUnsigned(out, object->size());
        out.push_back(':');
        for (const auto& [key, item] : *object) {
            if (!EncodeString(out, key) || !EncodeValue(out, item, depth + 1)) return false;
        }
    } else {
        return false;
    }
    return out.size() <= kMaximumDocumentBytes;
}

class Parser {
public:
    explicit Parser(std::string_view input) : input_(input) {}

    ConfigurationResult<ConfigurationValue::Object> ParseDocument() {
        if (input_.size() > kMaximumDocumentBytes)
            return Failure("Configuration document exceeds the 16 MiB limit");
        if (!Consume("GPC2\n"))
            return Failure("Unsupported configuration format version");
        auto root = ParseValue(0);
        if (!root) return root.Error();
        if (!std::holds_alternative<ConfigurationValue::Object>(root.Value().Data()))
            return Failure("Configuration document root must be an object");
        if (position_ != input_.size())
            return Failure("Trailing data after configuration document");
        return std::get<ConfigurationValue::Object>(std::move(root.Value().Data()));
    }

private:
    ConfigurationResult<ConfigurationValue::Object> Failure(std::string message) const {
        return ConfigurationResult<ConfigurationValue::Object>::Failure(
            ConfigurationErrorCode::Parse, std::move(message));
    }

    ConfigurationResult<ConfigurationValue> ValueFailure(std::string message) const {
        return ConfigurationError{ConfigurationErrorCode::Parse, std::move(message), {}};
    }

    bool Consume(std::string_view token) {
        if (input_.substr(position_, token.size()) != token) return false;
        position_ += token.size();
        return true;
    }

    bool ReadUnsigned(std::size_t& value, char terminator) {
        const auto start = position_;
        while (position_ < input_.size() && input_[position_] >= '0' && input_[position_] <= '9')
            ++position_;
        if (start == position_ || position_ >= input_.size() || input_[position_] != terminator)
            return false;
        const auto result = std::from_chars(input_.data() + start, input_.data() + position_, value);
        if (result.ec != std::errc{} || result.ptr != input_.data() + position_) return false;
        ++position_;
        return true;
    }

    bool ReadDelimited(std::string_view& value, char terminator) {
        const auto end = input_.find(terminator, position_);
        if (end == std::string_view::npos) return false;
        value = input_.substr(position_, end - position_);
        position_ = end + 1;
        return !value.empty();
    }

    ConfigurationResult<ConfigurationValue> ParseValue(std::size_t depth) {
        if (depth > kMaximumNestingDepth) return ValueFailure("Maximum nesting depth exceeded");
        if (position_ >= input_.size()) return ValueFailure("Unexpected end of configuration document");
        const char tag = input_[position_++];
        if (tag == 'n') return ConfigurationValue{};
        if (tag == 'b') {
            if (Consume("0")) return ConfigurationValue(false);
            if (Consume("1")) return ConfigurationValue(true);
            return ValueFailure("Invalid boolean encoding");
        }
        if (tag == 'i') {
            std::string_view token;
            if (!ReadDelimited(token, ';')) return ValueFailure("Invalid integer encoding");
            std::int64_t value{};
            const auto parsed = std::from_chars(token.data(), token.data() + token.size(), value);
            if (parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size())
                return ValueFailure("Integer is out of range or malformed");
            return ConfigurationValue(value);
        }
        if (tag == 'd') {
            std::string_view token;
            if (!ReadDelimited(token, ';')) return ValueFailure("Invalid floating-point encoding");
            double value{};
            const auto parsed = std::from_chars(token.data(), token.data() + token.size(),
                                                 value, std::chars_format::general);
            if (parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size() ||
                !std::isfinite(value))
                return ValueFailure("Floating-point value is invalid or non-finite");
            return ConfigurationValue(value);
        }
        if (tag == 's') {
            std::size_t length{};
            if (!ReadUnsigned(length, ':') || length > kMaximumDocumentBytes ||
                length > input_.size() - position_)
                return ValueFailure("Invalid string length");
            std::string value(input_.substr(position_, length));
            position_ += length;
            return ConfigurationValue(std::move(value));
        }
        if (tag == 'a' || tag == 'o') {
            std::size_t count{};
            if (!ReadUnsigned(count, ':') || count > kMaximumContainerEntries)
                return ValueFailure("Invalid container entry count");
            if (tag == 'a') {
                ConfigurationValue::Array values;
                values.reserve(count);
                for (std::size_t i = 0; i < count; ++i) {
                    auto item = ParseValue(depth + 1);
                    if (!item) return item.Error();
                    values.push_back(std::move(item.Value()));
                }
                return ConfigurationValue(std::move(values));
            }
            ConfigurationValue::Object values;
            for (std::size_t i = 0; i < count; ++i) {
                if (position_ >= input_.size() || input_[position_++] != 's')
                    return ValueFailure("Object key must be a string");
                std::size_t length{};
                if (!ReadUnsigned(length, ':') || length > kMaximumDocumentBytes ||
                    length > input_.size() - position_)
                    return ValueFailure("Invalid object key length");
                std::string key(input_.substr(position_, length));
                position_ += length;
                auto item = ParseValue(depth + 1);
                if (!item) return item.Error();
                if (!values.emplace(std::move(key), std::move(item.Value())).second)
                    return ValueFailure("Duplicate object key");
            }
            return ConfigurationValue(std::move(values));
        }
        return ValueFailure("Unknown configuration value type tag");
    }

    std::string_view input_;
    std::size_t position_{0};
};
ConfigurationResult<ConfigurationValue::Object> ParseLegacyV1(std::string_view data) {
    if (data.size() > kMaximumDocumentBytes)
        return ConfigurationResult<ConfigurationValue::Object>::Failure(
            ConfigurationErrorCode::Parse, "Legacy configuration document exceeds the size limit");
    constexpr std::string_view header = "# GPlatform Configuration v1\n";
    if (data.substr(0, header.size()) != header)
        return ConfigurationResult<ConfigurationValue::Object>::Failure(
            ConfigurationErrorCode::Parse, "Invalid legacy configuration header");

    auto unescape = [](std::string_view source, std::string& output) -> bool {
        for (std::size_t i = 0; i < source.size(); ++i) {
            if (source[i] != '\\') {
                output.push_back(source[i]);
                continue;
            }
            if (i + 2 >= source.size()) return false;
            auto hex = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            const int high = hex(source[i + 1]);
            const int low = hex(source[i + 2]);
            if (high < 0 || low < 0) return false;
            output.push_back(static_cast<char>((high << 4) | low));
            i += 2;
        }
        return true;
    };

    ConfigurationValue::Object values;
    std::size_t position = header.size();
    while (position < data.size()) {
        const auto end = data.find('\n', position);
        const auto lineEnd = end == std::string_view::npos ? data.size() : end;
        const auto line = data.substr(position, lineEnd - position);
        position = end == std::string_view::npos ? data.size() : end + 1;
        if (line.empty() || line.front() == '#') continue;
        const auto separator = line.find('=');
        if (separator == std::string_view::npos)
            return ConfigurationResult<ConfigurationValue::Object>::Failure(
                ConfigurationErrorCode::Parse, "Missing '=' in legacy configuration entry");

        std::string key;
        if (!unescape(line.substr(0, separator), key))
            return ConfigurationResult<ConfigurationValue::Object>::Failure(
                ConfigurationErrorCode::Parse, "Malformed escape in legacy configuration key");
        const auto encoded = line.substr(separator + 1);
        ConfigurationValue value;
        if (encoded.substr(0, 2) == "s:") {
            std::string decoded;
            if (!unescape(encoded.substr(2), decoded))
                return ConfigurationResult<ConfigurationValue::Object>::Failure(
                    ConfigurationErrorCode::Parse, "Malformed escape in legacy string value");
            value = ConfigurationValue(std::move(decoded));
        } else if (encoded == "b:true") {
            value = ConfigurationValue(true);
        } else if (encoded == "b:false") {
            value = ConfigurationValue(false);
        } else if (encoded.substr(0, 2) == "i:") {
            const auto token = encoded.substr(2);
            std::int64_t parsedValue{};
            const auto parsed = std::from_chars(token.data(), token.data() + token.size(), parsedValue);
            if (token.empty() || parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size())
                return ConfigurationResult<ConfigurationValue::Object>::Failure(
                    ConfigurationErrorCode::Parse, "Invalid legacy integer value");
            value = ConfigurationValue(parsedValue);
        } else if (encoded.substr(0, 2) == "d:") {
            const auto token = encoded.substr(2);
            double parsedValue{};
            const auto parsed = std::from_chars(token.data(), token.data() + token.size(),
                                                 parsedValue, std::chars_format::general);
            if (token.empty() || parsed.ec != std::errc{} ||
                parsed.ptr != token.data() + token.size() || !std::isfinite(parsedValue))
                return ConfigurationResult<ConfigurationValue::Object>::Failure(
                    ConfigurationErrorCode::Parse, "Invalid legacy floating-point value");
            value = ConfigurationValue(parsedValue);
        } else if (encoded == "n:") {
            value = ConfigurationValue{};
        } else {
            return ConfigurationResult<ConfigurationValue::Object>::Failure(
                ConfigurationErrorCode::Unsupported,
                "Legacy configuration contains an unsupported value; refusing lossy import");
        }

        if (!values.emplace(std::move(key), std::move(value)).second)
            return ConfigurationResult<ConfigurationValue::Object>::Failure(
                ConfigurationErrorCode::Parse, "Duplicate key in legacy configuration document");
        if (values.size() > kMaximumContainerEntries)
            return ConfigurationResult<ConfigurationValue::Object>::Failure(
                ConfigurationErrorCode::Parse, "Legacy configuration has too many entries");
    }
    return values;
}


ConfigurationResult<ConfigurationValue::Object> ParseLegacyKeyValue(std::string_view data) {
    constexpr std::size_t maximumBytes = 16u * 1024u * 1024u;
    constexpr std::size_t maximumEntries = 100000u;
    if (data.size() > maximumBytes)
        return ConfigurationResult<ConfigurationValue::Object>::Failure(
            ConfigurationErrorCode::Parse, "Legacy configuration document exceeds the 16 MiB limit");
    const auto trim = [](std::string_view value) {
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) value.remove_prefix(1);
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.remove_suffix(1);
        return value;
    };
    const auto sensitive = [](std::string_view key) {
        std::string normalized;
        normalized.reserve(key.size());
        for (const unsigned char ch : key)
            if (std::isalnum(ch)) normalized.push_back(static_cast<char>(std::tolower(ch)));
        constexpr std::string_view markers[] = {
            "password", "passwd", "secret", "token", "apikey", "credential",
            "privatekey", "clientsecret", "authkey"
        };
        for (const auto marker : markers)
            if (normalized.find(marker) != std::string::npos) return true;
        return false;
    };
    ConfigurationValue::Object values;
    std::size_t position = 0;
    while (position < data.size()) {
        const auto end = data.find('\n', position);
        const auto lineEnd = end == std::string_view::npos ? data.size() : end;
        const auto line = trim(data.substr(position, lineEnd - position));
        position = end == std::string_view::npos ? data.size() : end + 1;
        if (line.empty() || line.front() == '#' || line.front() == ';') continue;
        const auto separator = line.find('=');
        if (separator == std::string_view::npos)
            return ConfigurationResult<ConfigurationValue::Object>::Failure(
                ConfigurationErrorCode::Parse, "Legacy configuration entry is missing '='");
        const auto key = trim(line.substr(0, separator));
        const auto value = trim(line.substr(separator + 1));
        if (key.empty())
            return ConfigurationResult<ConfigurationValue::Object>::Failure(
                ConfigurationErrorCode::Parse, "Legacy configuration contains an empty key");
        if (sensitive(key) && value.substr(0, 9) != "dpapi:v1:")
            return ConfigurationResult<ConfigurationValue::Object>::Failure(
                ConfigurationErrorCode::Security,
                "Legacy configuration contains an unprotected secret; refusing to migrate it into the generic store");
        if (!values.emplace(std::string(key), ConfigurationValue(std::string(value))).second)
            return ConfigurationResult<ConfigurationValue::Object>::Failure(
                ConfigurationErrorCode::Parse, "Legacy configuration contains a duplicate key");
        if (values.size() > maximumEntries)
            return ConfigurationResult<ConfigurationValue::Object>::Failure(
                ConfigurationErrorCode::Parse, "Legacy configuration contains too many entries");
    }
    return values;
}

} // namespace

ConfigurationResult<std::string> ConfigurationSerializer::Serialize(
    const ConfigurationValue::Object& values) const {
    std::string output = "GPC2\n";
    if (!EncodeValue(output, ConfigurationValue(values), 0) ||
        output.size() > kMaximumDocumentBytes) {
        return ConfigurationResult<std::string>::Failure(
            ConfigurationErrorCode::InvalidArgument,
            "Configuration contains unsupported, non-finite, oversized, or excessively nested values");
    }
    return output;
}

ConfigurationResult<ConfigurationValue::Object> ConfigurationDeserializer::Deserialize(
    std::string_view data) const {
    constexpr std::string_view legacyHeader = "# GPlatform Configuration v1\n";
    if (data.substr(0, legacyHeader.size()) == legacyHeader) {
        auto legacy = ParseLegacyV1(data);
        if (!legacy) return legacy;
        for (const auto& [key, value] : legacy.Value()) {
            std::string normalized;
            for (const unsigned char ch : key)
                if (std::isalnum(ch)) normalized.push_back(static_cast<char>(std::tolower(ch)));
            constexpr std::string_view markers[] = {
                "password", "passwd", "secret", "token", "apikey", "credential",
                "privatekey", "clientsecret", "authkey"
            };
            const bool sensitive = std::any_of(std::begin(markers), std::end(markers),
                [&](std::string_view marker) { return normalized.find(marker) != std::string::npos; });
            if (!sensitive) continue;
            const auto* stored = std::get_if<std::string>(&value.Data());
            if (!stored || stored->rfind("dpapi:v1:", 0) != 0)
                return ConfigurationResult<ConfigurationValue::Object>::Failure(
                    ConfigurationErrorCode::Security,
                    "Legacy configuration contains an unprotected secret; refusing to migrate it into the generic store");
        }
        return legacy;
    }
    constexpr std::string_view currentHeader = "GPC2\n";
    if (data.substr(0, currentHeader.size()) != currentHeader)
        return ParseLegacyKeyValue(data);
    return Parser(data).ParseDocument();
}
} // namespace GPlatform::Configuration
