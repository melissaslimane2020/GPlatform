#pragma once

#include <GPlatform/Runtime/Android/AndroidShaderArtifactLoader.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace GPlatform::Runtime::Android {

namespace shader_manifest_detail {
struct JsonValue {
    using Array = std::vector<JsonValue>;
    using Object = std::map<std::string, JsonValue, std::less<>>;
    using Storage = std::variant<std::nullptr_t, bool, std::int64_t,
                                 std::uint64_t, double, std::string, Array, Object>;
    Storage value{nullptr};
};

class JsonReader final {
public:
    explicit JsonReader(std::string_view input) noexcept : m_input(input) {}

    [[nodiscard]] bool Parse(JsonValue& output) {
        if (m_input.size() > 16u * 1024u * 1024u) return Fail("JSON document exceeds 16 MiB.");
        SkipWhitespace();
        if (!ReadValue(output, 0)) return false;
        SkipWhitespace();
        if (m_position != m_input.size()) return Fail("Trailing data after JSON document.");
        return true;
    }

    [[nodiscard]] const std::string& Error() const noexcept { return m_error; }

private:
    static constexpr std::size_t kMaximumDepth = 64;
    static constexpr std::size_t kMaximumNodes = 200000;
    static constexpr std::size_t kMaximumContainerItems = 100000;

    bool Fail(std::string message) {
        if (m_error.empty()) m_error = std::move(message);
        return false;
    }

    void SkipWhitespace() noexcept {
        while (m_position < m_input.size()) {
            const char ch = m_input[m_position];
            if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') break;
            ++m_position;
        }
    }

    bool Consume(char expected) noexcept {
        if (m_position >= m_input.size() || m_input[m_position] != expected) return false;
        ++m_position;
        return true;
    }

    static void AppendUtf8(std::string& output, std::uint32_t codepoint) {
        if (codepoint <= 0x7fu) {
            output.push_back(static_cast<char>(codepoint));
        } else if (codepoint <= 0x7ffu) {
            output.push_back(static_cast<char>(0xc0u | (codepoint >> 6u)));
            output.push_back(static_cast<char>(0x80u | (codepoint & 0x3fu)));
        } else if (codepoint <= 0xffffu) {
            output.push_back(static_cast<char>(0xe0u | (codepoint >> 12u)));
            output.push_back(static_cast<char>(0x80u | ((codepoint >> 6u) & 0x3fu)));
            output.push_back(static_cast<char>(0x80u | (codepoint & 0x3fu)));
        } else {
            output.push_back(static_cast<char>(0xf0u | (codepoint >> 18u)));
            output.push_back(static_cast<char>(0x80u | ((codepoint >> 12u) & 0x3fu)));
            output.push_back(static_cast<char>(0x80u | ((codepoint >> 6u) & 0x3fu)));
            output.push_back(static_cast<char>(0x80u | (codepoint & 0x3fu)));
        }
    }

    bool ReadHex4(std::uint32_t& value) {
        if (m_input.size() - m_position < 4) return Fail("Truncated JSON Unicode escape.");
        value = 0;
        for (unsigned i = 0; i < 4; ++i) {
            const char ch = m_input[m_position++];
            value <<= 4u;
            if (ch >= '0' && ch <= '9') value |= static_cast<std::uint32_t>(ch - '0');
            else if (ch >= 'a' && ch <= 'f') value |= static_cast<std::uint32_t>(ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F') value |= static_cast<std::uint32_t>(ch - 'A' + 10);
            else return Fail("Invalid JSON Unicode escape.");
        }
        return true;
    }

    bool ReadString(std::string& output) {
        if (!Consume('"')) return Fail("Expected JSON string.");
        output.clear();
        while (m_position < m_input.size()) {
            const unsigned char ch = static_cast<unsigned char>(m_input[m_position++]);
            if (ch == '"') return true;
            if (ch < 0x20u) return Fail("Unescaped control character in JSON string.");
            if (ch != '\\') {
                output.push_back(static_cast<char>(ch));
                continue;
            }
            if (m_position >= m_input.size()) return Fail("Truncated JSON escape.");
            const char escaped = m_input[m_position++];
            switch (escaped) {
            case '"': output.push_back('"'); break;
            case '\\': output.push_back('\\'); break;
            case '/': output.push_back('/'); break;
            case 'b': output.push_back('\b'); break;
            case 'f': output.push_back('\f'); break;
            case 'n': output.push_back('\n'); break;
            case 'r': output.push_back('\r'); break;
            case 't': output.push_back('\t'); break;
            case 'u': {
                std::uint32_t first = 0;
                if (!ReadHex4(first)) return false;
                std::uint32_t codepoint = first;
                if (first >= 0xd800u && first <= 0xdbffu) {
                    if (m_input.size() - m_position < 6 ||
                        m_input[m_position] != '\\' || m_input[m_position + 1] != 'u')
                        return Fail("Unpaired high surrogate in JSON string.");
                    m_position += 2;
                    std::uint32_t second = 0;
                    if (!ReadHex4(second) || second < 0xdc00u || second > 0xdfffu)
                        return Fail("Invalid low surrogate in JSON string.");
                    codepoint = 0x10000u + ((first - 0xd800u) << 10u) + (second - 0xdc00u);
                } else if (first >= 0xdc00u && first <= 0xdfffu) {
                    return Fail("Unpaired low surrogate in JSON string.");
                }
                AppendUtf8(output, codepoint);
                break;
            }
            default: return Fail("Unknown JSON escape sequence.");
            }
            if (output.size() > 1024u * 1024u) return Fail("JSON string exceeds 1 MiB.");
        }
        return Fail("Unterminated JSON string.");
    }

    bool ReadNumber(JsonValue& output) {
        const auto start = m_position;
        const bool negative = Consume('-');
        if (m_position >= m_input.size()) return Fail("Truncated JSON number.");
        if (m_input[m_position] == '0') {
            ++m_position;
            if (m_position < m_input.size() && m_input[m_position] >= '0' && m_input[m_position] <= '9')
                return Fail("Leading zero in JSON number.");
        } else {
            if (m_input[m_position] < '1' || m_input[m_position] > '9')
                return Fail("Invalid JSON number.");
            while (m_position < m_input.size() &&
                   m_input[m_position] >= '0' && m_input[m_position] <= '9') ++m_position;
        }
        bool floating = false;
        if (Consume('.')) {
            floating = true;
            const auto digits = m_position;
            while (m_position < m_input.size() &&
                   m_input[m_position] >= '0' && m_input[m_position] <= '9') ++m_position;
            if (digits == m_position) return Fail("Fractional JSON number has no digits.");
        }
        if (m_position < m_input.size() && (m_input[m_position] == 'e' || m_input[m_position] == 'E')) {
            floating = true;
            ++m_position;
            if (m_position < m_input.size() && (m_input[m_position] == '+' || m_input[m_position] == '-')) ++m_position;
            const auto digits = m_position;
            while (m_position < m_input.size() &&
                   m_input[m_position] >= '0' && m_input[m_position] <= '9') ++m_position;
            if (digits == m_position) return Fail("Exponent in JSON number has no digits.");
        }
        const auto token = m_input.substr(start, m_position - start);
        if (!floating) {
            if (negative) {
                std::int64_t value = 0;
                const auto parsed = std::from_chars(token.data(), token.data() + token.size(), value);
                if (parsed.ec == std::errc{} && parsed.ptr == token.data() + token.size()) {
                    output.value = value;
                    return true;
                }
            } else {
                std::uint64_t value = 0;
                const auto parsed = std::from_chars(token.data(), token.data() + token.size(), value);
                if (parsed.ec == std::errc{} && parsed.ptr == token.data() + token.size()) {
                    output.value = value;
                    return true;
                }
            }
            return Fail("JSON integer is outside the supported 64-bit range.");
        }
        double value = 0.0;
        const auto parsed = std::from_chars(token.data(), token.data() + token.size(),
                                            value, std::chars_format::general);
        if (parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size() || !std::isfinite(value))
            return Fail("Invalid or non-finite JSON number.");
        output.value = value;
        return true;
    }

    bool ReadValue(JsonValue& output, std::size_t depth) {
        if (depth > kMaximumDepth) return Fail("JSON nesting exceeds 64 levels.");
        if (++m_nodes > kMaximumNodes) return Fail("JSON node count exceeds the runtime limit.");
        SkipWhitespace();
        if (m_position >= m_input.size()) return Fail("Unexpected end of JSON document.");
        const char ch = m_input[m_position];
        if (ch == '"') {
            std::string value;
            if (!ReadString(value)) return false;
            output.value = std::move(value);
            return true;
        }
        if (ch == '{') {
            ++m_position;
            JsonValue::Object object;
            SkipWhitespace();
            if (Consume('}')) { output.value = std::move(object); return true; }
            while (true) {
                SkipWhitespace();
                std::string key;
                if (!ReadString(key)) return false;
                SkipWhitespace();
                if (!Consume(':')) return Fail("Expected ':' after JSON object key.");
                JsonValue value;
                if (!ReadValue(value, depth + 1)) return false;
                if (!object.emplace(std::move(key), std::move(value)).second)
                    return Fail("Duplicate JSON object key.");
                if (object.size() > kMaximumContainerItems) return Fail("JSON object exceeds the item limit.");
                SkipWhitespace();
                if (Consume('}')) break;
                if (!Consume(',')) return Fail("Expected ',' or '}' in JSON object.");
            }
            output.value = std::move(object);
            return true;
        }
        if (ch == '[') {
            ++m_position;
            JsonValue::Array array;
            SkipWhitespace();
            if (Consume(']')) { output.value = std::move(array); return true; }
            while (true) {
                JsonValue value;
                if (!ReadValue(value, depth + 1)) return false;
                array.push_back(std::move(value));
                if (array.size() > kMaximumContainerItems) return Fail("JSON array exceeds the item limit.");
                SkipWhitespace();
                if (Consume(']')) break;
                if (!Consume(',')) return Fail("Expected ',' or ']' in JSON array.");
            }
            output.value = std::move(array);
            return true;
        }
        if (m_input.substr(m_position, 4) == "true") {
            m_position += 4; output.value = true; return true;
        }
        if (m_input.substr(m_position, 5) == "false") {
            m_position += 5; output.value = false; return true;
        }
        if (m_input.substr(m_position, 4) == "null") {
            m_position += 4; output.value = nullptr; return true;
        }
        if (ch == '-' || (ch >= '0' && ch <= '9')) return ReadNumber(output);
        return Fail("Unexpected token in JSON document.");
    }

    std::string_view m_input;
    std::size_t m_position{0};
    std::size_t m_nodes{0};
    std::string m_error;
};

inline const JsonValue* Member(const JsonValue& value, std::string_view key) noexcept {
    const auto* object = std::get_if<JsonValue::Object>(&value.value);
    if (!object) return nullptr;
    const auto found = object->find(key);
    return found == object->end() ? nullptr : &found->second;
}

inline const std::string* String(const JsonValue& value, std::string_view key) noexcept {
    const auto* member = Member(value, key);
    return member ? std::get_if<std::string>(&member->value) : nullptr;
}

inline std::optional<std::uint64_t> Unsigned(const JsonValue& value, std::string_view key) noexcept {
    const auto* member = Member(value, key);
    if (!member) return std::nullopt;
    if (const auto* number = std::get_if<std::uint64_t>(&member->value)) return *number;
    if (const auto* number = std::get_if<std::int64_t>(&member->value); number && *number >= 0)
        return static_cast<std::uint64_t>(*number);
    return std::nullopt;
}

inline std::string LowerAscii(std::string_view value) {
    std::string result(value);
    for (auto& ch : result)
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    return result;
}

inline bool EqualAsciiInsensitive(std::string_view left, std::string_view right) noexcept {
    if (left.size() != right.size()) return false;
    for (std::size_t i = 0; i < left.size(); ++i) {
        char a = left[i], b = right[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}
} // namespace shader_manifest_detail

class AndroidRuntimeShaderManifest final {
public:
    static constexpr std::string_view kSchema = "gplatform.android-runtime-manifest.v1";
    static constexpr std::string_view kAssetPath = "gplatform-runtime-manifest.json";

    struct Artifact {
        std::string id;
        std::string backend;
        std::string assetPath;
        std::string targetEnvironment;
        std::string spirvVersion;
        std::string stage;
        std::string entryPoint;
        std::string engineShaderAbiVersion;
        std::string interfaceHash;
        std::string sha256;
        std::uint64_t sizeBytes{0};
        std::vector<std::string> requiredCapabilities;
        std::vector<std::string_view> capabilityViews;

        [[nodiscard]] AndroidShaderArtifactDescriptor Descriptor() const noexcept {
            return {id, backend, assetPath, targetEnvironment, spirvVersion, stage,
                    entryPoint, engineShaderAbiVersion, interfaceHash, sha256,
                    sizeBytes, capabilityViews};
        }
    };

    [[nodiscard]] static bool Parse(std::string_view json,
                                    AndroidRuntimeShaderManifest& output,
                                    std::string& error) noexcept {
        try {
            shader_manifest_detail::JsonValue root;
            shader_manifest_detail::JsonReader reader(json);
            if (!reader.Parse(root)) { error = reader.Error(); return false; }
            const auto* schema = shader_manifest_detail::String(root, "schema");
            if (!schema || std::string_view(*schema) != kSchema) {
                error = "Runtime manifest schema must be gplatform.android-runtime-manifest.v1.";
                return false;
            }
            const auto* exportId = shader_manifest_detail::String(root, "exportId");
            const auto* project = shader_manifest_detail::Member(root, "project");
            const auto* projectId = project ? shader_manifest_detail::String(*project, "id") : nullptr;
            const auto* projectName = project ? shader_manifest_detail::String(*project, "name") : nullptr;
            const auto* projectVersion = project ? shader_manifest_detail::String(*project, "version") : nullptr;
            const auto* entryScene = shader_manifest_detail::String(root, "entrySceneId");
            const auto* runtimeApiVersion = shader_manifest_detail::String(root, "runtimeApiVersion");
            if (!exportId || exportId->empty() || !projectId || projectId->empty() ||
                !projectName || projectName->empty() || !projectVersion || projectVersion->empty() ||
                !entryScene || entryScene->empty() || !runtimeApiVersion || runtimeApiVersion->empty()) {
                error = "Runtime manifest export/project/entry-scene/runtime identity is incomplete.";
                return false;
            }

            const auto* renderer = shader_manifest_detail::Member(root, "renderer");
            const auto* backend = renderer ? shader_manifest_detail::String(*renderer, "backend") : nullptr;
            const auto* rendererCapabilitiesValue = renderer
                ? shader_manifest_detail::Member(*renderer, "requiredCapabilities") : nullptr;
            const auto* rendererCapabilities = rendererCapabilitiesValue
                ? std::get_if<shader_manifest_detail::JsonValue::Array>(&rendererCapabilitiesValue->value) : nullptr;
            if (!backend || (*backend != "vulkan" && *backend != "opengles") || !rendererCapabilities) {
                error = "Runtime manifest renderer backend/capability contract is invalid.";
                return false;
            }
            std::unordered_set<std::string> uniqueRendererCapabilities;
            for (const auto& value : *rendererCapabilities) {
                const auto* capability = std::get_if<std::string>(&value.value);
                if (!capability || capability->empty() || capability->size() > 128 ||
                    !uniqueRendererCapabilities.emplace(*capability).second) {
                    error = "Runtime renderer requiredCapabilities contains an invalid or duplicate value.";
                    return false;
                }
            }

            const auto* android = shader_manifest_detail::Member(root, "android");
            const auto* applicationId = android
                ? shader_manifest_detail::String(*android, "applicationId") : nullptr;
            const auto* abisValue = android ? shader_manifest_detail::Member(*android, "abis") : nullptr;
            const auto* abis = abisValue
                ? std::get_if<shader_manifest_detail::JsonValue::Array>(&abisValue->value) : nullptr;
            const auto* host = shader_manifest_detail::Member(root, "androidHost");
            std::optional<std::uint64_t> hostAbi;
            std::optional<std::uint64_t> assetAbi;
            if (host) {
                hostAbi = shader_manifest_detail::Unsigned(*host, "abiVersion");
                assetAbi = shader_manifest_detail::Unsigned(*host, "assetProviderApiVersion");
            }
            const auto* runtimeLibrary = host ? shader_manifest_detail::String(*host, "runtimeLibrary") : nullptr;
            const auto* gameActivityVersion = host ? shader_manifest_detail::String(*host, "gameActivityVersion") : nullptr;
            const auto* manifestPath = host ? shader_manifest_detail::String(*host, "runtimeManifestProviderPath") : nullptr;
            const auto* nativeLibraries = shader_manifest_detail::Member(root, "nativeLibraries");
            const auto* nativeLibraryMap = nativeLibraries
                ? std::get_if<shader_manifest_detail::JsonValue::Object>(&nativeLibraries->value) : nullptr;
            const auto* assets = shader_manifest_detail::Member(root, "assets");
            const auto* closureHash = assets ? shader_manifest_detail::String(*assets, "dependencyClosureSha256") : nullptr;
            const auto* dependenciesValue = assets ? shader_manifest_detail::Member(*assets, "dependencies") : nullptr;
            const auto* dependencies = dependenciesValue
                ? std::get_if<shader_manifest_detail::JsonValue::Array>(&dependenciesValue->value) : nullptr;
            const auto* documentsValue = shader_manifest_detail::Member(root, "contentDocuments");
            const auto* documents = documentsValue
                ? std::get_if<shader_manifest_detail::JsonValue::Array>(&documentsValue->value) : nullptr;
            const auto* integration = shader_manifest_detail::Member(root, "integration");
            if (!applicationId || applicationId->empty() || !abis || abis->empty() ||
                !std::all_of(abis->begin(), abis->end(), [](const auto& value) {
                    const auto* abi = std::get_if<std::string>(&value.value);
                    return abi && (*abi == "arm64-v8a" || *abi == "armeabi-v7a" ||
                                   *abi == "x86" || *abi == "x86_64");
                }) ||
                !hostAbi || *hostAbi != GPLATFORM_ANDROID_RUNTIME_ABI_V1 ||
                !assetAbi || *assetAbi != GPLATFORM_ANDROID_ASSET_API_V1 ||
                !runtimeLibrary || *runtimeLibrary != "libgplatform_runtime.so" ||
                !gameActivityVersion || gameActivityVersion->empty() ||
                !manifestPath || *manifestPath != kAssetPath ||
                !nativeLibraryMap || !closureHash ||
                !GPlatform::Renderer::Shaders::Android::IsSha256Hex(*closureHash) ||
                !dependencies || !documents || !integration ||
                !std::holds_alternative<shader_manifest_detail::JsonValue::Object>(integration->value)) {
                error = "Runtime manifest Android host, asset closure, native library or integration contract is invalid.";
                return false;
            }

            const auto* artifactsValue = shader_manifest_detail::Member(root, "shaderArtifacts");
            const auto* artifacts = artifactsValue
                ? std::get_if<shader_manifest_detail::JsonValue::Array>(&artifactsValue->value) : nullptr;
            if (!artifacts || artifacts->size() > 4096) {
                error = "Runtime manifest shaderArtifacts must be an array of at most 4096 entries.";
                return false;
            }

            AndroidRuntimeShaderManifest parsed;
            parsed.m_backend = *backend;
            std::unordered_set<std::string> ids;
            parsed.m_artifacts.reserve(artifacts->size());
            for (const auto& item : *artifacts) {
                Artifact artifact;
                const auto* id = shader_manifest_detail::String(item, "id");
                const auto* itemBackend = shader_manifest_detail::String(item, "backend");
                const auto* path = shader_manifest_detail::String(item, "path");
                const auto* target = shader_manifest_detail::String(item, "targetEnvironment");
                const auto* targetAlias = shader_manifest_detail::String(item, "target");
                if (!target || !targetAlias) {
                    error = "Runtime shader artifact must declare target and targetEnvironment.";
                    return false;
                }
                if (*target != *targetAlias) {
                    error = "Runtime shader target and targetEnvironment disagree.";
                    return false;
                }
                const auto* stage = shader_manifest_detail::String(item, "stage");
                const auto* entry = shader_manifest_detail::String(item, "entryPoint");
                const auto* sha = shader_manifest_detail::String(item, "sha256");
                const auto* sourceHash = shader_manifest_detail::String(item, "sourceHash");
                const auto* compiler = shader_manifest_detail::String(item, "compiler");
                const auto* compilerVersion = shader_manifest_detail::String(item, "compilerVersion");
                const auto size = shader_manifest_detail::Unsigned(item, "sizeBytes");
                if (!id || !itemBackend || !path || !stage || !entry || !sha ||
                    !sourceHash || !compiler || !compilerVersion || !size) {
                    error = "Runtime shader artifact is missing required identity, target, compiler, hash or size metadata.";
                    return false;
                }
                artifact.id = *id;
                artifact.backend = *itemBackend;
                artifact.assetPath = *path;
                artifact.targetEnvironment = *target;
                artifact.stage = *stage;
                artifact.entryPoint = *entry;
                artifact.sha256 = *sha;
                artifact.sizeBytes = *size;

                if (artifact.id.size() > 128 ||
                    !GPlatform::Renderer::Shaders::Android::IsStableShaderId(artifact.id) || artifact.backend != parsed.m_backend ||
                    !detail::IsSafeShaderAssetPath(artifact.assetPath) ||
                    !GPlatform::Renderer::Shaders::Android::IsSha256Hex(artifact.sha256) ||
                    !GPlatform::Renderer::Shaders::Android::IsSha256Hex(*sourceHash) ||
                    compiler->empty() || compilerVersion->empty() || artifact.sizeBytes == 0 ||
                    artifact.sizeBytes > 16u * 1024u * 1024u) {
                    error = "Runtime shader artifact contains unsafe identity, backend, path, hash or size metadata.";
                    return false;
                }
                const auto foldedId = shader_manifest_detail::LowerAscii(artifact.id);
                if (!ids.emplace(foldedId).second) {
                    error = "Runtime shader manifest contains duplicate artifact IDs.";
                    return false;
                }

                const auto* capsValue = shader_manifest_detail::Member(item, "requiredCapabilities");
                if (!capsValue) {
                    error = "Runtime shader artifact must declare requiredCapabilities.";
                    return false;
                }
                if (capsValue) {
                    const auto* caps = std::get_if<shader_manifest_detail::JsonValue::Array>(&capsValue->value);
                    if (!caps || caps->size() > 256) {
                        error = "requiredCapabilities must be an array of at most 256 entries.";
                        return false;
                    }
                    std::unordered_set<std::string> uniqueCapabilities;
                    for (const auto& capability : *caps) {
                        const auto* name = std::get_if<std::string>(&capability.value);
                        const bool safeName = name && !name->empty() && name->size() <= 128 &&
                            std::all_of(name->begin(), name->end(), [](unsigned char ch) {
                                return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                                       (ch >= '0' && ch <= '9') || ch == '_' || ch == '.' || ch == '-';
                            });
                        if (!safeName || !uniqueCapabilities.emplace(*name).second) {
                            error = "requiredCapabilities contains an invalid or duplicate value.";
                            return false;
                        }
                        artifact.requiredCapabilities.push_back(*name);
                    }
                }

                if (artifact.backend == "vulkan") {
                    const auto* spirv = shader_manifest_detail::String(item, "spirvVersion");
                    const auto* abi = shader_manifest_detail::String(item, "engineShaderAbiVersion");
                    const auto* interfaceHash = shader_manifest_detail::String(item, "interfaceHash");
                    const auto* contractSchema = shader_manifest_detail::String(item, "interfaceContractSchema");
                    const auto* contractHash = shader_manifest_detail::String(item, "interfaceContractSha256");
                    const auto* compilerHash = shader_manifest_detail::String(item, "compilerBinarySha256");
                    const auto* validatorHash = shader_manifest_detail::String(item, "validatorBinarySha256");
                    const auto* reflectorHash = shader_manifest_detail::String(item, "reflectorBinarySha256");
                    const auto* reflectionValue = shader_manifest_detail::Member(item, "reflection");
                    const auto* reflection = reflectionValue
                        ? std::get_if<shader_manifest_detail::JsonValue::Object>(&reflectionValue->value) : nullptr;
                    const bool supportedTarget = artifact.targetEnvironment == "vulkan1.0" ||
                        artifact.targetEnvironment == "vulkan1.1" ||
                        artifact.targetEnvironment == "vulkan1.2" ||
                        artifact.targetEnvironment == "vulkan1.3";
                    const bool supportedSpirv = spirv && (*spirv == "spv1.0" || *spirv == "spv1.3" ||
                        *spirv == "spv1.4" || *spirv == "spv1.5" || *spirv == "spv1.6");
                    const bool supportedStage = artifact.stage == "vert" || artifact.stage == "frag" ||
                        artifact.stage == "comp" || artifact.stage == "geom" || artifact.stage == "tesc" ||
                        artifact.stage == "tese" || artifact.stage == "mesh" || artifact.stage == "task";
                    if (!spirv || !abi || !interfaceHash || !contractSchema ||
                        *contractSchema != "gplatform.shader-interface-contract.v1" ||
                        !contractHash || !compilerHash || !validatorHash || !reflectorHash || !reflection ||
                        !GPlatform::Renderer::Shaders::Android::IsSha256Hex(*interfaceHash) ||
                        !GPlatform::Renderer::Shaders::Android::IsSha256Hex(*contractHash) ||
                        !GPlatform::Renderer::Shaders::Android::IsSha256Hex(*compilerHash) ||
                        !GPlatform::Renderer::Shaders::Android::IsSha256Hex(*validatorHash) ||
                        !GPlatform::Renderer::Shaders::Android::IsSha256Hex(*reflectorHash) ||
                        !supportedTarget || !supportedSpirv || !supportedStage ||
                        !GPlatform::Renderer::Shaders::Android::IsIdentifier(artifact.entryPoint) ||
                        abi->empty() || abi->size() > 64 ||
                        artifact.sizeBytes < 20 || artifact.sizeBytes % 4u != 0 ||
                        artifact.assetPath != "shaders/" + artifact.id + ".spv") {
                        error = "Vulkan runtime shader artifact lacks valid SPIR-V, ABI or interface metadata.";
                        return false;
                    }
                    artifact.spirvVersion = *spirv;
                    artifact.engineShaderAbiVersion = *abi;
                    artifact.interfaceHash = *interfaceHash;
                } else {
                    const auto* validation = shader_manifest_detail::String(item, "validationLevel");
                    const auto* language = shader_manifest_detail::String(item, "language");
                    const auto* languageVersion = shader_manifest_detail::String(item, "languageVersion");
                    const auto* runtimeCompile = shader_manifest_detail::Member(item, "runtimeCompilationRequired");
                    const auto* runtimeCompileFlag = runtimeCompile
                        ? std::get_if<bool>(&runtimeCompile->value) : nullptr;
                    if (artifact.targetEnvironment != "opengles3.0" ||
                        artifact.assetPath != "shaders/" + artifact.id + ".glsl" ||
                        !validation || *validation != "source-policy-only" ||
                        !language || *language != "glsl-es" ||
                        !languageVersion || *languageVersion != "300 es" ||
                        !runtimeCompileFlag || !*runtimeCompileFlag ||
                        artifact.entryPoint != "main" ||
                        (artifact.stage != "vert" && artifact.stage != "frag")) {
                        error = "GLES runtime shader artifact violates the source-only/runtime-compilation contract.";
                        return false;
                    }
                }
                parsed.m_artifacts.push_back(std::move(artifact));
            }
            // Build string_views only after the owning strings have reached their final
            // vector locations; this also handles small-string-optimized capability names.
            for (auto& artifact : parsed.m_artifacts) {
                artifact.capabilityViews.reserve(artifact.requiredCapabilities.size());
                for (const auto& capability : artifact.requiredCapabilities)
                    artifact.capabilityViews.emplace_back(capability);
            }
            output = std::move(parsed);
            error.clear();
            return true;
        } catch (...) {
            error = "Unable to allocate or parse the bounded Android runtime shader manifest.";
            return false;
        }
    }

    [[nodiscard]] static bool LoadFromHost(
        const GpAndroidRuntimeHostV1& host,
        AndroidRuntimeShaderManifest& output, std::string& error) noexcept {
        if (host.struct_size < sizeof(GpAndroidRuntimeHostV1) ||
            host.abi_version != GPLATFORM_ANDROID_RUNTIME_ABI_V1 ||
            !host.asset_store || !host.asset_api || !host.runtime_manifest_asset_path ||
            std::string_view(host.runtime_manifest_asset_path) != kAssetPath) {
            error = "Level 6 runtime host contract is incomplete or has an unsupported manifest path/ABI.";
            return false;
        }
        return LoadFromAssets(*host.asset_api, host.asset_store, output, error);
    }

    [[nodiscard]] static bool LoadFromAssets(
        const GpAndroidAssetApiV1& assetApi, void* assetStore,
        AndroidRuntimeShaderManifest& output, std::string& error) noexcept {
        if (assetApi.struct_size < sizeof(GpAndroidAssetApiV1) ||
            assetApi.abi_version != GPLATFORM_ANDROID_ASSET_API_V1 ||
            !assetApi.open || !assetApi.size || !assetApi.read || !assetApi.close || !assetStore) {
            error = "Level 2 Android asset API is incomplete or has an unsupported ABI.";
            return false;
        }
        void* asset = assetApi.open(assetStore, kAssetPath.data());
        if (!asset) { error = "Packaged gplatform-runtime-manifest.json could not be opened."; return false; }
        struct Guard {
            const GpAndroidAssetApiV1& api;
            void* asset;
            ~Guard() { if (asset) api.close(asset); }
        } guard{assetApi, asset};

        const auto size = assetApi.size(asset);
        if (size <= 0 || size > 16 * 1024 * 1024) {
            error = "Runtime manifest asset is empty or exceeds 16 MiB.";
            return false;
        }
        try {
            std::string json(static_cast<std::size_t>(size), '\0');
            std::size_t offset = 0;
            while (offset < json.size()) {
                const auto remaining = json.size() - offset;
                const auto count = assetApi.read(asset, json.data() + offset,
                                                  static_cast<std::uint64_t>(remaining));
                if (count <= 0 || static_cast<std::uint64_t>(count) > remaining) {
                    error = "Runtime manifest asset ended early or returned an invalid read length.";
                    return false;
                }
                offset += static_cast<std::size_t>(count);
            }
            return Parse(json, output, error);
        } catch (...) {
            error = "Unable to allocate the bounded runtime manifest asset buffer.";
            return false;
        }
    }

    [[nodiscard]] std::string_view Backend() const noexcept { return m_backend; }
    [[nodiscard]] std::size_t ArtifactCount() const noexcept { return m_artifacts.size(); }
    [[nodiscard]] const Artifact* Find(std::string_view id) const noexcept {
        const auto found = std::find_if(m_artifacts.begin(), m_artifacts.end(),
            [&](const Artifact& item) { return shader_manifest_detail::EqualAsciiInsensitive(item.id, id); });
        return found == m_artifacts.end() ? nullptr : &*found;
    }

    [[nodiscard]] bool LoadVulkanShaderModule(
        std::string_view id, const GpAndroidAssetApiV1& assetApi, void* assetStore,
        IAndroidVulkanShaderModuleDevice& device,
        const GPlatform::Renderer::Shaders::Android::ShaderDeviceProfile& deviceProfile,
        LoadedAndroidShaderModule& output, AndroidShaderLoadError& loadError,
        char* diagnostic = nullptr, std::size_t diagnosticCapacity = 0) const noexcept {
        if (m_backend != "vulkan") {
            loadError = AndroidShaderLoadError::UnsupportedBackend;
            detail::CopyAndroidShaderDiagnostic("Runtime manifest selects OpenGL ES; Vulkan module loading is unavailable.",
                                                diagnostic, diagnosticCapacity);
            return false;
        }
        const auto* artifact = Find(id);
        if (!artifact) {
            loadError = AndroidShaderLoadError::InvalidDescriptor;
            detail::CopyAndroidShaderDiagnostic("Shader artifact ID is absent from the runtime manifest.",
                                                diagnostic, diagnosticCapacity);
            return false;
        }
        return LoadAndroidVulkanShaderModule(assetApi, assetStore, device,
            artifact->Descriptor(), deviceProfile, output, loadError,
            diagnostic, diagnosticCapacity);
    }

private:
    std::string m_backend;
    std::vector<Artifact> m_artifacts;
};

} // namespace GPlatform::Runtime::Android
