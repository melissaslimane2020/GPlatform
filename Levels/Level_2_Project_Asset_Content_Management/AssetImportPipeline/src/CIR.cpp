#include "GPlatform/Project/AssetImport/CIR.hpp"
#include "GPlatform/Project/AssetPipeline.hpp"
#include "GPlatform/Project/AssetImport/SecureAssetPathResolver.hpp"
#include "GPlatform/Project/AssetImport/DependencyAwareArtifactStore.hpp"

#include <assimp/Importer.hpp>
#include <assimp/IOSystem.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <assimp/material.h>
#include <assimp/IOStream.hpp>
#include <assimp/ProgressHandler.hpp>

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <functional>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <cstring>
#include <vector>

namespace GPlatform::Project::AssetImport
{
namespace
{
    CIRTransform Convert(const aiMatrix4x4& m)
    {
        return {{{m.a1,m.b1,m.c1,m.d1, m.a2,m.b2,m.c2,m.d2,
                  m.a3,m.b3,m.c3,m.d3, m.a4,m.b4,m.c4,m.d4}}};
    }
    CIRVec3 Convert(const aiVector3D& v) { return {v.x,v.y,v.z}; }
    CIRVec3 Delta(const aiVector3D& a,const aiVector3D& b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
    CIRQuat Convert(const aiQuaternion& q) { return {q.x,q.y,q.z,q.w}; }
    bool Finite(const aiVector3D& v) { return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z); }

    class PinnedMemoryIOStream final : public Assimp::IOStream
    {
    public:
        explicit PinnedMemoryIOStream(std::vector<std::byte> bytes):m_bytes(std::move(bytes)){}
        size_t Read(void* buffer,size_t size,size_t count) override
        {
            if(!buffer||size==0||count==0) return 0;
            const size_t available=m_bytes.size()-m_offset;
            const size_t items=(std::min)(count,available/size);
            const size_t bytes=items*size;
            if(bytes) std::memcpy(buffer,m_bytes.data()+m_offset,bytes);
            m_offset+=bytes; return items;
        }
        size_t Write(const void*,size_t,size_t) override { return 0; }
        aiReturn Seek(size_t offset,aiOrigin origin) override
        {
            size_t target=0;
            if(origin==aiOrigin_SET) target=offset;
            else if(origin==aiOrigin_CUR) {
                if(offset>(std::numeric_limits<size_t>::max)()-m_offset) return aiReturn_FAILURE;
                target=m_offset+offset;
            } else if(origin==aiOrigin_END) {
                if(offset>m_bytes.size()) return aiReturn_FAILURE;
                target=m_bytes.size()-offset;
            } else return aiReturn_FAILURE;
            if(target>m_bytes.size()) return aiReturn_FAILURE;
            m_offset=target; return aiReturn_SUCCESS;
        }
        size_t Tell() const override { return m_offset; }
        size_t FileSize() const override { return m_bytes.size(); }
        void Flush() override {}
    private:
        std::vector<std::byte> m_bytes;
        size_t m_offset=0;
    };

    class CIRSandboxIO final : public Assimp::IOSystem
    {
    public:
        char getOsSeparator() const override { return '\\'; }
        void Close(Assimp::IOStream* file) override { delete file; }
        CIRSandboxIO(std::filesystem::path root,std::filesystem::path source,ImportLimits limits)
            : resolver(root), parent(std::move(source)), budgets(limits), reader(std::move(root)) {}
        bool Exists(const char* file) const override
        {
            ResolvedAssetFile resolved;
            return Resolve(file,resolved);
        }
        Assimp::IOStream* Open(const char* file,const char* mode="rb") override
        {
            if(!mode || std::string_view(mode).find_first_of("wa+")!=std::string_view::npos) return nullptr;
            ResolvedAssetFile resolved;
            if(!Resolve(file,resolved)) return nullptr;
            const auto relative=resolved.absolutePath.lexically_relative(resolver.ProjectRoot());
            auto bytes=reader.Read(relative,budgets);
            if(!bytes) return nullptr;
            return new PinnedMemoryIOStream(std::move(*bytes.value));
        }
    private:
        bool Resolve(const char* file,ResolvedAssetFile& out) const
        {
            if(!file || !*file) return false;
            const std::filesystem::path requested=std::filesystem::u8path(file);
            ImportDiagnostic diagnostic;
            if(requested.is_absolute() || requested.has_root_name() || requested.has_root_directory())
                return resolver.ResolveProjectFile(requested.lexically_relative(resolver.ProjectRoot()),budgets,out,diagnostic);
            return resolver.ResolveDependencyFile(parent,requested,budgets,out,diagnostic);
        }
        SecureAssetPathResolver resolver;
        std::filesystem::path parent;
        ImportLimits budgets;
        SecureAssetFileReader reader;
    };

    class CancellationProgressHandler final : public Assimp::ProgressHandler
    {
    public:
        explicit CancellationProgressHandler(std::stop_token token):m_token(token){}
        bool Update(float) override { return !m_token.stop_requested(); }
    private:
        std::stop_token m_token;
    };
}

ImportResult<CIRDocument> CIRInterchangeImporter::ImportAssimp(
    const std::filesystem::path& source,const std::filesystem::path& projectRoot,const ImportLimits& limits,std::stop_token cancellation)
{
    ImportResult<CIRDocument> result;
    if(cancellation.stop_requested()) {
        result.AddDiagnostic({DiagnosticSeverity::Warning,ImportStage::Preflight,ImportError::ImportFailed,source,"CIR import cancelled before opening the source.",0,0}); return result;
    }
    SecureAssetPathResolver resolver(projectRoot);
    ResolvedAssetFile resolved;
    ImportDiagnostic diagnostic;
    if(!resolver.ResolveProjectFile(source,limits,resolved,diagnostic)) {
        result.AddDiagnostic(std::move(diagnostic)); return result;
    }
    const auto importStarted=std::chrono::steady_clock::now();
    const auto timeExceeded=[&]() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-importStarted).count() > static_cast<std::int64_t>(limits.maxImportDurationMilliseconds); };
    Assimp::Importer importer;
    importer.SetProgressHandler(new CancellationProgressHandler(cancellation));
    importer.SetIOHandler(new CIRSandboxIO(resolver.ProjectRoot(),resolved.absolutePath,limits));
    const aiScene* scene=importer.ReadFile(resolved.absolutePath.string(),
        aiProcess_Triangulate|aiProcess_GenSmoothNormals|aiProcess_ValidateDataStructure);
    if(cancellation.stop_requested()) {
        result.AddDiagnostic({DiagnosticSeverity::Warning,ImportStage::Parse,ImportError::ImportFailed,
            resolved.absolutePath,"Assimp parsing was cancelled through its progress callback.",0,0}); return result;
    }
    if(!scene || !scene->mRootNode) {
        result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Parse,ImportError::ImportFailed,
            resolved.absolutePath,importer.GetErrorString(),0,0}); return result;
    }
    if(timeExceeded()) {
        result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,
            resolved.absolutePath,"CIR import exceeded the configured time budget after Assimp parsing.",0,0}); return result;
    }
    if(scene->mNumMaterials>limits.maxMaterials || scene->mNumMeshes>limits.maxDependencies) {
        result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,
            resolved.absolutePath,"CIR material or mesh count exceeds configured limits.",0,0}); return result;
    }

    CIRDocument document; document.sourcePath=resolved.absolutePath;
    document.materials.reserve(scene->mNumMaterials);
    for(unsigned i=0;i<scene->mNumMaterials;++i) {
        if(cancellation.stop_requested()) { result.AddDiagnostic({DiagnosticSeverity::Warning,ImportStage::Normalize,ImportError::ImportFailed,resolved.absolutePath,"CIR material conversion cancelled.",i,0}); return result; }
        const aiMaterial* src=scene->mMaterials[i]; CIRPBRMaterial m; aiString name;
        if(src->Get(AI_MATKEY_NAME,name)==AI_SUCCESS) m.name=name.C_Str();
        aiColor4D color;
        if(aiGetMaterialColor(src,AI_MATKEY_BASE_COLOR,&color)==AI_SUCCESS ||
           aiGetMaterialColor(src,AI_MATKEY_COLOR_DIFFUSE,&color)==AI_SUCCESS)
            m.baseColor={color.r,color.g,color.b,color.a};
        aiColor3D emissive;
        if(src->Get(AI_MATKEY_COLOR_EMISSIVE,emissive)==AI_SUCCESS) m.emissive={emissive.r,emissive.g,emissive.b};
        float scalar=0;
        if(src->Get(AI_MATKEY_METALLIC_FACTOR,scalar)==AI_SUCCESS) m.metallic=std::clamp(scalar,0.0f,1.0f);
        if(src->Get(AI_MATKEY_ROUGHNESS_FACTOR,scalar)==AI_SUCCESS) m.roughness=std::clamp(scalar,0.0f,1.0f);
        if(src->Get(AI_MATKEY_OPACITY,scalar)==AI_SUCCESS) m.opacity=std::clamp(scalar,0.0f,1.0f);
        int twoSided=0; if(src->Get(AI_MATKEY_TWOSIDED,twoSided)==AI_SUCCESS) m.doubleSided=twoSided!=0;
        aiString texture;
        if(src->GetTexture(aiTextureType_BASE_COLOR,0,&texture)==AI_SUCCESS ||
           src->GetTexture(aiTextureType_DIFFUSE,0,&texture)==AI_SUCCESS) m.baseColorTexture=texture.C_Str();
        if(src->GetTexture(aiTextureType_METALNESS,0,&texture)==AI_SUCCESS) m.metallicRoughnessTexture=texture.C_Str();
        if(src->GetTexture(aiTextureType_NORMALS,0,&texture)==AI_SUCCESS ||
           src->GetTexture(aiTextureType_HEIGHT,0,&texture)==AI_SUCCESS) m.normalTexture=texture.C_Str();
        if(src->GetTexture(aiTextureType_AMBIENT_OCCLUSION,0,&texture)==AI_SUCCESS) m.occlusionTexture=texture.C_Str();
        if(src->GetTexture(aiTextureType_EMISSIVE,0,&texture)==AI_SUCCESS) m.emissiveTexture=texture.C_Str();
        document.materials.push_back(std::move(m));
    }

    std::uint64_t totalVertices=0,totalIndices=0,estimatedWorkingBytes=0;
    const auto reserveWorkingBytes=[&](std::uint64_t bytes) {
        if(estimatedWorkingBytes>limits.maxTotalWorkingBytes || bytes>limits.maxTotalWorkingBytes-estimatedWorkingBytes) return false;
        estimatedWorkingBytes+=bytes; return true;
    };
    document.meshes.reserve(scene->mNumMeshes);
    for(unsigned mi=0;mi<scene->mNumMeshes;++mi) {
        if(cancellation.stop_requested()) { result.AddDiagnostic({DiagnosticSeverity::Warning,ImportStage::Normalize,ImportError::ImportFailed,resolved.absolutePath,"CIR mesh conversion cancelled.",mi,0}); return result; }
        if(timeExceeded()) { result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,resolved.absolutePath,"CIR import time budget exceeded while converting meshes.",mi,0}); return result; }
        const aiMesh* src=scene->mMeshes[mi];
        if(!src) { document.meshes.emplace_back(); continue; }
        if(src->mNumVertices>limits.maxVertices-totalVertices) {
            result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,
                resolved.absolutePath,"CIR aggregate vertex budget exceeded.",mi,0}); return result;
        }
        totalVertices+=src->mNumVertices;
        const std::uint64_t vertexBytes=static_cast<std::uint64_t>(src->mNumVertices)*sizeof(CIRVertex);
        if(!reserveWorkingBytes(vertexBytes)) {
            result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,
                resolved.absolutePath,"CIR aggregate working-memory budget exceeded by mesh vertices.",mi,0}); return result;
        }
        if(src->mNumBones>limits.maxBonesPerMesh || src->mNumAnimMeshes>limits.maxMorphTargetsPerMesh) {
            result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,
                resolved.absolutePath,"CIR per-mesh bone or morph-target budget exceeded.",mi,0}); return result;
        }
        CIRMesh mesh; mesh.name=src->mName.length?src->mName.C_Str():"Mesh_"+std::to_string(mi);
        mesh.materialIndex=src->mMaterialIndex;
        if(mesh.materialIndex>=document.materials.size()) mesh.materialIndex=0;
        mesh.vertices.resize(src->mNumVertices);
        std::vector<std::vector<std::pair<std::uint32_t,float>>> influences(src->mNumVertices);
        for(unsigned vi=0;vi<src->mNumVertices;++vi) {
            if((vi&1023U)==0U && cancellation.stop_requested()) { result.AddDiagnostic({DiagnosticSeverity::Warning,ImportStage::Normalize,ImportError::ImportFailed,resolved.absolutePath,"CIR vertex conversion cancelled.",vi,0}); return result; }
            auto& v=mesh.vertices[vi];
            if(src->HasPositions()) {
                if(!Finite(src->mVertices[vi])) {
                    result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ImportFailed,
                        resolved.absolutePath,"CIR contains a non-finite vertex position.",vi,0}); return result;
                }
                v.position=Convert(src->mVertices[vi]);
            }
            if(src->HasNormals()) { if(!Finite(src->mNormals[vi])) return result; v.normal=Convert(src->mNormals[vi]); }
            if(src->HasTangentsAndBitangents()) v.tangent=Convert(src->mTangents[vi]);
            if(src->HasTextureCoords(0)) v.uv0={src->mTextureCoords[0][vi].x,src->mTextureCoords[0][vi].y};
        }
        for(unsigned fi=0;fi<src->mNumFaces;++fi) {
            if((fi&1023U)==0U && cancellation.stop_requested()) { result.AddDiagnostic({DiagnosticSeverity::Warning,ImportStage::Normalize,ImportError::ImportFailed,resolved.absolutePath,"CIR face conversion cancelled.",fi,0}); return result; }
            const auto& face=src->mFaces[fi]; if(face.mNumIndices!=3) continue;
            if(totalIndices>limits.maxIndices || limits.maxIndices-totalIndices<3) {
                result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,
                    resolved.absolutePath,"CIR aggregate index budget exceeded.",fi,0}); return result;
            }
            for(unsigned k=0;k<3;++k) {
                if(face.mIndices[k]>=src->mNumVertices) {
                    result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ImportFailed,
                        resolved.absolutePath,"CIR face index is outside its mesh vertex array.",fi,0}); return result;
                }
                if(!reserveWorkingBytes(sizeof(std::uint32_t))) {
                    result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,
                        resolved.absolutePath,"CIR aggregate working-memory budget exceeded by index data.",fi,0}); return result;
                }
                mesh.indices.push_back(face.mIndices[k]); ++totalIndices;
            }
        }
        if(!reserveWorkingBytes(static_cast<std::uint64_t>(src->mNumBones)*sizeof(CIRBone))) {
            result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,
                resolved.absolutePath,"CIR aggregate working-memory budget exceeded by skin data.",mi,0}); return result;
        }
        for(unsigned bi=0;bi<src->mNumBones;++bi) {
            if(cancellation.stop_requested()) { result.AddDiagnostic({DiagnosticSeverity::Warning,ImportStage::Normalize,ImportError::ImportFailed,resolved.absolutePath,"CIR bone conversion cancelled.",bi,0}); return result; }
            const aiBone* bone=src->mBones[bi]; if(!bone) continue;
            const std::uint32_t boneIndex=static_cast<std::uint32_t>(mesh.bones.size());
            mesh.bones.push_back({bone->mName.C_Str(),Convert(bone->mOffsetMatrix)});
            for(unsigned wi=0;wi<bone->mNumWeights;++wi) {
                if((wi&4095U)==0U && cancellation.stop_requested()) { result.AddDiagnostic({DiagnosticSeverity::Warning,ImportStage::Normalize,ImportError::ImportFailed,resolved.absolutePath,"CIR skin-weight conversion cancelled.",wi,0}); return result; }
                const auto& weight=bone->mWeights[wi];
                if(weight.mVertexId>=influences.size() || !std::isfinite(weight.mWeight) || weight.mWeight<=0) continue;
                influences[weight.mVertexId].push_back({boneIndex,weight.mWeight});
            }
        }
        for(std::size_t vi=0;vi<mesh.vertices.size();++vi) {
            if((vi&1023U)==0U && cancellation.stop_requested()) { result.AddDiagnostic({DiagnosticSeverity::Warning,ImportStage::Normalize,ImportError::ImportFailed,resolved.absolutePath,"CIR influence normalization cancelled.",vi,0}); return result; }
            auto& list=influences[vi];
            std::sort(list.begin(),list.end(),[](const auto& a,const auto& b){return a.second>b.second;});
            auto& v=mesh.vertices[vi]; float sum=0;
            for(std::size_t k=0;k<(std::min)(std::size_t{4},list.size());++k) {
                v.joints[k]=list[k].first; v.weights[k]=list[k].second; sum+=list[k].second;
            }
            if(sum>0) for(float& w:v.weights) w/=sum;
        }
        for(unsigned ai=0;ai<src->mNumAnimMeshes;++ai) {
            if(timeExceeded()) { result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,resolved.absolutePath,"CIR import time budget exceeded while converting morph targets.",ai,0}); return result; }
            const aiAnimMesh* morph=src->mAnimMeshes[ai]; if(!morph) continue;
            CIRMorphTarget target; target.name=morph->mName.C_Str(); target.initialWeight=morph->mWeight;
            if(morph->HasPositions()) {
                target.positionDeltas.resize(src->mNumVertices);
                for(unsigned vi=0;vi<src->mNumVertices;++vi)
                    target.positionDeltas[vi]=Delta(morph->mVertices[vi],src->mVertices[vi]);
            }
            if(morph->HasNormals()) {
                target.normalDeltas.resize(src->mNumVertices);
                for(unsigned vi=0;vi<src->mNumVertices;++vi)
                    target.normalDeltas[vi]=Delta(morph->mNormals[vi],src->mNormals[vi]);
            }
            if(morph->HasTangentsAndBitangents()) {
                target.tangentDeltas.resize(src->mNumVertices);
                for(unsigned vi=0;vi<src->mNumVertices;++vi)
                    target.tangentDeltas[vi]=Delta(morph->mTangents[vi],src->mTangents[vi]);
            }
            const std::uint64_t morphBytes=static_cast<std::uint64_t>(target.positionDeltas.size()+target.normalDeltas.size()+target.tangentDeltas.size())*sizeof(CIRVec3);
            if(!reserveWorkingBytes(morphBytes)) {
                result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,
                    resolved.absolutePath,"CIR aggregate working-memory budget exceeded by morph targets.",ai,0}); return result;
            }
            mesh.morphTargets.push_back(std::move(target));
        }
        document.meshes.push_back(std::move(mesh));
    }

    std::vector<std::pair<const aiNode*,std::int32_t>> nodeStack{{scene->mRootNode,-1}};
    while(!nodeStack.empty()) {
        if(cancellation.stop_requested()) { result.AddDiagnostic({DiagnosticSeverity::Warning,ImportStage::Normalize,ImportError::ImportFailed,resolved.absolutePath,"CIR scene hierarchy conversion cancelled.",document.nodes.size(),0}); return result; }
        if(timeExceeded() || document.nodes.size()>=limits.maxSceneNodes) {
            result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,
                resolved.absolutePath,"CIR scene-node or time budget exceeded.",document.nodes.size(),0}); return result;
        }
        const auto [node,parent]=nodeStack.back(); nodeStack.pop_back();
        CIRSceneNode out; out.name=node->mName.C_Str(); out.parent=parent; out.localTransform=Convert(node->mTransformation);
        const auto index=static_cast<std::uint32_t>(document.nodes.size());
        for(unsigned i=0;i<node->mNumMeshes;++i)
            if(node->mMeshes[i]<document.meshes.size()) out.meshIndices.push_back(node->mMeshes[i]);
        document.nodes.push_back(std::move(out));
        if(parent>=0) document.nodes[static_cast<std::size_t>(parent)].children.push_back(index);
        if(!reserveWorkingBytes(sizeof(CIRSceneNode))) {
            result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,
                resolved.absolutePath,"CIR aggregate working-memory budget exceeded by scene nodes.",index,0}); return result;
        }
        for(unsigned i=node->mNumChildren;i>0;--i)
            nodeStack.push_back({node->mChildren[i-1],static_cast<std::int32_t>(index)});
    }

    if(scene->mNumAnimations>limits.maxAnimations) { result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,resolved.absolutePath,"CIR animation count exceeds configured limits.",0,0}); return result; }
    document.animations.reserve(scene->mNumAnimations);
    std::uint64_t animationKeys=0;
    for(unsigned ai=0;ai<scene->mNumAnimations;++ai) {
        if(cancellation.stop_requested()) { result.AddDiagnostic({DiagnosticSeverity::Warning,ImportStage::Normalize,ImportError::ImportFailed,resolved.absolutePath,"CIR animation conversion cancelled.",ai,0}); return result; }
        if(timeExceeded()) { result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,resolved.absolutePath,"CIR import time budget exceeded while converting animations.",ai,0}); return result; }
        const aiAnimation* src=scene->mAnimations[ai]; if(!src) continue;
        CIRAnimation animation; animation.name=src->mName.C_Str();
        animation.durationTicks=src->mDuration; animation.ticksPerSecond=src->mTicksPerSecond;
        for(unsigned ci=0;ci<src->mNumChannels;++ci) {
            const aiNodeAnim* channel=src->mChannels[ci]; if(!channel) continue;
            CIRAnimationChannel out; out.nodeName=channel->mNodeName.C_Str();
            animationKeys+=static_cast<std::uint64_t>(channel->mNumPositionKeys)+channel->mNumScalingKeys+channel->mNumRotationKeys;
            const std::uint64_t channelBytes=static_cast<std::uint64_t>(channel->mNumPositionKeys)*sizeof(CIRVectorKey)+
                static_cast<std::uint64_t>(channel->mNumScalingKeys)*sizeof(CIRVectorKey)+
                static_cast<std::uint64_t>(channel->mNumRotationKeys)*sizeof(CIRRotationKey);
            if(animationKeys>limits.maxAnimationKeys || !reserveWorkingBytes(channelBytes)) {
                result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Validate,ImportError::ResourceLimitExceeded,
                    resolved.absolutePath,"CIR animation-key or aggregate memory budget exceeded.",ci,0}); return result;
            }
            for(unsigned k=0;k<channel->mNumPositionKeys;++k) out.translations.push_back({channel->mPositionKeys[k].mTime,Convert(channel->mPositionKeys[k].mValue)});
            for(unsigned k=0;k<channel->mNumScalingKeys;++k) out.scales.push_back({channel->mScalingKeys[k].mTime,Convert(channel->mScalingKeys[k].mValue)});
            for(unsigned k=0;k<channel->mNumRotationKeys;++k) out.rotations.push_back({channel->mRotationKeys[k].mTime,Convert(channel->mRotationKeys[k].mValue)});
            animation.channels.push_back(std::move(out));
        }
        document.animations.push_back(std::move(animation));
    }
    if(cancellation.stop_requested()) { result.AddDiagnostic({DiagnosticSeverity::Warning,ImportStage::Normalize,ImportError::ImportFailed,resolved.absolutePath,"CIR import cancelled before result publication.",0,0}); return result; }
    result.value=std::move(document);
    return result;
}

} // namespace GPlatform::Project::AssetImport

namespace GPlatform::Project
{
AssetImport::ImportResult<AssetImport::CIRDocument> AssetPipeline::ImportCIR(
    const std::filesystem::path& relativePath, const std::filesystem::path& projectRoot,
    const AssetImport::ImportLimits& limits, std::stop_token cancellation)
{
    return AssetImport::CIRInterchangeImporter::ImportAssimp(
        relativePath, projectRoot, limits, cancellation);
}
} // namespace GPlatform::Project
