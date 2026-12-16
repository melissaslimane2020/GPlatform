#include "GPlatform/Project/DependencyExtractorRegistry.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <charconv>
#include <system_error>
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <assimp/material.h>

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

        bool AddReference(const std::filesystem::path& projectRoot, const std::filesystem::path& owner, std::string value,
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
            std::error_code ec;
            const auto canonicalRoot = std::filesystem::weakly_canonical(projectRoot, ec);
            if (ec) { error = "Could not canonicalize project root"; return false; }
            const auto canonicalTarget = std::filesystem::weakly_canonical(owner.parent_path() / relative, ec);
            if (ec) { error = "Could not resolve dependency '" + value + "': " + ec.message(); return false; }
            const auto projectRelative = canonicalTarget.lexically_relative(canonicalRoot);
            if (projectRelative.empty() || projectRelative.is_absolute() ||
                projectRelative.has_root_name() || projectRelative.has_root_directory() ||
                *projectRelative.begin() == L"..")
            { error = "Dependency reference escapes the project root: " + value; return false; }
            output.push_back({projectRelative.lexically_normal(), value});
            return true;
        }

        bool ExtractGltf(const std::filesystem::path& projectRoot, const std::filesystem::path& path,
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
                        if (!uriClosed || !AddReference(projectRoot, path, uri, output, error)) return false;
                        i = p;
                    }
                }
            }
            return true;
        }

        bool ExtractObj(const std::filesystem::path& projectRoot, const std::filesystem::path& path,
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
                    if (!AddReference(projectRoot, path, value, output, error)) return false;
                }
                else
                {
                    std::istringstream names(value); std::string name;
                    while (names >> name) if (!AddReference(projectRoot, path, name, output, error)) return false;
                }
            }
            if (input.bad()) { error = "Failed while reading OBJ model"; return false; }
            return true;
        }

        bool ExtractMtl(const std::filesystem::path& projectRoot, const std::filesystem::path& path,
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
                if (!AddReference(projectRoot, path, filename, output, error)) return false;
            }
            if (input.bad()) { error = "Failed while reading MTL material"; return false; }
            return true;
        }

        bool ExtractShader(const std::filesystem::path& projectRoot, const std::filesystem::path& path,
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
                if (!AddReference(projectRoot, path, value, output, error)) return false;
            }
            if (input.bad()) { error = "Failed while reading shader asset"; return false; }
            return true;
        }

        bool ExtractFbx(const std::filesystem::path& projectRoot, const std::filesystem::path& path,
            std::vector<AssetDependencyReference>& output, std::string& error)
        {
            Assimp::Importer importer;
            const aiScene* scene = importer.ReadFile(path.string(), aiProcess_ValidateDataStructure);
            if (!scene || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) != 0)
            {
                error = "Assimp FBX import failed: " + importer.GetErrorString();
                return false;
            }
            const aiTextureType types[] = { aiTextureType_DIFFUSE, aiTextureType_SPECULAR,
                aiTextureType_AMBIENT, aiTextureType_EMISSIVE, aiTextureType_HEIGHT,
                aiTextureType_NORMALS, aiTextureType_SHININESS, aiTextureType_OPACITY,
                aiTextureType_DISPLACEMENT, aiTextureType_LIGHTMAP, aiTextureType_REFLECTION };
            std::set<std::wstring> unique;
            for (unsigned int m = 0; m < scene->mNumMaterials; ++m)
            {
                const aiMaterial* material = scene->mMaterials[m];
                if (!material) { error = "FBX contains a null material"; return false; }
                for (const auto type : types)
                    for (unsigned int n = 0; n < material->GetTextureCount(type); ++n)
                    {
                        aiString texture;
                        if (material->GetTexture(type, n, &texture) != AI_SUCCESS)
                        { error = "Assimp failed to read an FBX material texture"; return false; }
                        const std::string value = texture.C_Str();
                        if (value.empty()) continue;
                        if (value.front() == '*')
                        {
                            unsigned int index = 0;
                            const auto parsed = std::from_chars(value.data() + 1, value.data() + value.size(), index);
                            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
                                index >= scene->mNumTextures || !scene->mTextures[index])
                            { error = "FBX references an invalid embedded texture: " + value; return false; }
                            // Embedded texture payload remains inside the packaged FBX file.
                            continue;
                        }
                        std::vector<AssetDependencyReference> refs;
                        if (!AddReference(projectRoot, path, value, refs, error)) return false;
                        if (!refs.empty() && unique.insert(refs.front().relativePath.generic_wstring()).second)
                            output.push_back(std::move(refs.front()));
                    }
            }
            return true;
        }

        bool NoDependencies(const std::filesystem::path&, const std::filesystem::path&, std::vector<AssetDependencyReference>&, std::string&)
        { return true; }
    }

    DependencyExtractorRegistry::DependencyExtractorRegistry()
    {
        Register(AssetType::Model, [](const auto& root, const auto& path, auto& out, auto& error) {
            const auto ext = Lower(path.extension().string());
            if (ext == ".obj") return ExtractObj(root, path, out, error);
            if (ext == ".gltf" || ext == ".glb") return ExtractGltf(root, path, out, error);
            if (ext == ".fbx") return ExtractFbx(root, path, out, error);
            return NoDependencies(root, path, out, error);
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

    bool DependencyExtractorRegistry::Extract(AssetType type, const std::filesystem::path& projectRoot,
        const std::filesystem::path& assetPath,
        std::vector<AssetDependencyReference>& dependencies, std::string& error) const
    {
        const auto found = std::find_if(m_extractors.begin(), m_extractors.end(),
            [&](const auto& item) { return item.first == type; });
        if (found == m_extractors.end()) { error = "No dependency extractor registered for asset type"; return false; }
        dependencies.clear();
        return found->second(projectRoot, assetPath, dependencies, error);
    }
}
