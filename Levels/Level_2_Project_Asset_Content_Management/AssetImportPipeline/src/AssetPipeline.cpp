#include "GPlatform/Project/AssetPipeline.hpp"
#include "GPlatform/Project/AssetImport/SecureAssetPathResolver.hpp"
#include "GPlatform/Project/AssetImport/ImageDecoder.hpp"
#include "GPlatform/Project/AssetImport/DependencyAwareArtifactStore.hpp"
#include "GPlatform/Modeling/Geometry/MeshSerializer.hpp"

#if GPLATFORM_HAS_ASSIMP
#include <assimp/Importer.hpp>
#include <assimp/IOSystem.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <assimp/IOStream.hpp>
#include <assimp/ProgressHandler.hpp>
#endif


#include <algorithm>
#include <cmath>
#include <cwctype>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <span>
#include <system_error>
#include <string_view>
#include <utility>

namespace GPlatform::Project
{
    namespace
    {
        struct Vec3 { float x = 0, y = 0, z = 0; };

        Vec3 Subtract(const Vec3& a, const Vec3& b) noexcept
        {
            return {a.x - b.x, a.y - b.y, a.z - b.z};
        }

        Vec3 Normalize(const Vec3& value) noexcept
        {
            const float length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
            return length > 1.0e-8f ? Vec3{value.x / length, value.y / length, value.z / length} : Vec3{0, 1, 0};
        }

        struct ObjIndex { int position = 0; int texcoord = 0; int normal = 0; };

        bool ParseObjIndex(const std::string& token, ObjIndex& result)
        {
            std::istringstream stream(token);
            std::string part;
            if (!std::getline(stream, part, '/') || part.empty()) return false;
            try { result.position = std::stoi(part); } catch (...) { return false; }
            if (std::getline(stream, part, '/') && !part.empty())
            {
                try { result.texcoord = std::stoi(part); } catch (...) { return false; }
            }
            if (std::getline(stream, part, '/') && !part.empty())
            {
                try { result.normal = std::stoi(part); } catch (...) { return false; }
            }
            return result.position != 0;
        }

        bool IsSourceWithinLimit(const std::filesystem::path& path, const AssetImport::ImportLimits& limits)
        {
            std::error_code error;
            const auto size = std::filesystem::file_size(path, error);
            return !error && size <= limits.maxSourceFileBytes;
        }

        std::shared_ptr<TextureAsset> DecodeTextureBytes(std::span<const std::byte> encoded,
            const std::filesystem::path& sourcePath,const AssetImport::ImportLimits& limits)
        {
            AssetImport::ImageDecoderRegistry decoders;
            const auto decoded=decoders.Decode(encoded,{limits.maxSourceFileBytes,limits.maxDecodedImageBytes,limits.maxImageDimension});
            if(!decoded) return {};
            auto texture=std::make_shared<TextureAsset>();
            texture->width=decoded.value->width; texture->height=decoded.value->height;
            texture->rgba8=decoded.value->rgba8; texture->sourcePath=sourcePath;
            return texture;
        }

        struct Vec2 { double x = 0.0, y = 0.0; };

        double Cross2D(const Vec2& a, const Vec2& b, const Vec2& c) noexcept
        {
            return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
        }

        bool PointInTriangle2D(const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c,
            const double orientation, const double epsilon) noexcept
        {
            return orientation*Cross2D(a,b,p)>=-epsilon &&
                orientation*Cross2D(b,c,p)>=-epsilon &&
                orientation*Cross2D(c,a,p)>=-epsilon;
        }

        bool TriangulatePolygon(const std::vector<MeshVertex>& vertices,
            std::vector<std::array<std::size_t,3>>& triangles)
        {
            triangles.clear();
            if(vertices.size()<3) return false;
            // Newell normal provides a stable projection axis for planar and mildly non-planar polygons.
            double nx=0,ny=0,nz=0;
            for(std::size_t i=0;i<vertices.size();++i) {
                const auto& a=vertices[i].position; const auto& b=vertices[(i+1)%vertices.size()].position;
                nx+=(a[1]-b[1])*(a[2]+b[2]); ny+=(a[2]-b[2])*(a[0]+b[0]); nz+=(a[0]-b[0])*(a[1]+b[1]);
            }
            const double ax=std::abs(nx),ay=std::abs(ny),az=std::abs(nz);
            if((std::max)({ax,ay,az})<1.0e-12) return false;
            std::vector<Vec2> projected; projected.reserve(vertices.size());
            for(const auto& v:vertices) {
                if(ax>=ay && ax>=az) projected.push_back({v.position[1],v.position[2]});
                else if(ay>=az) projected.push_back({v.position[0],v.position[2]});
                else projected.push_back({v.position[0],v.position[1]});
            }
            double area=0;
            for(std::size_t i=0;i<projected.size();++i) {
                const auto& a=projected[i]; const auto& b=projected[(i+1)%projected.size()];
                area+=a.x*b.y-b.x*a.y;
            }
            if(std::abs(area)<1.0e-12) return false;
            const double orientation=area>0?1.0:-1.0;
            double scale=1.0;
            for(const auto& p:projected) scale=(std::max)(scale,(std::max)(std::abs(p.x),std::abs(p.y)));
            const double epsilon=scale*scale*1.0e-12;
            std::vector<std::size_t> remaining(vertices.size());
            for(std::size_t i=0;i<remaining.size();++i) remaining[i]=i;
            triangles.reserve(vertices.size()-2);
            std::size_t stalled=0, removedCollinear=0;
            while(remaining.size()>3) {
                bool clipped=false;
                for(std::size_t i=0;i<remaining.size();++i) {
                    const auto prev=remaining[(i+remaining.size()-1)%remaining.size()];
                    const auto curr=remaining[i];
                    const auto next=remaining[(i+1)%remaining.size()];
                    if(orientation*Cross2D(projected[prev],projected[curr],projected[next])<=epsilon) continue;
                    bool contains=false;
                    for(const auto candidate:remaining) {
                        if(candidate==prev||candidate==curr||candidate==next) continue;
                        if(PointInTriangle2D(projected[candidate],projected[prev],projected[curr],projected[next],orientation,epsilon)) {
                            contains=true; break;
                        }
                    }
                    if(contains) continue;
                    triangles.push_back({prev,curr,next});
                    remaining.erase(remaining.begin()+static_cast<std::ptrdiff_t>(i));
                    clipped=true; break;
                }
                if(!clipped) {
                    // Remove a truly collinear vertex; reject self-intersections or degenerate rings.
                    bool removed=false;
                    for(std::size_t i=0;i<remaining.size();++i) {
                        const auto a=remaining[(i+remaining.size()-1)%remaining.size()];
                        const auto b=remaining[i], d=remaining[(i+1)%remaining.size()];
                        if(std::abs(Cross2D(projected[a],projected[b],projected[d]))<=epsilon) {
                            remaining.erase(remaining.begin()+static_cast<std::ptrdiff_t>(i)); ++removedCollinear; removed=true; break;
                        }
                    }
                    if(!removed || ++stalled>vertices.size()) { triangles.clear(); return false; }
                }
            }
            if(remaining.size()!=3 || orientation*Cross2D(projected[remaining[0]],projected[remaining[1]],projected[remaining[2]])<=epsilon) {
                triangles.clear(); return false;
            }
            triangles.push_back({remaining[0],remaining[1],remaining[2]});
            return triangles.size()==vertices.size()-removedCollinear-2;
        }

        bool ResolveIndex(const int objIndex, const std::size_t count, std::size_t& resolved) noexcept
        {
            const long long index = objIndex > 0 ? static_cast<long long>(objIndex) - 1
                : static_cast<long long>(count) + objIndex;
            if (index < 0 || static_cast<std::size_t>(index) >= count) return false;
            resolved = static_cast<std::size_t>(index);
            return true;
        }

#if GPLATFORM_HAS_ASSIMP
        class PinnedAssimpMemoryStream final : public Assimp::IOStream
        {
        public:
            explicit PinnedAssimpMemoryStream(std::vector<std::byte> bytes):m_bytes(std::move(bytes)){}
            size_t Read(void* buffer,size_t size,size_t count) override {
                if(!buffer||!size||!count)return 0;
                const size_t items=(std::min)(count,(m_bytes.size()-m_offset)/size);
                const size_t bytes=items*size;
                if(bytes)std::memcpy(buffer,m_bytes.data()+m_offset,bytes);
                m_offset+=bytes;return items;
            }
            size_t Write(const void*,size_t,size_t) override{return 0;}
            aiReturn Seek(size_t offset,aiOrigin origin) override {
                size_t target=0;
                if(origin==aiOrigin_SET)target=offset;
                else if(origin==aiOrigin_CUR){if(offset>(std::numeric_limits<size_t>::max)()-m_offset)return aiReturn_FAILURE;target=m_offset+offset;}
                else if(origin==aiOrigin_END){if(offset>m_bytes.size())return aiReturn_FAILURE;target=m_bytes.size()-offset;}
                else return aiReturn_FAILURE;
                if(target>m_bytes.size())return aiReturn_FAILURE;
                m_offset=target;return aiReturn_SUCCESS;
            }
            size_t Tell() const override{return m_offset;}
            size_t FileSize() const override{return m_bytes.size();}
            void Flush() override{}
        private:
            std::vector<std::byte> m_bytes;size_t m_offset=0;
        };

        class MeshCancellationProgressHandler final : public Assimp::ProgressHandler
        {
        public:
            explicit MeshCancellationProgressHandler(std::stop_token token):m_token(token){}
            bool Update(float) override { return !m_token.stop_requested(); }
        private:
            std::stop_token m_token;
        };

        class SandboxedAssimpIOSystem final : public Assimp::IOSystem
        {
        public:
            char getOsSeparator() const override { return '\\'; }
            void Close(Assimp::IOStream* file) override { delete file; }
            SandboxedAssimpIOSystem(std::filesystem::path projectRoot,
                std::filesystem::path sourcePath, AssetImport::ImportLimits limits)
                : m_resolver(projectRoot),m_sourcePath(std::move(sourcePath)),m_limits(limits),
                  m_reader(std::move(projectRoot)) {}
            bool Exists(const char* file) const override
            {
                AssetImport::ResolvedAssetFile resolved;
                return Resolve(file,resolved);
            }
            Assimp::IOStream* Open(const char* file,const char* mode="rb") override
            {
                if(!mode||std::string_view(mode).find_first_of("wa+")!=std::string_view::npos)return nullptr;
                AssetImport::ResolvedAssetFile resolved;
                if(!Resolve(file,resolved))return nullptr;
                const auto relative=resolved.absolutePath.lexically_relative(m_resolver.ProjectRoot());
                auto bytes=m_reader.Read(relative,m_limits);
                if(!bytes)return nullptr;
                return new PinnedAssimpMemoryStream(std::move(*bytes.value));
            }
        private:
            bool Resolve(const char* file,AssetImport::ResolvedAssetFile& resolved) const
            {
                if(!file||!*file)return false;
                const auto requested=std::filesystem::u8path(file);
                AssetImport::ImportDiagnostic diagnostic;
                if(requested.is_absolute()||requested.has_root_name()||requested.has_root_directory())
                    return m_resolver.ResolveProjectFile(requested.lexically_relative(m_resolver.ProjectRoot()),m_limits,resolved,diagnostic);
                return m_resolver.ResolveDependencyFile(m_sourcePath,requested,m_limits,resolved,diagnostic);
            }
            AssetImport::SecureAssetPathResolver m_resolver;
            std::filesystem::path m_sourcePath;
            AssetImport::ImportLimits m_limits;
            AssetImport::SecureAssetFileReader m_reader;
        };

        std::shared_ptr<TextureAsset> DecodeEmbeddedTexture(const aiTexture& embedded, const AssetImport::ImportLimits& limits)
        {
            auto texture=std::make_shared<TextureAsset>();
            if(embedded.mHeight>0) {
                if(!embedded.pcData||embedded.mWidth==0||embedded.mHeight==0||
                   embedded.mWidth>limits.maxImageDimension||embedded.mHeight>limits.maxImageDimension) return {};
                const std::uint64_t bytes=static_cast<std::uint64_t>(embedded.mWidth)*embedded.mHeight*4;
                if(bytes>limits.maxDecodedImageBytes) return {};
                texture->width=embedded.mWidth; texture->height=embedded.mHeight;
                texture->rgba8.resize(static_cast<std::size_t>(bytes));
                for(std::size_t i=0;i<static_cast<std::size_t>(embedded.mWidth)*embedded.mHeight;++i) {
                    texture->rgba8[i*4+0]=embedded.pcData[i].r;
                    texture->rgba8[i*4+1]=embedded.pcData[i].g;
                    texture->rgba8[i*4+2]=embedded.pcData[i].b;
                    texture->rgba8[i*4+3]=embedded.pcData[i].a;
                }
                return texture;
            }
            if(!embedded.pcData||embedded.mWidth==0||embedded.mWidth>limits.maxSourceFileBytes) return {};
            const auto* bytes=reinterpret_cast<const std::byte*>(embedded.pcData);
            const std::span<const std::byte> encoded(bytes,embedded.mWidth);
            AssetImport::ImageDecoderRegistry decoders;
            const auto decoded=decoders.Decode(encoded,{limits.maxSourceFileBytes,limits.maxDecodedImageBytes,limits.maxImageDimension});
            if(!decoded) return {};
            texture->width=decoded.value->width; texture->height=decoded.value->height;
            texture->rgba8=decoded.value->rgba8;
            return texture;
        }
#endif
    }

    AssetImport::ImportResult<std::shared_ptr<MeshAsset>> AssetPipeline::LoadModelWithDiagnostics(
        const std::string& assetId, const AssetImport::ImportLimits& limits, std::stop_token cancellation) const
    {
        AssetImport::ImportResult<std::shared_ptr<MeshAsset>> result;
        const auto* record = m_registry.FindById(assetId);
        if (!record || (record->type != AssetType::Model && record->type != AssetType::NativeMesh))
        {
            result.AddDiagnostic({AssetImport::DiagnosticSeverity::Error, AssetImport::ImportStage::Preflight,
                AssetImport::ImportError::InvalidRequest, {}, "Asset ID is missing or does not identify a model asset.", 0, 0});
            return result;
        }

        AssetImport::SecureAssetPathResolver resolver(m_projectRoot);
        AssetImport::ResolvedAssetFile source;
        AssetImport::ImportDiagnostic diagnostic;
        if (!resolver.ResolveProjectFile(record->relativePath, limits, source, diagnostic))
        {
            result.AddDiagnostic(std::move(diagnostic));
            return result;
        }

        if(cancellation.stop_requested()) { result.AddDiagnostic({AssetImport::DiagnosticSeverity::Warning,AssetImport::ImportStage::Parse,AssetImport::ImportError::ImportFailed,source.absolutePath,"Model import cancelled before dispatch.",0,0}); return result; }
        auto mesh = LoadModel(assetId, limits, cancellation);
        if (!mesh)
        {
            result.AddDiagnostic({cancellation.stop_requested()?AssetImport::DiagnosticSeverity::Warning:AssetImport::DiagnosticSeverity::Error, AssetImport::ImportStage::Parse,
                AssetImport::ImportError::ImportFailed, source.absolutePath,
                cancellation.stop_requested()?"Model import cancelled.":"The selected model importer failed to produce a valid mesh.", 0, 0});
            return result;
        }
        result.value = std::move(mesh);
        return result;
    }

    std::shared_ptr<MeshAsset> AssetPipeline::LoadModel(const std::string& assetId, const AssetImport::ImportLimits& limits, std::stop_token cancellation) const
    {
        const auto* record = m_registry.FindById(assetId);
        if (!record || (record->type != AssetType::Model && record->type != AssetType::NativeMesh)) return {};
        AssetImport::SecureAssetPathResolver pathResolver(m_projectRoot);
        const AssetImport::ImportLimits importLimits = limits;
        AssetImport::ResolvedAssetFile resolvedSource;
        AssetImport::ImportDiagnostic pathDiagnostic;
        if (!pathResolver.ResolveProjectFile(record->relativePath, importLimits, resolvedSource, pathDiagnostic))
            return {};
        if(cancellation.stop_requested()) return {};
        const auto absolutePath = resolvedSource.absolutePath;
        auto loadedMesh = m_resources.Load<MeshAsset>(absolutePath, [this, record, pathResolver, importLimits, absolutePath, cancellation](const std::filesystem::path& path)
        {
            if(cancellation.stop_requested()) return std::shared_ptr<MeshAsset>{};
            auto extension = path.extension().wstring();
            std::transform(extension.begin(), extension.end(), extension.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            auto mesh = record->type == AssetType::NativeMesh ? ImportNativeMesh(path, importLimits)
                : (extension == L".obj" ? ImportObj(path, importLimits) : ImportInterchange(path, importLimits, pathResolver.ProjectRoot(), cancellation));
            if (!mesh) return std::shared_ptr<MeshAsset>{};
            std::uint32_t dependencyCount = 0;
            for (const auto& libraryPath : mesh->materialLibraryPaths)
            {
                if(cancellation.stop_requested()) return std::shared_ptr<MeshAsset>{};
                if (++dependencyCount > importLimits.maxDependencies)
                    return std::shared_ptr<MeshAsset>{};
                auto libraryReference = libraryPath;
                if (libraryReference.is_absolute())
                    libraryReference = libraryReference.lexically_relative(absolutePath.parent_path());
                AssetImport::ResolvedAssetFile resolvedLibrary;
                AssetImport::ImportDiagnostic libraryDiagnostic;
                if (!pathResolver.ResolveDependencyFile(absolutePath, libraryReference, importLimits,
                    resolvedLibrary, libraryDiagnostic))
                    return std::shared_ptr<MeshAsset>{};

                auto library = m_resources.Load<MaterialLibrary>(resolvedLibrary.absolutePath,
                    [importLimits](const std::filesystem::path& source) { return ImportMtlLibrary(source, importLimits); });
                if (!library) return std::shared_ptr<MeshAsset>{};
                for (auto& material : mesh->materials)
                {
                    if (!material.sourcePath.empty()) continue;
                    const auto found = std::find_if(library->materials.begin(), library->materials.end(),
                        [&](const MaterialDefinition& candidate) { return candidate.name == material.name; });
                    if (found != library->materials.end())
                        material = *found;
                }
            }

            for (auto& material : mesh->materials)
            {
                if(cancellation.stop_requested()) return std::shared_ptr<MeshAsset>{};
                if (material.diffuseTexture.empty()) continue;
                if (++dependencyCount > importLimits.maxDependencies)
                    return std::shared_ptr<MeshAsset>{};
                const auto materialSource = material.sourcePath.empty() ? absolutePath : material.sourcePath;
                auto textureReference = material.diffuseTexture;
                if (textureReference.is_absolute())
                    textureReference = textureReference.lexically_relative(materialSource.parent_path());
                AssetImport::ResolvedAssetFile resolvedTexture;
                AssetImport::ImportDiagnostic textureDiagnostic;
                if (!pathResolver.ResolveDependencyFile(materialSource, textureReference, importLimits,
                    resolvedTexture, textureDiagnostic))
                    return std::shared_ptr<MeshAsset>{};

                const auto textureRelativePath = resolvedTexture.absolutePath.lexically_relative(pathResolver.ProjectRoot());
                if (const auto* textureRecord = m_registry.FindByPath(textureRelativePath))
                    (void)LoadTexture(textureRecord->id, importLimits);
            }
            return mesh;
        });
        if (!loadedMesh || cancellation.stop_requested()) return {};
        for (const auto& material : loadedMesh->materials)
        {
            const auto& embedded = material.embeddedDiffuseTexture;
            if (embedded && (embedded->width > importLimits.maxImageDimension ||
                embedded->height > importLimits.maxImageDimension ||
                embedded->rgba8.size() > importLimits.maxDecodedImageBytes))
                return {};
        }
        return loadedMesh;
    }

    std::shared_ptr<MeshAsset> AssetPipeline::ImportNativeMesh(const std::filesystem::path& path, const AssetImport::ImportLimits& limits)
    {
        Modeling::Mesh nativeMesh;
        if (!IsSourceWithinLimit(path, limits) || !Modeling::MeshSerializer::Load(nativeMesh, path)) return {};
        if (nativeMesh.vertices.size() > limits.maxVertices ||
            nativeMesh.vertices.size() > (std::numeric_limits<std::uint32_t>::max)()) return {};
        auto result = std::make_shared<MeshAsset>();
        result->sourcePath = path;
        result->vertices.reserve(nativeMesh.vertices.size());
        for (const auto& vertex : nativeMesh.vertices)
        {
            MeshVertex converted{};
            converted.position[0] = vertex.position.x;
            converted.position[1] = vertex.position.y;
            converted.position[2] = vertex.position.z;
            converted.normal[0] = vertex.normal.x;
            converted.normal[1] = vertex.normal.y;
            converted.normal[2] = vertex.normal.z;
            if (!std::isfinite(vertex.position.x) || !std::isfinite(vertex.position.y) ||
                !std::isfinite(vertex.position.z) || !std::isfinite(vertex.normal.x) ||
                !std::isfinite(vertex.normal.y) || !std::isfinite(vertex.normal.z)) return {};
            result->vertices.push_back(converted);
        }
        const auto first = static_cast<std::uint32_t>(result->indices.size());
        for (const auto& face : nativeMesh.faces)
        {
            if (face.vertices.size() < 3) return {};
            for (const auto index : face.vertices) if (index >= nativeMesh.vertices.size()) return {};
            const std::uint64_t addedIndices = static_cast<std::uint64_t>(face.vertices.size() - 2) * 3;
            if (result->indices.size() > limits.maxIndices || addedIndices > limits.maxIndices - result->indices.size() ||
                addedIndices > (std::numeric_limits<std::uint32_t>::max)() ||
                result->indices.size() > (std::numeric_limits<std::uint32_t>::max)() - addedIndices)
                return {};
            for (std::size_t corner = 1; corner + 1 < face.vertices.size(); ++corner)
            {
                result->indices.push_back(face.vertices[0]);
                result->indices.push_back(face.vertices[corner]);
                result->indices.push_back(face.vertices[corner + 1]);
            }
        }
        if (!result->indices.empty()) result->materialRanges.push_back({first,
            static_cast<std::uint32_t>(result->indices.size()) - first, {}});
        return result->vertices.empty() || result->indices.empty() ? std::shared_ptr<MeshAsset>{} : result;
    }

    std::shared_ptr<MeshAsset> AssetPipeline::ImportInterchange(const std::filesystem::path& path, const AssetImport::ImportLimits& limits, const std::filesystem::path& projectRoot, std::stop_token cancellation)
    {
#if GPLATFORM_HAS_ASSIMP
        if (cancellation.stop_requested() || !IsSourceWithinLimit(path, limits)) return {};
        const auto absoluteSource = std::filesystem::absolute(path);
        const auto sandboxRoot = projectRoot.empty() ? absoluteSource.parent_path() : projectRoot;
        AssetImport::SecureAssetPathResolver resolver(sandboxRoot);
        const auto relativeSource = absoluteSource.lexically_relative(resolver.ProjectRoot());
        AssetImport::ResolvedAssetFile resolvedSource;
        AssetImport::ImportDiagnostic pathDiagnostic;
        if (!resolver.ResolveProjectFile(relativeSource, limits, resolvedSource, pathDiagnostic)) return {};
        Assimp::Importer importer;
        importer.SetProgressHandler(new MeshCancellationProgressHandler(cancellation));
        importer.SetIOHandler(new SandboxedAssimpIOSystem(resolver.ProjectRoot(), resolvedSource.absolutePath, limits));
        const aiScene* scene = importer.ReadFile(resolvedSource.absolutePath.string(),
            aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_JoinIdenticalVertices |
            aiProcess_ImproveCacheLocality | aiProcess_SortByPType | aiProcess_ValidateDataStructure |
            aiProcess_PreTransformVertices);
        if (cancellation.stop_requested() || !scene || !scene->HasMeshes()) return {};
        auto result = std::make_shared<MeshAsset>();
        result->sourcePath = path;
        if (scene->mNumMaterials > limits.maxMaterials) return {};
        for (unsigned materialIndex = 0; materialIndex < scene->mNumMaterials; ++materialIndex)
        {
            if(cancellation.stop_requested()) return {};
            const aiMaterial* source = scene->mMaterials[materialIndex];
            MaterialDefinition material;
            aiString name;
            if (AI_SUCCESS == source->Get(AI_MATKEY_NAME, name) && name.length > 0)
                material.name = name.C_Str();
            else
                material.name = "Material_" + std::to_string(materialIndex);
            if (std::any_of(result->materials.begin(), result->materials.end(),
                [&](const MaterialDefinition& existing) { return existing.name == material.name; }))
            {
                const auto baseName = material.name;
                std::size_t disambiguator = materialIndex;
                do
                {
                    material.name = baseName + "_" + std::to_string(disambiguator++);
                }
                while (std::any_of(result->materials.begin(), result->materials.end(),
                    [&](const MaterialDefinition& existing) { return existing.name == material.name; }));
            }
            aiColor3D diffuse(1.0f, 1.0f, 1.0f);
            if (AI_SUCCESS == source->Get(AI_MATKEY_COLOR_DIFFUSE, diffuse))
                material.diffuseColor = {diffuse.r, diffuse.g, diffuse.b};
            float opacity = 1.0f;
            if (AI_SUCCESS == source->Get(AI_MATKEY_OPACITY, opacity)) material.opacity = (std::clamp)(opacity, 0.0f, 1.0f);
            aiString texture;
            if (AI_SUCCESS == source->GetTexture(aiTextureType_DIFFUSE, 0, &texture) && texture.length > 0)
            {
                if (texture.C_Str()[0] == '*')
                {
                    try
                    {
                        const auto embeddedIndex = static_cast<unsigned long>(std::stoul(texture.C_Str() + 1));
                        if (embeddedIndex >= scene->mNumTextures || !scene->mTextures[embeddedIndex])
                            return {};
                        material.embeddedDiffuseTexture =
                            DecodeEmbeddedTexture(*scene->mTextures[embeddedIndex], limits);
                        if (!material.embeddedDiffuseTexture) return {};
                    }
                    catch (...)
                    {
                        return {};
                    }
                }
                else
                    material.diffuseTexture = (path.parent_path() / std::filesystem::path(texture.C_Str())).lexically_normal();
            }
            result->materials.push_back(std::move(material));
        }
        for (unsigned meshIndex = 0; meshIndex < scene->mNumMeshes; ++meshIndex)
        {
            if(cancellation.stop_requested()) return {};
            const aiMesh* source = scene->mMeshes[meshIndex];
            if (!source || !source->HasPositions()) continue;
            if (source->mNumVertices > limits.maxVertices - result->vertices.size() ||
                result->vertices.size() > (std::numeric_limits<std::uint32_t>::max)() - source->mNumVertices)
                return {};
            const auto base = static_cast<std::uint32_t>(result->vertices.size());
            for (unsigned vertexIndex = 0; vertexIndex < source->mNumVertices; ++vertexIndex)
            {
                if((vertexIndex&1023U)==0U && cancellation.stop_requested()) return {};
                MeshVertex vertex{};
                const auto& position = source->mVertices[vertexIndex];
                vertex.position[0] = position.x; vertex.position[1] = position.y; vertex.position[2] = position.z;
                if (source->HasNormals())
                {
                    const auto& normal = source->mNormals[vertexIndex];
                    if (!std::isfinite(normal.x) || !std::isfinite(normal.y) || !std::isfinite(normal.z)) return {};
                    vertex.normal[0] = normal.x; vertex.normal[1] = normal.y; vertex.normal[2] = normal.z;
                }
                if (source->HasTextureCoords(0))
                {
                    const auto& uv = source->mTextureCoords[0][vertexIndex];
                    if (!std::isfinite(uv.x) || !std::isfinite(uv.y)) return {};
                    vertex.texcoord[0] = uv.x; vertex.texcoord[1] = uv.y;
                }
                result->vertices.push_back(vertex);
            }
            const auto first = static_cast<std::uint32_t>(result->indices.size());
            for (unsigned faceIndex = 0; faceIndex < source->mNumFaces; ++faceIndex)
            {
                if((faceIndex&1023U)==0U && cancellation.stop_requested()) return {};
                const aiFace& face = source->mFaces[faceIndex];
                if (face.mNumIndices != 3) continue;
                if (result->indices.size() > limits.maxIndices || limits.maxIndices - result->indices.size() < 3 ||
                    result->indices.size() > (std::numeric_limits<std::uint32_t>::max)() - 3)
                    return {};
                for (unsigned corner = 0; corner < 3; ++corner)
                {
                    if (face.mIndices[corner] >= source->mNumVertices) return {};
                    result->indices.push_back(base + face.mIndices[corner]);
                }
            }
            if (result->indices.size() > first)
            {
                const std::string materialName = source->mMaterialIndex < result->materials.size()
                    ? result->materials[source->mMaterialIndex].name : std::string{};
                result->materialRanges.push_back({first,
                    static_cast<std::uint32_t>(result->indices.size()) - first, materialName});
            }
        }
        return result->vertices.empty() || result->indices.empty() ? std::shared_ptr<MeshAsset>{} : result;
#else
        (void)path;
        (void)limits;
        (void)projectRoot;
        (void)cancellation;
        return {};
#endif
    }

    std::shared_ptr<TextureAsset> AssetPipeline::LoadTexture(const std::string& assetId, const AssetImport::ImportLimits& limits) const
    {
        const auto* record = m_registry.FindById(assetId);
        if (!record || record->type != AssetType::Texture) return {};
        AssetImport::SecureAssetPathResolver pathResolver(m_projectRoot);
        const AssetImport::ImportLimits importLimits = limits;
        AssetImport::ResolvedAssetFile resolvedSource;
        AssetImport::ImportDiagnostic pathDiagnostic;
        if (!pathResolver.ResolveProjectFile(record->relativePath, importLimits, resolvedSource, pathDiagnostic))
            return {};
        auto texture = m_resources.Load<TextureAsset>(resolvedSource.absolutePath,
            [projectRoot=m_projectRoot,relativePath=record->relativePath,importLimits](const std::filesystem::path& cachePath)
            {
                AssetImport::SecureAssetFileReader reader(projectRoot);
                const auto encoded=reader.Read(relativePath,importLimits);
                if(!encoded) return std::shared_ptr<TextureAsset>{};
                return DecodeTextureBytes(*encoded.value,cachePath,importLimits);
            });
        if (!texture || texture->width > importLimits.maxImageDimension ||
            texture->height > importLimits.maxImageDimension ||
            texture->rgba8.size() > importLimits.maxDecodedImageBytes)
            return {};
        return texture;
    }

    std::shared_ptr<MaterialDefinition> AssetPipeline::LoadMaterialById(const std::string& assetId, const AssetImport::ImportLimits& limits) const
    {
        const auto* record = m_registry.FindById(assetId);
        if (!record || record->type != AssetType::Material) return {};
        return LoadMaterial(record->relativePath, limits);
    }

    std::shared_ptr<MaterialDefinition> AssetPipeline::LoadMaterial(
        const std::filesystem::path& relativePath, const AssetImport::ImportLimits& limits) const
    {
        AssetImport::SecureAssetPathResolver pathResolver(m_projectRoot);
        const AssetImport::ImportLimits importLimits = limits;
        AssetImport::ResolvedAssetFile resolvedSource;
        AssetImport::ImportDiagnostic pathDiagnostic;
        if (!pathResolver.ResolveProjectFile(relativePath, importLimits, resolvedSource, pathDiagnostic))
            return {};
        auto library = m_resources.Load<MaterialLibrary>(resolvedSource.absolutePath,
            [importLimits](const std::filesystem::path& path) { return ImportMtlLibrary(path, importLimits); });
        if (!library || library->materials.empty()) return {};
        return std::shared_ptr<MaterialDefinition>(library, &library->materials.front());
    }

    std::shared_ptr<TextureAsset> AssetPipeline::ImportTexture(const std::filesystem::path& path, const AssetImport::ImportLimits& limits)
    {
        AssetImport::SecureAssetFileReader reader(path.parent_path().empty()?std::filesystem::current_path():path.parent_path());
        const auto encoded=reader.Read(path.filename(),limits);
        if(!encoded || encoded.value->empty()) return {};
        return DecodeTextureBytes(*encoded.value,path,limits);
    }

    std::shared_ptr<MaterialLibrary> AssetPipeline::ImportMtlLibrary(const std::filesystem::path& path, const AssetImport::ImportLimits& limits)
    {
        AssetImport::SecureAssetFileReader reader(path.parent_path().empty()?std::filesystem::current_path():path.parent_path());
        const auto sourceBytes=reader.Read(path.filename(),limits);
        if(!sourceBytes) return {};
        const std::string sourceText(reinterpret_cast<const char*>(sourceBytes.value->data()),sourceBytes.value->size());
        std::istringstream input(sourceText);
        auto library = std::make_shared<MaterialLibrary>();
        library->sourcePath = path;
        std::string line;
        while (std::getline(input, line))
        {
            std::istringstream row(line);
            std::string command;
            row >> command;
            if (command != "newmtl") continue;
            std::string name;
            row >> name;
            if (name.empty() || std::any_of(library->materials.begin(), library->materials.end(),
                [&](const MaterialDefinition& material) { return material.name == name; })) continue;
            if (library->materials.size() >= limits.maxMaterials) return {};
            if (auto material = ImportMtl(path, name)) library->materials.push_back(std::move(*material));
        }
        return library->materials.empty() ? std::shared_ptr<MaterialLibrary>{} : library;
    }

    std::shared_ptr<MaterialDefinition> AssetPipeline::ImportMtl(
        const std::filesystem::path& path, const std::string& requestedName)
    {
        AssetImport::SecureAssetFileReader reader(path.parent_path().empty()?std::filesystem::current_path():path.parent_path());
        const auto sourceBytes=reader.Read(path.filename());
        if(!sourceBytes) return {};
        const std::string sourceText(reinterpret_cast<const char*>(sourceBytes.value->data()),sourceBytes.value->size());
        std::istringstream input(sourceText);
        auto material = std::make_shared<MaterialDefinition>();
        material->sourcePath = path;
        bool found = requestedName.empty();
        std::string line;
        while (std::getline(input, line))
        {
            std::istringstream row(line);
            std::string command;
            row >> command;
            if (command.empty() || command[0] == '#') continue;
            if (command == "newmtl")
            {
                std::string name;
                row >> name;
                if (found && !material->name.empty()) break;
                material->name = name;
                found = requestedName.empty() || name == requestedName;
                continue;
            }
            if (!found) continue;
            if (command == "Kd") row >> material->diffuseColor[0] >> material->diffuseColor[1] >> material->diffuseColor[2];
            else if (command == "d") row >> material->opacity;
            else if (command == "Tr")
            {
                float transparency = 0.0f;
                row >> transparency;
                material->opacity = 1.0f - transparency;
            }
            else if (command == "map_Kd")
            {
                std::string texture;
                std::getline(row >> std::ws, texture);
                if (!texture.empty()) material->diffuseTexture = path.parent_path() / std::filesystem::path(texture);
            }
        }
        if (!found || material->name.empty()) return {};
        material->opacity = (std::clamp)(material->opacity, 0.0f, 1.0f);
        return material;
    }

    std::shared_ptr<MeshAsset> AssetPipeline::ImportObj(const std::filesystem::path& path, const AssetImport::ImportLimits& limits)
    {
        AssetImport::SecureAssetFileReader reader(path.parent_path().empty()?std::filesystem::current_path():path.parent_path());
        const auto sourceBytes=reader.Read(path.filename(),limits);
        if(!sourceBytes) return {};
        const std::string sourceText(reinterpret_cast<const char*>(sourceBytes.value->data()),sourceBytes.value->size());
        std::istringstream input(sourceText);
        std::vector<Vec3> positions;
        std::vector<Vec3> normals;
        std::vector<std::array<float, 2>> texcoords;
        auto mesh = std::make_shared<MeshAsset>();
        mesh->sourcePath = path;
        std::vector<std::filesystem::path> materialLibraries;
        std::string currentMaterial;
        std::string line;

        while (std::getline(input, line))
        {
            std::istringstream row(line);
            std::string command;
            row >> command;
            if (command.empty() || command[0] == '#') continue;
            if (command == "v")
            {
                Vec3 value;
                if (!(row >> value.x >> value.y >> value.z) || !std::isfinite(value.x) ||
                    !std::isfinite(value.y) || !std::isfinite(value.z)) return {};
                if (positions.size() >= limits.maxVertices) return {};
                positions.push_back(value);
            }
            else if (command == "vn")
            {
                Vec3 value;
                if (!(row >> value.x >> value.y >> value.z) || !std::isfinite(value.x) ||
                    !std::isfinite(value.y) || !std::isfinite(value.z)) return {};
                if (normals.size() >= limits.maxVertices) return {};
                normals.push_back(Normalize(value));
            }
            else if (command == "vt")
            {
                std::array<float, 2> value{};
                if (!(row >> value[0] >> value[1]) || !std::isfinite(value[0]) || !std::isfinite(value[1])) return {};
                if (texcoords.size() >= limits.maxVertices) return {};
                texcoords.push_back(value);
            }
            else if (command == "mtllib")
            {
                std::string library;
                while (row >> library)
                {
                    if (materialLibraries.size() >= limits.maxDependencies) return {};
                    materialLibraries.push_back(path.parent_path() / library);
                }
            }
            else if (command == "usemtl")
            {
                row >> currentMaterial;
            }
            else if (command == "f")
            {
                std::vector<MeshVertex> face;
                std::string token;
                while (row >> token)
                {
                    if (face.size() >= limits.maxVertices) return {};
                    ObjIndex obj{};
                    if (!ParseObjIndex(token, obj)) return {};
                    std::size_t positionIndex = 0;
                    if (!ResolveIndex(obj.position, positions.size(), positionIndex)) return {};
                    MeshVertex vertex{};
                    const auto& position = positions[positionIndex];
                    vertex.position[0] = position.x; vertex.position[1] = position.y; vertex.position[2] = position.z;
                    if (obj.texcoord != 0)
                    {
                        std::size_t index = 0;
                        if (!ResolveIndex(obj.texcoord, texcoords.size(), index)) return {};
                        vertex.texcoord[0] = texcoords[index][0]; vertex.texcoord[1] = texcoords[index][1];
                    }
                    if (obj.normal != 0)
                    {
                        std::size_t index = 0;
                        if (!ResolveIndex(obj.normal, normals.size(), index)) return {};
                        vertex.normal[0] = normals[index].x; vertex.normal[1] = normals[index].y; vertex.normal[2] = normals[index].z;
                    }
                    face.push_back(vertex);
                }
                if (face.size() < 3) return {};
                std::vector<std::array<std::size_t,3>> triangles;
                if(!TriangulatePolygon(face,triangles)) return {};
                double normalX=0,normalY=0,normalZ=0;
                for(std::size_t i=0;i<face.size();++i) {
                    const auto& a=face[i].position; const auto& b=face[(i+1)%face.size()].position;
                    normalX+=(a[1]-b[1])*(a[2]+b[2]); normalY+=(a[2]-b[2])*(a[0]+b[0]); normalZ+=(a[0]-b[0])*(a[1]+b[1]);
                }
                const Vec3 faceNormal=Normalize({static_cast<float>(normalX),static_cast<float>(normalY),static_cast<float>(normalZ)});
                const std::uint64_t triangleIndexCount = static_cast<std::uint64_t>(triangles.size()) * 3;
                if (mesh->indices.size() > limits.maxIndices || triangleIndexCount > limits.maxIndices - mesh->indices.size() ||
                    mesh->vertices.size() > limits.maxVertices || triangleIndexCount > limits.maxVertices - mesh->vertices.size() ||
                    triangleIndexCount > (std::numeric_limits<std::uint32_t>::max)() ||
                    mesh->indices.size() > (std::numeric_limits<std::uint32_t>::max)() - triangleIndexCount)
                    return {};
                const auto firstIndex = static_cast<std::uint32_t>(mesh->indices.size());
                for (const auto& triangle : triangles)
                {
                    for (const auto vertexIndex : triangle)
                    {
                        auto vertex = face[vertexIndex];
                        if (vertex.normal[0] == 0 && vertex.normal[1] == 0 && vertex.normal[2] == 0)
                        {
                            vertex.normal[0] = faceNormal.x; vertex.normal[1] = faceNormal.y; vertex.normal[2] = faceNormal.z;
                        }
                        mesh->indices.push_back(static_cast<std::uint32_t>(mesh->vertices.size()));
                        mesh->vertices.push_back(vertex);
                    }
                }
                if (mesh->materialRanges.empty() || mesh->materialRanges.back().materialName != currentMaterial)
                    mesh->materialRanges.push_back({firstIndex, 0, currentMaterial});
                mesh->materialRanges.back().indexCount += static_cast<std::uint32_t>(mesh->indices.size()) - firstIndex;
            }
        }

        if (mesh->vertices.empty() || mesh->indices.empty()) return {};
        mesh->materialLibraryPaths = std::move(materialLibraries);
        for (const auto& range : mesh->materialRanges)
        {
            if (range.materialName.empty() || std::any_of(mesh->materials.begin(), mesh->materials.end(),
                [&](const MaterialDefinition& material) { return material.name == range.materialName; }))
                continue;
            MaterialDefinition material;
            material.name = range.materialName;
            mesh->materials.push_back(std::move(material));
            if (mesh->materials.size() > limits.maxMaterials) return {};
        }
        return mesh;
    }
}
