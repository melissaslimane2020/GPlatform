#include "GPlatform/Project/SkeletonCooking/SkeletonCooker.hpp"
#include <nlohmann/json.hpp>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace GPlatform::Project::SkeletonCooking {
namespace {
using Json = nlohmann::json;
void Fail(std::string* error, std::string message) { if (error) *error = std::move(message); }
bool MatrixFinite(const std::array<float,16>& m) {
    for (float v : m) if (!std::isfinite(v)) return false;
    return true;
}
bool ValidateNodeParents(const AssetImport::CIRDocument& source, std::string* error) {
    for (std::size_t i=0; i<source.nodes.size(); ++i) {
        const auto p=source.nodes[i].parent;
        if (p < -1 || (p >= 0 && static_cast<std::size_t>(p)>=source.nodes.size()) ||
            p==static_cast<std::int32_t>(i)) {
            Fail(error,"CIR node hierarchy has an invalid parent index."); return false;
        }
        std::unordered_set<std::size_t> seen;
        std::int32_t cursor=static_cast<std::int32_t>(i);
        while (cursor>=0) {
            const auto index=static_cast<std::size_t>(cursor);
            if (!seen.insert(index).second) {
                Fail(error,"CIR node hierarchy contains a cycle."); return false;
            }
            cursor=source.nodes[index].parent;
        }
    }
    return true;
}
bool ValidateImpl(const SkeletonArtifact& a, std::string* error) {
    if (a.schemaVersion != SkeletonArtifact::CurrentSchemaVersion) {
        Fail(error,"Unsupported skeleton artifact schema version."); return false;
    }
    if (a.joints.empty()) { Fail(error,"Skeleton must contain at least one joint."); return false; }
    std::unordered_set<std::string> names;
    for (std::size_t i=0;i<a.joints.size();++i) {
        const auto& j=a.joints[i];
        if (j.name.empty() || j.name.find('\0')!=std::string::npos || !names.insert(j.name).second) {
            Fail(error,"Joint names must be non-empty, NUL-free and unique."); return false;
        }
        if (j.parentIndex < -1 || (j.parentIndex>=0 &&
            (static_cast<std::size_t>(j.parentIndex)>=a.joints.size() ||
             static_cast<std::size_t>(j.parentIndex)==i))) {
            Fail(error,"Joint parent index is invalid."); return false;
        }
        if (!MatrixFinite(j.inverseBindMatrix)) {
            Fail(error,"Inverse bind matrix contains a non-finite component."); return false;
        }
        std::unordered_set<std::size_t> chain;
        std::int32_t p=static_cast<std::int32_t>(i);
        while (p>=0) {
            const auto index=static_cast<std::size_t>(p);
            if (!chain.insert(index).second) {
                Fail(error,"Skeleton hierarchy contains a cycle."); return false;
            }
            p=a.joints[index].parentIndex;
        }
    }
    for (const auto& v:a.vertexInfluences) {
        double sum=0.0;
        for (std::size_t slot=0;slot<4;++slot) {
            const float w=v.weights[slot];
            if (!std::isfinite(w) || w<0.0f) {
                Fail(error,"Joint weights must be finite and non-negative."); return false;
            }
            if (w>0.0f && v.joints[slot]>=a.joints.size()) {
                Fail(error,"Positive joint weight references an absent joint."); return false;
            }
            sum+=w;
        }
        if (sum>0.0 && std::abs(sum-1.0)>1.0e-3) {
            Fail(error,"Non-zero joint weights must sum to one within 1e-3."); return false;
        }
    }
    return true;
}
}
bool SkeletonCooker::Validate(const SkeletonArtifact& a,std::string* error) {
    return ValidateImpl(a,error);
}
std::optional<SkeletonArtifact> SkeletonCooker::Cook(
    const AssetImport::CIRDocument& source,std::uint32_t meshIndex,std::string* error) {
    if (meshIndex>=source.meshes.size()) { Fail(error,"Mesh index is out of range."); return std::nullopt; }
    if (!ValidateNodeParents(source,error)) return std::nullopt;
    const auto& mesh=source.meshes[meshIndex];
    if (mesh.bones.empty()) { Fail(error,"Selected mesh has no bones."); return std::nullopt; }
    std::unordered_map<std::string,std::size_t> nodes;
    std::unordered_set<std::string> ambiguous;
    for (std::size_t i=0;i<source.nodes.size();++i) {
        const auto& name=source.nodes[i].name;
        if (name.empty()) continue;
        if (!nodes.emplace(name,i).second) ambiguous.insert(name);
    }
    std::unordered_map<std::string,std::size_t> jointIndices;
    std::vector<std::size_t> boneNodes;
    SkeletonArtifact result;
    result.meshName=mesh.name;
    for (std::size_t i=0;i<mesh.bones.size();++i) {
        const auto& bone=mesh.bones[i];
        if (bone.name.empty() || !jointIndices.emplace(bone.name,i).second) {
            Fail(error,"Bone names must be non-empty and unique."); return std::nullopt;
        }
        const auto node=nodes.find(bone.name);
        if (node==nodes.end() || ambiguous.count(bone.name)) {
            Fail(error,"Each bone must resolve to exactly one CIR scene node."); return std::nullopt;
        }
        boneNodes.push_back(node->second);
        SkeletonJoint joint;
        joint.name=bone.name;
        joint.inverseBindMatrix=bone.inverseBind.matrix;
        result.joints.push_back(std::move(joint));
    }
    for (std::size_t i=0;i<boneNodes.size();++i) {
        auto parent=source.nodes[boneNodes[i]].parent;
        while (parent>=0) {
            const auto& name=source.nodes[static_cast<std::size_t>(parent)].name;
            const auto found=jointIndices.find(name);
            if (found!=jointIndices.end()) {
                result.joints[i].parentIndex=static_cast<std::int32_t>(found->second);
                break;
            }
            parent=source.nodes[static_cast<std::size_t>(parent)].parent;
        }
    }
    result.vertexInfluences.reserve(mesh.vertices.size());
    for (const auto& vertex:mesh.vertices)
        result.vertexInfluences.push_back({vertex.joints,vertex.weights});
    if (!ValidateImpl(result,error)) return std::nullopt;
    return result;
}
std::optional<std::string> SkeletonCooker::Serialize(const SkeletonArtifact& a,std::string* error) {
    if (!ValidateImpl(a,error)) return std::nullopt;
    try {
        Json joints=Json::array(), vertices=Json::array();
        for (const auto& j:a.joints)
            joints.push_back({{"name",j.name},{"parentIndex",j.parentIndex},{"inverseBindMatrix",j.inverseBindMatrix}});
        for (const auto& v:a.vertexInfluences)
            vertices.push_back({{"joints",v.joints},{"weights",v.weights}});
        return Json{{"format","GPlatform.SkeletonArtifact"},{"schemaVersion",a.schemaVersion},
            {"meshName",a.meshName},{"joints",std::move(joints)},
            {"vertexInfluences",std::move(vertices)}}.dump(2)+"\n";
    } catch (const std::exception& e) {
        Fail(error,std::string("Skeleton serialization failed: ")+e.what()); return std::nullopt;
    }
}
std::optional<SkeletonArtifact> SkeletonCooker::Deserialize(std::string_view json,std::string* error) {
    try {
        const Json root=Json::parse(json.begin(),json.end());
        if (root.at("format")!="GPlatform.SkeletonArtifact") {
            Fail(error,"Input is not a GPlatform skeleton artifact."); return std::nullopt;
        }
        SkeletonArtifact a;
        a.schemaVersion=root.at("schemaVersion").get<std::uint32_t>();
        a.meshName=root.at("meshName").get<std::string>();
        for (const auto& item:root.at("joints")) {
            SkeletonJoint j;
            j.name=item.at("name").get<std::string>();
            j.parentIndex=item.at("parentIndex").get<std::int32_t>();
            j.inverseBindMatrix=item.at("inverseBindMatrix").get<std::array<float,16>>();
            a.joints.push_back(std::move(j));
        }
        for (const auto& item:root.at("vertexInfluences")) {
            JointInfluence v;
            v.joints=item.at("joints").get<std::array<std::uint32_t,4>>();
            v.weights=item.at("weights").get<std::array<float,4>>();
            a.vertexInfluences.push_back(v);
        }
        if (!ValidateImpl(a,error)) return std::nullopt;
        return a;
    } catch (const std::exception& e) {
        Fail(error,std::string("Skeleton artifact parsing failed: ")+e.what()); return std::nullopt;
    }
}
}
