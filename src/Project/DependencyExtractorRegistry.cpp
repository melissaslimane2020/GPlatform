#include "GPlatform/Project/DependencyExtractorRegistry.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>

namespace GPlatform::Project
{
    namespace
    {
        std::string Lower(std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return value;
        }

        std::string Trim(std::string value)
        {
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) return {};
            const auto last = value.find_last_not_of(" \t\r\n");
            return value.substr(first, last - first + 1);
        }

        bool ReadText(const std::filesystem::path& path, std::string& text, std::string& error)
        {
            std::ifstream input(path, std::ios::binary);
            if (!input) { error = "Could not open dependency-bearing asset: " + path.string(); return false; }
            text.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
            if (input.bad()) { error = "Could not read dependency-bearing asset: " + path.string(); return false; }
            return true;
        }

        bool AddReference(const std::filesystem::path& owner, std::string value,
            std::vector<AssetDependencyReference>& output, std::string& error)
        {
            value = Trim(std::move(value));
            if (value.empty()) return true;
            if ((value.front() == '"' && value.back() == '"') ||
                (value.front() == '\'' && value.back() == '\''))
                value = value.substr(1, value.size() - 2);
            if (value.empty() || value.find('\0') != std::string::npos) return true;
            const auto lower = Lower(value);
            if (lower.starts_with("data:")) return true;
            if (lower.find("://") != std::string::npos || value.starts_with("//"))
            { error = "External network dependency is not packageable: " + value; return false; }
            std::string decoded;
            for (std::size_t i = 0; i < value.size(); ++i)
            {
                if (value[i] == '%' && i + 2 < value.size())
                {
                    const auto hex = [](char c) -> int {
                        if (c >= '0' && c <= '9') return c - '0';
                        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
                    };
                    const int hi = hex(value[i + 1]), lo = hex(value[i + 2]);
                    if (hi < 0 || lo < 0) { error = "Malformed percent-encoding in dependency URI: " + value; return false; }
                    decoded.push_back(static_cast<char>((hi << 4) | lo)); i += 2;
                }
                else decoded.push_back(value[i]);
            }
            const std::filesystem::path relative(decoded);
            if (relative.empty() || relative.is_absolute() || relative.has_root_name() || relative.has_root_directory())
            { error = "Unsafe absolute dependency reference: " + value; return false; }
            const auto resolved = (owner.parent_path() / relative).lexically_normal();
            if (resolved.empty() || resolved.is_absolute() || resolved.has_root_name() || resolved.has_root_directory())
            { error = "Dependency reference resolves outside the project root: " + value; return false; }
            output.push_back({resolved, value});
            return true;
        }

        bool ExtractGltf(const std::filesystem::path& path,
            std::vector<AssetDependencyReference>& output, std::string& error)
        {
            std::string bytes;
            if (!ReadText(path, bytes, error)) return false;
            std::string json;
            if (path.extension() == L".glb")
            {
                if (bytes.size() < 20 || bytes.compare(0, 4, "glTF") != 0)
                { error = "Invalid GLB header: " + path.string(); return false; }
                const auto read32 = [&](std::size_t offset) {
                    return static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset])) |
                        (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset + 1])) << 8) |
                        (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset + 2])) << 16) |
                        (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset + 3])) << 24);
                };
                if (read32(4) != 2 || read32(8) != bytes.size())
                { error = "Unsupported or truncated GLB container: " + path.string(); return false; }
                const auto chunkLength = read32(12);
                if (read32(16) != 0x4e4f534a || chunkLength > bytes.size() - 20)
                { error = "GLB JSON chunk is invalid: " + path.string(); return false; }
                json.assign(bytes.data() + 20, chunkLength);
            }
            else json = std::move(bytes);

            // Scan JSON string tokens and collect values whose immediately preceding
            // property key is exactly "uri". Escaped quotes and backslashes are decoded.
            std::size_t i = 0;
            while (i < json.size())
            {
                if (json[i] != '"') { ++i; continue; }
                ++i; std::string token; bool escaped = false; bool closed = false;
                while (i < json.size())
                {
                    const char c = json[i++];
                    if (escaped)
                    {
                        switch (c) {
                        case '"': token.push_back('"'); break; case '\\': token.push_back('\\'); break;
                        case '/': token.push_back('/'); break; case 'n': token.push_back('\n'); break;
                        case 'r': token.push_back('\r'); break; case 't': token.push_back('\t'); break;
                        default: token.push_back(c); break;
                        }
                        escaped = false;
                    }
                    else if (c == '\\') escaped = true;
                    else if (c == '"') { closed = true; break; }
                    else token.push_back(c);
                }
                if (!closed) { error = "Malformed JSON string in glTF asset: " + path.string(); return false; }
                std::size_t look = i;
                while (look < json.size() && std::isspace(static_cast<unsigned char>(json[look]))) ++look;
                if (look < json.size() && json[look] == ':')
                {
                    ++look; while (look < json.size() && std::isspace(static_cast<unsigned char>(json[look]))) ++look;
                    if (token == "uri" && look < json.size() && json[look] == '"')
                    {
                        // The next token is the URI value; decode it in the next scan iteration.
                        const auto valueStart = look + 1; std::string uri; bool uriEscape = false; bool uriClosed = false;
                        std::size_t p = valueStart;
                        while (p < json.size())
                        {
                            const char ch = json[p++];
                            if (uriEscape) { uri.push_back(ch); uriEscape = false; }
                            else if (ch == '\\') uriEscape = true;
                            else if (ch == '"') { uriClosed = true; break; }
                            else uri.push_back(ch);
                        }
                        if (!uriClosed || !AddReference(path, uri, output, error)) return false;
                        i = p;
                    }
                }
            }
            return true;
        }

        bool ExtractObj(const std::filesystem::path& path,
            std::vector<AssetDependencyReference>& output, std::string& error)
        {
            std::ifstream input(path);
            if (!input) { error = "Could not open OBJ model: " + path.string(); return false; }
            std::string line;
            while (std::getline(input, line))
            {
                std::istringstream stream(line); std::string directive;
                if (!(stream >> directive) || directive != "mtllib") continue;
                std::string value; std::getline(stream, value);
                value = Trim(value);
                if (!value.empty() && value.front() == '"')
                {
                    const auto end = value.find('"', 1);
                    if (end == std::string::npos) { error = "Malformed quoted mtllib reference"; return false; }
                    value = value.substr(1, end - 1);
                    if (!AddReference(path, value, output, error)) return false;
                }
                else
                {
                    std::istringstream names(value); std::string name;
                    while (names >> name) if (!AddReference(path, name, output, error)) return false;
                }
            }
            if (input.bad()) { error = "Failed while reading OBJ model"; return false; }
            return true;
        }

        bool ExtractMtl(const std::filesystem::path& path,
            std::vector<AssetDependencyReference>& output, std::string& error)
        {
            std::ifstream input(path);
            if (!input) { error = "Could not open MTL material: " + path.string(); return false; }
            static const std::set<std::string> mapDirectives{
                "map_ka","map_kd","map_ks","map_ke","map_ns","map_d","map_bump","bump",
                "disp","decal","norm","refl","map_pr","map_pm","map_ao"
            };
            std::string line;
            while (std::getline(input, line))
            {
                std::istringstream stream(line); std::string directive;
                if (!(stream >> directive) || !mapDirectives.contains(Lower(directive))) continue;
                std::string remainder; std::getline(stream, remainder); remainder = Trim(remainder);
                if (remainder.empty()) continue;
                std::string filename;
                if (remainder.front() == '"')
                {
                    const auto end = remainder.find('"', 1);
                    if (end == std::string::npos) { error = "Malformed quoted MTL texture path"; return false; }
                    filename = remainder.substr(1, end - 1);
                }
                else
                {
                    std::istringstream tokens(remainder); std::string token;
                    while (tokens >> token) filename = token;
                }
                if (!AddReference(path, filename, output, error)) return false;
            }
            if (input.bad()) { error = "Failed while reading MTL material"; return false; }
            return true;
        }

        bool ExtractShader(const std::filesystem::path& path,
            std::vector<AssetDependencyReference>& output, std::string& error)
        {
            std::ifstream input(path);
            if (!input) { error = "Could not open shader asset: " + path.string(); return false; }
            std::string line;
            while (std::getline(input, line))
            {
                const auto first = line.find_first_not_of(" \t");
                if (first == std::string::npos || line.compare(first, 8, "#include") != 0) continue;
                auto value = Trim(line.substr(first + 8));
                if (!value.empty() && value.front() == '<') continue; // System include.
                if (!AddReference(path, value, output, error)) return false;
            }
            if (input.bad()) { error = "Failed while reading shader asset"; return false; }
            return true;
        }

        bool NoDependencies(const std::filesystem::path&, std::vector<AssetDependencyReference>&, std::string&)
        { return true; }
    }

    DependencyExtractorRegistry::DependencyExtractorRegistry()
    {
        Register(AssetType::Model, [](const auto& path, auto& out, auto& error) {
            const auto ext = Lower(path.extension().string());
            if (ext == ".obj") return ExtractObj(path, out, error);
            if (ext == ".gltf" || ext == ".glb") return ExtractGltf(path, out, error);
            if (ext == ".fbx")
            {
                error = "FBX external media references are not yet decoded by the dependency extractor; export is stopped to avoid a package with missing textures.";
                return false;
            }
            return NoDependencies(path, out, error);
        });
        Register(AssetType::Material, ExtractMtl);
        Register(AssetType::Shader, ExtractShader);
        for (const auto type : {AssetType::Texture, AssetType::Audio, AssetType::NativeMesh, AssetType::Video, AssetType::Unknown})
            Register(type, NoDependencies);
    }

    bool DependencyExtractorRegistry::Register(AssetType type, Extractor extractor)
    {
        if (!extractor) return false;
        const auto found = std::find_if(m_extractors.begin(), m_extractors.end(),
            [&](const auto& item) { return item.first == type; });
        if (found != m_extractors.end()) return false;
        m_extractors.emplace_back(type, std::move(extractor));
        return true;
    }

    bool DependencyExtractorRegistry::Extract(AssetType type, const std::filesystem::path& assetPath,
        std::vector<AssetDependencyReference>& dependencies, std::string& error) const
    {
        const auto found = std::find_if(m_extractors.begin(), m_extractors.end(),
            [&](const auto& item) { return item.first == type; });
        if (found == m_extractors.end()) { error = "No dependency extractor registered for asset type"; return false; }
        dependencies.clear();
        return found->second(assetPath, dependencies, error);
    }
}
