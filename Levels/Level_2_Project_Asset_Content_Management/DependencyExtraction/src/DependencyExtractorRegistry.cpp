#include "GPlatform/Project/DependencyExtractorRegistry.hpp"

#include <Windows.h>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <cctype>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <charconv>
#include <system_error>
#include <cstring>
#include <cwctype>
#include <limits>
#include <initializer_list>
#include <string_view>
#include <assimp/Importer.hpp>
#include <nlohmann/json.hpp>
#include <assimp/DefaultIOSystem.h>
#include <assimp/IOStream.hpp>
#include <assimp/ProgressHandler.hpp>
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

        std::string StripHashComment(const std::string& line)
        {
            bool quoted = false;
            char quote = 0;
            bool escaped = false;
            for (std::size_t i = 0; i < line.size(); ++i)
            {
                const char c = line[i];
                if (escaped) { escaped = false; continue; }
                if (c == '\\') { escaped = true; continue; }
                if (quoted)
                {
                    if (c == quote) quoted = false;
                    continue;
                }
                if (c == '"' || c == '\'') { quoted = true; quote = c; continue; }
                if (c == '#') return line.substr(0, i);
            }
            return line;
        }

        std::string StripShaderLineComment(const std::string& line)
        {
            bool quoted = false;
            bool escaped = false;
            for (std::size_t i = 0; i + 1 < line.size(); ++i)
            {
                const char c = line[i];
                if (escaped) { escaped = false; continue; }
                if (c == '\\' && quoted) { escaped = true; continue; }
                if (c == '"') { quoted = !quoted; continue; }
                if (!quoted && c == '/' && line[i + 1] == '/') return line.substr(0, i);
            }
            return line;
        }

        bool ReadTextSecure(const std::filesystem::path& projectRoot,const std::filesystem::path& assetPath,
            const DependencyExtractorRegistry::FileReadCallback& read,std::stop_token cancellation,std::string& text,std::string& error)
        {
            const auto relative=assetPath.is_absolute()?assetPath.lexically_relative(projectRoot):assetPath.lexically_normal();
            if(relative.empty()||relative.is_absolute()||relative.has_root_name()||relative.has_root_directory()) {
                error="Dependency extractor received a non-project-relative source path";return false;
            }
            std::vector<std::byte> bytes;
            if(cancellation.stop_requested()){error="Dependency file read cancelled";return false;}
            if(!read(relative,bytes,error,cancellation))return false;
            if(bytes.empty()) text.clear();
            else text.assign(reinterpret_cast<const char*>(bytes.data()),bytes.size());
            return true;
        }

        std::wstring FoldPath(std::wstring value)
        {
            std::transform(value.begin(),value.end(),value.begin(),
                [](wchar_t c){return static_cast<wchar_t>(std::towlower(c));});
            while(value.size()>4&&(value.back()==L'\\'||value.back()==L'/'))value.pop_back();
            return value;
        }
        std::wstring FinalPath(HANDLE file)
        {
            const DWORD needed=GetFinalPathNameByHandleW(file,nullptr,0,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
            if(!needed)return{};
            std::wstring path(needed,L'\0');
            const DWORD written=GetFinalPathNameByHandleW(file,path.data(),needed,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
            if(!written||written>=needed)return{};
            path.resize(written);return path;
        }
        bool IsWithinRoot(const std::filesystem::path& root,const std::filesystem::path& file)
        {
            HANDLE rootHandle=CreateFileW(root.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
            if(rootHandle==INVALID_HANDLE_VALUE)return false;
            const auto finalRoot=FoldPath(FinalPath(rootHandle));CloseHandle(rootHandle);
            const auto finalFile=FoldPath(file.native());
            return !finalRoot.empty()&&finalFile.size()>finalRoot.size()&&
                finalFile.compare(0,finalRoot.size(),finalRoot)==0&&
                (finalFile[finalRoot.size()]==L'\\'||finalFile[finalRoot.size()]==L'/');
        }
        bool ReadPinnedFile(const std::filesystem::path& projectRoot,const std::filesystem::path& relative,
            std::vector<std::byte>& bytes,std::string& error,std::stop_token cancellation)
        {
            if(cancellation.stop_requested()){error="Dependency file read cancelled";return false;}
            if(relative.empty()||relative.is_absolute()||relative.has_root_name()||relative.has_root_directory()) {
                error="Secure dependency read requires a project-relative path";return false;
            }
            for(const auto& part:relative)if(part==L".."){error="Dependency path contains parent traversal";return false;}
            std::error_code ec;
            const auto root=std::filesystem::canonical(projectRoot,ec);
            if(ec){error="Could not canonicalize project root";return false;}
            const auto candidate=(root/relative).lexically_normal();
            HANDLE file=CreateFileW(candidate.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
            if(file==INVALID_HANDLE_VALUE){error="Could not open dependency through a read handle: "+candidate.string();return false;}
            const auto final=std::filesystem::path(FinalPath(file));
            if(final.empty()||!IsWithinRoot(root,final)) {
                CloseHandle(file);error="Dependency handle resolves outside the project root";return false;
            }
            LARGE_INTEGER size{};
            if(!GetFileSizeEx(file,&size)||size.QuadPart<0||size.QuadPart>512LL*1024LL*1024LL) {
                CloseHandle(file);error="Dependency file size is invalid or exceeds 512 MiB";return false;
            }
            bytes.resize(static_cast<std::size_t>(size.QuadPart));
            std::size_t offset=0;bool ok=true;
            while(offset<bytes.size()) {
                if(cancellation.stop_requested()){CloseHandle(file);bytes.clear();error="Dependency file read cancelled";return false;}
                const DWORD chunk=static_cast<DWORD>((std::min)(bytes.size()-offset,static_cast<std::size_t>(1U<<30)));
                DWORD got=0;
                if(!ReadFile(file,bytes.data()+offset,chunk,&got,nullptr)||got==0){ok=false;break;}
                offset+=got;
            }
            CloseHandle(file);
            if(!ok||offset!=bytes.size()){error="Pinned dependency read was incomplete";return false;}
            return true;
        }

        bool ResolveAssimpDependency(const std::filesystem::path& root,const std::filesystem::path& owner,
            const char* requested,std::filesystem::path& relative)
        {
            if(!requested||!*requested)return false;
            const auto text=std::string(requested);
            if(text.find("://")!=std::string::npos||text.starts_with("data:"))return false;
            if(text.find('\\')!=std::string::npos)return false;
            const auto path=std::filesystem::u8path(text);
            if(path.is_absolute()||path.has_root_name()||path.has_root_directory())return false;
            for(const auto& component:path)if(component==L"..")return false;
            std::error_code ec;
            const auto canonicalRoot=std::filesystem::weakly_canonical(root,ec);
            if(ec)return false;
            const auto ownerAbsolute=owner.is_absolute()?owner:(canonicalRoot/owner);
            const auto candidate=std::filesystem::weakly_canonical(
                path.is_absolute()?path:(ownerAbsolute.parent_path()/path),ec);
            if(ec)return false;
            relative=candidate.lexically_relative(canonicalRoot);
            if(relative.empty()||relative.is_absolute()||relative.has_root_name()||relative.has_root_directory()||
               *relative.begin()==L"..")return false;
            return true;
        }

        class DependencyProgressHandler final : public Assimp::ProgressHandler
        {
        public:
            explicit DependencyProgressHandler(std::stop_token token):m_token(token){}
            bool Update(float) override { return !m_token.stop_requested(); }
        private: std::stop_token m_token;
        };

        class DependencyMemoryStream final : public Assimp::IOStream
        {
        public:
            explicit DependencyMemoryStream(std::vector<std::byte> bytes):m_bytes(std::move(bytes)){}
            size_t Read(void* buffer,size_t size,size_t count) override {
                if(!buffer||!size||!count)return 0;
                const auto items=(std::min)(count,(m_bytes.size()-m_offset)/size);
                const auto bytes=items*size;if(bytes)std::memcpy(buffer,m_bytes.data()+m_offset,bytes);
                m_offset+=bytes;return items;
            }
            size_t Write(const void*,size_t,size_t) override{return 0;}
            aiReturn Seek(size_t offset,aiOrigin origin) override {
                size_t target=0;
                if(origin==aiOrigin_SET)target=offset;
                else if(origin==aiOrigin_CUR){if(offset>(std::numeric_limits<size_t>::max)()-m_offset)return aiReturn_FAILURE;target=m_offset+offset;}
                else if(origin==aiOrigin_END){if(offset>m_bytes.size())return aiReturn_FAILURE;target=m_bytes.size()-offset;}
                else return aiReturn_FAILURE;
                if(target>m_bytes.size())return aiReturn_FAILURE;m_offset=target;return aiReturn_SUCCESS;
            }
            size_t Tell() const override{return m_offset;}
            size_t FileSize() const override{return m_bytes.size();}
            void Flush() override{}
        private:std::vector<std::byte> m_bytes;size_t m_offset=0;
        };
        class SecureDependencyIOSystem final : public Assimp::DefaultIOSystem
        {
        public:
            SecureDependencyIOSystem(std::filesystem::path root,std::filesystem::path owner,
                DependencyExtractorRegistry::FileReadCallback read,std::stop_token cancellation)
                :m_root(std::move(root)),m_owner(std::move(owner)),m_read(std::move(read)),
                 m_cancellation(cancellation){}
            bool Exists(const char* file) const override {
                std::filesystem::path relative;return ResolveAssimpDependency(m_root,m_owner,file,relative);
            }
            Assimp::IOStream* Open(const char* file,const char* mode="rb") override {
                if(!mode||std::string_view(mode).find_first_of("wa+")!=std::string_view::npos)return nullptr;
                std::filesystem::path relative; if(!ResolveAssimpDependency(m_root,m_owner,file,relative))return nullptr;
                std::vector<std::byte> bytes;std::string error;
                if(!m_read(relative,bytes,error,m_cancellation))return nullptr;
                return new DependencyMemoryStream(std::move(bytes));
            }
        private:
            std::filesystem::path m_root,m_owner;
            DependencyExtractorRegistry::FileReadCallback m_read;
            std::stop_token m_cancellation;
        };

        bool AddReference(const std::filesystem::path& projectRoot, const std::filesystem::path& owner, std::string value,
            std::vector<AssetDependencyReference>& output, std::string& error)
        {
            value = Trim(std::move(value));
            if (value.empty()) return true;
            if ((value.front() == '"' && value.back() == '"') ||
                (value.front() == '\'' && value.back() == '\''))
                value = value.substr(1, value.size() - 2);
            if (value.empty()) { error = "Dependency URI is empty."; return false; }
            const auto lower = Lower(value);
            if (lower.starts_with("data:")) return true;
            const auto colon = value.find(':');
            const auto firstSeparator = value.find_first_of("/\\");
            const bool hasUriScheme = colon != std::string::npos &&
                (firstSeparator == std::string::npos || colon < firstSeparator) &&
                colon > 0 && std::isalpha(static_cast<unsigned char>(value.front()));
            if (hasUriScheme || lower.find("://") != std::string::npos ||
                value.starts_with("//") || value.starts_with("\\\\"))
            { error = "External URI schemes and network dependencies are not packageable: " + value; return false; }

            // URI fragments identify a subresource, not a different project file.
            if (const auto fragment = value.find('#'); fragment != std::string::npos)
                value.resize(fragment);
            if (value.empty()) { error = "Dependency URI has no file path."; return false; }

            std::string decoded;
            for (std::size_t i = 0; i < value.size(); ++i)
            {
                if (value[i] != '%') { decoded.push_back(value[i]); continue; }
                if (i + 2 >= value.size())
                { error = "Truncated percent-encoding in dependency URI: " + value; return false; }
                const auto hex = [](char c) -> int {
                    if (c >= '0' && c <= '9') return c - '0';
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
                };
                const int hi = hex(value[i + 1]), lo = hex(value[i + 2]);
                if (hi < 0 || lo < 0)
                { error = "Malformed percent-encoding in dependency URI: " + value; return false; }
                const auto decodedByte = static_cast<unsigned char>((hi << 4) | lo);
                if (decodedByte == '/' || decodedByte == '\\')
                { error = "Encoded path separators are not permitted in dependency URIs."; return false; }
                if (decodedByte == 0 || decodedByte < 0x20 || decodedByte == 0x7f)
                { error = "Control characters are not permitted in dependency URIs."; return false; }
                decoded.push_back(static_cast<char>(decodedByte));
                i += 2;
            }
            for (const unsigned char c : decoded)
                if (c == 0 || c < 0x20 || c == 0x7f)
                { error = "Control characters are not permitted in dependency URIs."; return false; }

            if (decoded.size() >= 2 &&
                std::isalpha(static_cast<unsigned char>(decoded[0])) && decoded[1] == ':')
            { error = "Drive-qualified dependency paths are not permitted."; return false; }

            if (decoded.find('\\') != std::string::npos)
            { error = "Alternate backslash separators are not permitted in dependency URIs."; return false; }
            std::filesystem::path relative;
            try { relative = std::filesystem::u8path(decoded); }
            catch (const std::exception&)
            { error = "Dependency URI is not valid UTF-8."; return false; }
            if (relative.empty() || relative.is_absolute() || relative.has_root_name() || relative.has_root_directory())
            { error = "Unsafe absolute dependency reference: " + value; return false; }
            for (const auto& component : relative)
                if (component == "..")
                { error = "Parent traversal is not permitted in dependency URIs: " + value; return false; }
            std::error_code ec;
            const auto canonicalRoot = std::filesystem::canonical(projectRoot, ec);
            if (ec) { error = "Could not canonicalize project root"; return false; }
            const auto ownerAbsolute = owner.is_absolute() ? owner : (canonicalRoot / owner);
            const auto canonicalTarget = std::filesystem::weakly_canonical(ownerAbsolute.parent_path() / relative, ec);
            if (ec) { error = "Could not resolve dependency '" + value + "': " + ec.message(); return false; }
            const auto projectRelative = canonicalTarget.lexically_relative(canonicalRoot);
            if (projectRelative.empty() || projectRelative.is_absolute() ||
                projectRelative.has_root_name() || projectRelative.has_root_directory() ||
                *projectRelative.begin() == L"..")
            { error = "Dependency reference escapes the project root: " + value; return false; }
            if (output.size() >= 100000)
            { error = "Extractor reference count exceeds the hard per-file limit."; return false; }
            output.push_back({ projectRelative.lexically_normal(), value });
            return true;
        }

        bool ExtractGltf(const std::filesystem::path& projectRoot, const std::filesystem::path& path,
            const DependencyExtractorRegistry::FileReadCallback& read,std::stop_token cancellation,
            std::vector<AssetDependencyReference>& output, std::string& error)
        {
            std::string bytes;
            if (!ReadTextSecure(projectRoot,path,read,cancellation,bytes,error)) return false;
            std::string jsonText;
            if (Lower(path.extension().string()) == ".glb")
            {
                const auto read32 = [&](std::size_t offset, std::uint32_t& value) {
                    if (offset > bytes.size() || bytes.size() - offset < 4) return false;
                    value = static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset])) |
                        (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset + 1])) << 8) |
                        (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset + 2])) << 16) |
                        (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset + 3])) << 24);
                    return true;
                };
                std::uint32_t version = 0, declaredLength = 0;
                if (bytes.size() < 20 || bytes.compare(0, 4, "glTF") != 0 ||
                    !read32(4, version) || !read32(8, declaredLength) ||
                    version != 2 || declaredLength != bytes.size())
                {
                    error = "Invalid GLB header, version, or declared total length.";
                    return false;
                }

                std::size_t offset = 12;
                bool jsonSeen = false;
                bool binSeen = false;
                while (offset < bytes.size())
                {
                    if (cancellation.stop_requested()) { error = "GLB dependency scan cancelled"; return false; }
                    if (bytes.size() - offset < 8) { error = "Truncated GLB chunk header."; return false; }
                    std::uint32_t chunkLength = 0, chunkType = 0;
                    if (!read32(offset, chunkLength) || !read32(offset + 4, chunkType))
                    { error = "Invalid GLB chunk header."; return false; }
                    offset += 8;
                    if ((chunkLength & 3U) != 0U || chunkLength > bytes.size() - offset)
                    { error = "GLB chunk length is unaligned, overflowing, or truncated."; return false; }

                    constexpr std::uint32_t JsonChunk = 0x4e4f534aU;
                    constexpr std::uint32_t BinChunk = 0x004e4942U;
                    if (!jsonSeen)
                    {
                        if (chunkType != JsonChunk || chunkLength == 0)
                        { error = "The first GLB chunk must be a non-empty JSON chunk."; return false; }
                        jsonText.assign(bytes.data() + offset, chunkLength);
                        jsonSeen = true;
                    }
                    else if (chunkType == BinChunk)
                    {
                        if (binSeen) { error = "GLB contains more than one BIN chunk."; return false; }
                        binSeen = true;
                    }
                    else
                    {
                        error = "GLB contains an unsupported or out-of-order chunk type.";
                        return false;
                    }
                    offset += chunkLength;
                }
                if (!jsonSeen || offset != bytes.size())
                { error = "GLB container does not end on a valid chunk boundary."; return false; }
            }
            else
            {
                jsonText = std::move(bytes);
            }

            if (cancellation.stop_requested()) { error = "glTF dependency scan cancelled"; return false; }
            struct ParseCancelled {};
            const auto parserCallback = [&](int, nlohmann::json::parse_event_t, nlohmann::json&) {
                if (cancellation.stop_requested()) throw ParseCancelled{};
                return true;
            };
            nlohmann::json document;
            try
            {
                document = nlohmann::json::parse(jsonText, parserCallback, true, false);
            }
            catch (const ParseCancelled&)
            {
                error = "glTF dependency scan cancelled";
                return false;
            }
            catch (const nlohmann::json::exception& exception)
            {
                error = std::string("Malformed glTF JSON: ") + exception.what();
                return false;
            }
            if (!document.is_object())
            {
                error = "glTF JSON top-level value is not an object.";
                return false;
            }
            const auto assetMetadata = document.find("asset");
            if (assetMetadata == document.end() || !assetMetadata->is_object() ||
                !assetMetadata->contains("version") || !(*assetMetadata)["version"].is_string() ||
                (*assetMetadata)["version"].get<std::string>() != "2.0")
            {
                error = "glTF asset.version must be the string '2.0'.";
                return false;
            }
            for (const auto* collectionName : { "buffers", "images" })
            {
                const auto collection = document.find(collectionName);
                if (collection == document.end()) continue;
                if (!collection->is_array())
                { error = std::string("glTF ") + collectionName + " must be an array."; return false; }
                for (const auto& item : *collection)
                {
                    if (!item.is_object())
                    { error = std::string("glTF ") + collectionName + " entries must be objects."; return false; }
                    const auto uri = item.find("uri");
                    if (uri != item.end() && !uri->is_string())
                    { error = std::string("glTF ") + collectionName + " URI values must be strings."; return false; }
                    if (std::string_view(collectionName) == "buffers")
                    {
                        const auto byteLength = item.find("byteLength");
                        if (byteLength == item.end() || !byteLength->is_number_unsigned() ||
                            byteLength->get<std::uint64_t>() == 0)
                        { error = "glTF buffer.byteLength must be a positive unsigned integer."; return false; }
                    }
                }
            }

            std::vector<std::string> uris;
            const auto collectUris = [&](const auto& self, const nlohmann::json& value) -> bool {
                if (cancellation.stop_requested()) return false;
                if (value.is_object())
                {
                    for (auto it = value.begin(); it != value.end(); ++it)
                    {
                        if (it.key() == "uri")
                        {
                            if (!it.value().is_string())
                            { error = "glTF URI property must contain a JSON string."; return false; }
                            if (uris.size() >= 100000)
                            { error = "glTF reference count exceeds the hard per-file limit."; return false; }
                            uris.push_back(it.value().get<std::string>());
                        }
                        else if (!self(self, it.value())) return false;
                    }
                }
                else if (value.is_array())
                {
                    for (const auto& item : value)
                        if (!self(self, item)) return false;
                }
                return true;
            };
            if (!collectUris(collectUris, document))
            {
                if (error.empty()) error = "glTF dependency scan cancelled";
                return false;
            }

            for (const auto& uri : uris)
            {
                if (cancellation.stop_requested()) { error = "glTF dependency scan cancelled"; return false; }
                if (!AddReference(projectRoot, path, uri, output, error)) return false;
            }
            return true;
        }

        bool ExtractObj(const std::filesystem::path& projectRoot, const std::filesystem::path& path,
            const DependencyExtractorRegistry::FileReadCallback& read,std::stop_token cancellation,
            std::vector<AssetDependencyReference>& output, std::string& error)
        {
            std::string text;
            if(!ReadTextSecure(projectRoot,path,read,cancellation,text,error))return false;
            std::istringstream input(text);
            std::string line;
            while (std::getline(input, line))
            {
                if(cancellation.stop_requested()){error="OBJ dependency scan cancelled";return false;}
                const auto uncommented = StripHashComment(line);
                std::istringstream stream(uncommented); std::string directive;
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
            const DependencyExtractorRegistry::FileReadCallback& read,std::stop_token cancellation,
            std::vector<AssetDependencyReference>& output, std::string& error)
        {
            std::string text;
            if(!ReadTextSecure(projectRoot,path,read,cancellation,text,error))return false;
            std::istringstream input(text);
            static const std::set<std::string> mapDirectives{
                "map_ka","map_kd","map_ks","map_ke","map_ns","map_d","map_bump","bump",
                "disp","decal","norm","refl","map_pr","map_pm","map_ao"
            };
            std::string line;
            while (std::getline(input, line))
            {
                if(cancellation.stop_requested()){error="MTL dependency scan cancelled";return false;}
                const auto uncommented = StripHashComment(line);
                std::istringstream stream(uncommented); std::string directive;
                if (!(stream >> directive) || !mapDirectives.contains(Lower(directive))) continue;
                std::string remainder; std::getline(stream, remainder); remainder = Trim(remainder);
                if (remainder.empty()) continue;
                std::string filename;
                const auto quote = remainder.find('"');
                if (quote != std::string::npos)
                {
                    const auto end = remainder.find('"', quote + 1);
                    if (end == std::string::npos) { error = "Malformed quoted MTL texture path"; return false; }
                    filename = remainder.substr(quote + 1, end - quote - 1);
                    if (!Trim(remainder.substr(end + 1)).empty())
                    { error = "Unexpected tokens after quoted MTL texture path."; return false; }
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
            const DependencyExtractorRegistry::FileReadCallback& read,std::stop_token cancellation,
            std::vector<AssetDependencyReference>& output, std::string& error)
        {
            std::string text;
            if(!ReadTextSecure(projectRoot,path,read,cancellation,text,error))return false;
            std::istringstream input(text);
            std::string line;
            while (std::getline(input, line))
            {
                if(cancellation.stop_requested()){error="Shader dependency scan cancelled";return false;}
                const auto uncommented = StripShaderLineComment(line);
                const auto first = uncommented.find_first_not_of(" \t");
                if (first == std::string::npos || uncommented.compare(first, 8, "#include") != 0) continue;
                if (first + 8 < uncommented.size() &&
                    !std::isspace(static_cast<unsigned char>(uncommented[first + 8]))) continue;
                auto value = Trim(uncommented.substr(first + 8));
                if (!value.empty() && value.front() == '<') continue; // System include.
                if (value.empty() || value.front() != '"')
                { error = "Macro-expanded or malformed shader includes are unsupported by lexical extraction."; return false; }
                const auto end = value.find('"', 1);
                if (end == std::string::npos || !Trim(value.substr(end + 1)).empty())
                { error = "Malformed quoted shader include."; return false; }
                value = value.substr(1, end - 1);
                if (!AddReference(projectRoot, path, value, output, error)) return false;
            }
            if (input.bad()) { error = "Failed while reading shader asset"; return false; }
            return true;
        }

        bool ExtractAssimpModel(const std::filesystem::path& projectRoot,const std::filesystem::path& path,
            const DependencyExtractorRegistry::FileReadCallback& read,std::stop_token cancellation,
            std::vector<AssetDependencyReference>& output,std::string& error)
        {
            Assimp::Importer importer;
            const auto extension=path.extension().string();
            if(extension.empty()||!importer.IsExtensionSupported(extension.c_str())) {
                error="Unsupported model file extension: "+(extension.empty()?std::string("<none>"):extension);
                return false;
            }
            const auto sourceRelative=path.is_absolute()?path.lexically_relative(projectRoot):path.lexically_normal();
            std::vector<std::byte> sourceBytes;
            if(!read(sourceRelative,sourceBytes,error,cancellation)||sourceBytes.empty())return false;
            importer.SetIOHandler(new SecureDependencyIOSystem(projectRoot,sourceRelative,read,cancellation));
            auto hint=extension;
            if(!hint.empty()&&hint.front()=='.')hint.erase(hint.begin());
            importer.SetProgressHandler(new DependencyProgressHandler(cancellation));
            const aiScene* scene=importer.ReadFileFromMemory(sourceBytes.data(),sourceBytes.size(),
                aiProcess_ValidateDataStructure,hint.c_str());
            if(cancellation.stop_requested()){error="Assimp dependency scan cancelled";return false;}
            if(!scene||(scene->mFlags&AI_SCENE_FLAGS_INCOMPLETE)!=0) {
                error="Assimp model dependency scan failed: "+std::string(importer.GetErrorString());return false;
            }
            const aiTextureType types[]={aiTextureType_DIFFUSE,aiTextureType_SPECULAR,aiTextureType_AMBIENT,
                aiTextureType_EMISSIVE,aiTextureType_HEIGHT,aiTextureType_NORMALS,aiTextureType_SHININESS,
                aiTextureType_OPACITY,aiTextureType_DISPLACEMENT,aiTextureType_LIGHTMAP,aiTextureType_REFLECTION};
            std::set<std::wstring> unique;
            for(unsigned m=0;m<scene->mNumMaterials;++m) {
                if(cancellation.stop_requested()){error="FBX dependency scan cancelled";return false;}
                const aiMaterial* material=scene->mMaterials[m];
                if(!material){error="Assimp model contains a null material";return false;}
                for(const auto type:types)for(unsigned n=0;n<material->GetTextureCount(type);++n) {
                    if(cancellation.stop_requested()){error="Assimp dependency scan cancelled";return false;}
                    aiString texture;
                    if(material->GetTexture(type,n,&texture)!=AI_SUCCESS) {
                        error="Assimp failed to read a material texture";return false;
                    }
                    const std::string value=texture.C_Str();
                    if(value.empty())continue;
                    if(value.front()=='*') {
                        unsigned index=0;
                        const auto parsed=std::from_chars(value.data()+1,value.data()+value.size(),index);
                        if(parsed.ec!=std::errc{}||parsed.ptr!=value.data()+value.size()||
                           index>=scene->mNumTextures||!scene->mTextures[index]) {
                            error="Assimp model references an invalid embedded texture: "+value;return false;
                        }
                        continue;
                    }
                    std::vector<AssetDependencyReference> refs;
                    if(!AddReference(projectRoot,sourceRelative,value,refs,error))return false;
                    if(!refs.empty()&&unique.insert(refs.front().relativePath.generic_wstring()).second) {
                        if(output.size()>=100000){error="Assimp reference count exceeds the hard per-file limit";return false;}
                        output.push_back(std::move(refs.front()));
                    }
                }
            }
            return true;
        }
        bool HasExtension(const std::filesystem::path& path, std::initializer_list<std::string_view> supported)
        {
            const auto extension = Lower(path.extension().string());
            return std::find(supported.begin(), supported.end(), extension) != supported.end();
        }

        bool RejectUnsupportedExtension(const std::filesystem::path& path, std::string_view format,
            std::string& error)
        {
            error = "Unsupported " + std::string(format) + " file extension: " +
                (path.has_extension() ? path.extension().string() : std::string("<none>"));
            return false;
        }

        bool NoDependencies(const std::filesystem::path&, const std::filesystem::path&, const DependencyExtractorRegistry::FileReadCallback&,std::stop_token,std::vector<AssetDependencyReference>&,std::string&)
        { return true; }
    }

    DependencyExtractorRegistry::DependencyExtractorRegistry()
    {
        RegisterSecure(AssetType::Model,[](const auto& root,const auto& path,const auto& read,std::stop_token cancellation,auto& out,auto& error) {
            const auto ext=Lower(path.extension().string());
            if(ext==".obj")return ExtractObj(root,path,read,cancellation,out,error);
            if(ext==".gltf"||ext==".glb")return ExtractGltf(root,path,read,cancellation,out,error);
            if(ext!=".fbx")return RejectUnsupportedExtension(path,"model",error);
            return ExtractAssimpModel(root,path,read,cancellation,out,error);
        });
        RegisterSecure(AssetType::Material,[](const auto& root,const auto& path,const auto& read,std::stop_token cancellation,auto& out,auto& error) {
            if(!HasExtension(path,{".mtl"}))return RejectUnsupportedExtension(path,"material",error);
            return ExtractMtl(root,path,read,cancellation,out,error);
        });
        RegisterSecure(AssetType::Shader,[](const auto& root,const auto& path,const auto& read,std::stop_token cancellation,auto& out,auto& error) {
            if(!HasExtension(path,{".hlsl",".hlsli",".fx"}))return RejectUnsupportedExtension(path,"shader",error);
            return ExtractShader(root,path,read,cancellation,out,error);
        });
        // A standalone image texture has no nested project-file references.
        // Validate the same image extensions classified by AssetRegistry before
        // declaring the asset dependency-free.
        RegisterSecure(AssetType::Texture,[](const auto&,const auto& path,const auto&,std::stop_token,auto&,auto& error) {
            if(!HasExtension(path,{".png",".jpg",".jpeg",".bmp",".tif",".tiff",".gif",".ico",".webp"}))
                return RejectUnsupportedExtension(path,"texture",error);
            return true;
        });
    }

    bool DependencyExtractorRegistry::Register(AssetType type,Extractor extractor)
    {
        if(!extractor)return false;
        const auto found=std::find_if(m_extractors.begin(),m_extractors.end(),
            [&](const auto& item){return item.first==type;});
        const auto secureFound=std::find_if(m_secureExtractors.begin(),m_secureExtractors.end(),
            [&](const auto& item){return item.first==type;});
        if(found!=m_extractors.end()||secureFound!=m_secureExtractors.end())return false;
        m_extractors.emplace_back(type,std::move(extractor));
        return true;
    }

    bool DependencyExtractorRegistry::RegisterSecure(AssetType type,SecureExtractor extractor)
    {
        if(!extractor)return false;
        const auto found=std::find_if(m_secureExtractors.begin(),m_secureExtractors.end(),
            [&](const auto& item){return item.first==type;});
        const auto legacyFound=std::find_if(m_extractors.begin(),m_extractors.end(),
            [&](const auto& item){return item.first==type;});
        if(found!=m_secureExtractors.end()||legacyFound!=m_extractors.end())return false;
        m_secureExtractors.emplace_back(type,std::move(extractor));
        return true;
    }

    bool DependencyExtractorRegistry::ExtractSecure(AssetType type,const std::filesystem::path& projectRoot,
        const std::filesystem::path& assetPath,const FileReadCallback& read,
        std::vector<AssetDependencyReference>& dependencies,std::string& error,std::stop_token cancellation) const
    {
        const auto found=std::find_if(m_secureExtractors.begin(),m_secureExtractors.end(),
            [&](const auto& item){return item.first==type;});
        error.clear();
        dependencies.clear();
        if(found==m_secureExtractors.end()) {
            error="No pinned-reader dependency extractor is registered for this asset type";
            return false;
        }
        if(!read) {error="Secure dependency extraction requires a pinned file reader";return false;}
        std::vector<AssetDependencyReference> extracted;
        try
        {
            if(!found->second(projectRoot,assetPath,read,cancellation,extracted,error))
            {
                dependencies.clear();
                return false;
            }
        }
        catch(const std::exception& exception)
        {
            error = std::string("Dependency extractor threw an exception: ") + exception.what();
            dependencies.clear();
            return false;
        }
        catch(...)
        {
            error = "Dependency extractor threw an unknown exception.";
            dependencies.clear();
            return false;
        }
        dependencies.swap(extracted);
        return true;
    }

    bool DependencyExtractorRegistry::Extract(AssetType type,const std::filesystem::path& projectRoot,
        const std::filesystem::path& assetPath,std::vector<AssetDependencyReference>& dependencies,
        std::string& error,std::stop_token cancellation) const
    {
        error.clear();
        dependencies.clear();
        const auto secure=std::find_if(m_secureExtractors.begin(),m_secureExtractors.end(),
            [&](const auto& item){return item.first==type;});
        if(secure!=m_secureExtractors.end()) {
            const FileReadCallback read=[projectRoot](const auto& relative,auto& bytes,auto& readError,std::stop_token token) {
                return ReadPinnedFile(projectRoot,relative,bytes,readError,token);
            };
            return ExtractSecure(type,projectRoot,assetPath,read,dependencies,error,cancellation);
        }
        const auto legacy=std::find_if(m_extractors.begin(),m_extractors.end(),
            [&](const auto& item){return item.first==type;});
        if(legacy==m_extractors.end()) {
            error="No dependency extractor registered for asset type";
            return false;
        }
        std::vector<AssetDependencyReference> extracted;
        try
        {
            if(!legacy->second(projectRoot,assetPath,extracted,error))
            {
                dependencies.clear();
                return false;
            }
        }
        catch(const std::exception& exception)
        {
            error = std::string("Legacy dependency extractor threw an exception: ") + exception.what();
            dependencies.clear();
            return false;
        }
        catch(...)
        {
            error = "Legacy dependency extractor threw an unknown exception.";
            dependencies.clear();
            return false;
        }
        dependencies.swap(extracted);
        return true;
    }
}
