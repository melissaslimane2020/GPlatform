#include "GPlatform/Project/AssetImport/CIRBinarySerializer.hpp"
#include <algorithm>
#include <bit>
#include <iterator>
#include <cmath>
#include <cstring>
#include <limits>
#include <type_traits>
namespace GPlatform::Project::AssetImport {
namespace {
constexpr std::byte Magic[8]={std::byte{'G'},std::byte{'P'},std::byte{'C'},std::byte{'I'},std::byte{'R'},std::byte{'\r'},std::byte{'\n'},std::byte{0}};
constexpr std::uint64_t MaxString=1ULL<<20;
constexpr std::uint64_t MaxElements=20'000'000;
struct Writer {
 std::vector<std::byte> b;
 template<class T> void U(T v){static_assert(std::is_unsigned_v<T>);for(std::size_t i=0;i<sizeof(T);++i)b.push_back(static_cast<std::byte>((v>>(i*8))&0xff));}
 void F(float v){U(std::bit_cast<std::uint32_t>(v));}
 void D(double v){U(std::bit_cast<std::uint64_t>(v));}
 void S(const std::string& s){U<std::uint32_t>(static_cast<std::uint32_t>(s.size()));for(unsigned char c:s)b.push_back(static_cast<std::byte>(c));}
 template<class T,class Fn> void V(const std::vector<T>& v,Fn fn){U<std::uint32_t>(static_cast<std::uint32_t>(v.size()));for(const auto& x:v)fn(x);}
};
struct Reader {
 std::span<const std::byte> b; std::size_t p=0; bool ok=true; std::uint64_t budget=0, allocated=0;
 template<class T> T U(){static_assert(std::is_unsigned_v<T>);if(!ok||b.size()-p<sizeof(T)){ok=false;return 0;}T v=0;for(std::size_t i=0;i<sizeof(T);++i)v|=static_cast<T>(std::to_integer<unsigned char>(b[p++]))<<(i*8);return v;}
 float F(){return std::bit_cast<float>(U<std::uint32_t>());}
 double D(){return std::bit_cast<double>(U<std::uint64_t>());}
 std::string S(){auto n=U<std::uint32_t>();if(!ok||n>MaxString||b.size()-p<n||n>budget-allocated){ok=false;return{};}allocated+=n;std::string s(reinterpret_cast<const char*>(b.data()+p),n);p+=n;return s;}
 template<class T,class Fn> std::vector<T> V(Fn fn,std::uint64_t max=MaxElements){auto n=U<std::uint32_t>();const auto bytes=static_cast<std::uint64_t>(n)*sizeof(T);if(!ok||n>max||bytes>budget-allocated||n>b.size()-p){ok=false;return{};}allocated+=bytes;std::vector<T> v;v.reserve(n);for(std::uint32_t i=0;i<n&&ok;++i)v.push_back(fn());return v;}
};
void vec3(Writer&w,const CIRVec3&v){w.F(v.x);w.F(v.y);w.F(v.z);}
CIRVec3 vec3(Reader&r){return{r.F(),r.F(),r.F()};}
void quat(Writer&w,const CIRQuat&q){w.F(q.x);w.F(q.y);w.F(q.z);w.F(q.w);}
CIRQuat quat(Reader&r){return{r.F(),r.F(),r.F(),r.F()};}
void transform(Writer&w,const CIRTransform&t){for(float f:t.matrix)w.F(f);}
CIRTransform transform(Reader&r){CIRTransform t;for(float&f:t.matrix)f=r.F();return t;}
bool finite(const CIRVec3&v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
bool finite(const CIRTransform&t){for(float f:t.matrix)if(!std::isfinite(f))return false;return true;}
bool validString(const std::string&s){return s.size()<=MaxString;}
bool validate(const CIRDocument&d,const ImportLimits&l,std::string&why){
 if(d.schemaVersion!=CIRBinarySerializer::CurrentSchemaVersion){why="Unsupported CIR schema version.";return false;}
 if(d.nodes.size()>l.maxSceneNodes||d.meshes.size()>l.maxDependencies||d.materials.size()>l.maxMaterials||d.animations.size()>l.maxAnimations){why="CIR top-level element limit exceeded.";return false;}
 std::uint64_t vertices=0,indices=0,keys=0;
 if(!validString(d.sourcePath.generic_string())){why="CIR source path exceeds string limits.";return false;}
 for(std::size_t i=0;i<d.nodes.size();++i){const auto&n=d.nodes[i];if(n.parent < -1 || n.parent>=static_cast<std::int32_t>(d.nodes.size())||n.parent==static_cast<std::int32_t>(i)||!finite(n.localTransform)||!validString(n.name)){why="Invalid node parent or transform.";return false;}for(auto m:n.meshIndices)if(m>=d.meshes.size()){why="Node references a missing mesh.";return false;}for(auto c:n.children)if(c>=d.nodes.size()||d.nodes[c].parent!=static_cast<std::int32_t>(i)){why="Invalid child-node relationship.";return false;}}
 for(const auto&mat:d.materials){if(!validString(mat.name)||!validString(mat.baseColorTexture)||!validString(mat.metallicRoughnessTexture)||!validString(mat.normalTexture)||!validString(mat.occlusionTexture)||!validString(mat.emissiveTexture)||!std::isfinite(mat.metallic)||!std::isfinite(mat.roughness)||!std::isfinite(mat.opacity)||!std::isfinite(mat.alphaCutoff)||!finite(mat.emissive)){why="Invalid material strings or scalar values.";return false;}for(float v:mat.baseColor)if(!std::isfinite(v)){why="Non-finite material base color.";return false;}}
 for(const auto&m:d.meshes){if(!validString(m.name)){why="Mesh name exceeds string limits.";return false;}vertices+=m.vertices.size();indices+=m.indices.size();if(vertices>l.maxVertices||indices>l.maxIndices||m.materialIndex>=d.materials.size()&&!d.materials.empty()||m.bones.size()>l.maxBonesPerMesh||m.morphTargets.size()>l.maxMorphTargetsPerMesh){why="Mesh limits or material reference invalid.";return false;}for(auto ix:m.indices)if(ix>=m.vertices.size()){why="Mesh index is out of range.";return false;}for(const auto&v:m.vertices){if(!finite(v.position)||!finite(v.normal)||!finite(v.tangent)||!std::isfinite(v.uv0[0])||!std::isfinite(v.uv0[1])){why="Non-finite vertex attribute.";return false;}float sum=0;for(std::size_t j=0;j<4;++j){if(v.joints[j]>=m.bones.size()&&v.weights[j]>0){why="Vertex references a missing bone.";return false;}if(!std::isfinite(v.weights[j])||v.weights[j]<0){why="Invalid skin weight.";return false;}sum+=v.weights[j];}if(sum>1.001f){why="Skin weights are not normalized.";return false;}}for(const auto&b:m.bones)if(!validString(b.name)||!finite(b.inverseBind)){why="Non-finite inverse bind matrix.";return false;}for(const auto&t:m.morphTargets){if(!validString(t.name)||(!t.positionDeltas.empty()&&t.positionDeltas.size()!=m.vertices.size())||(!t.normalDeltas.empty()&&t.normalDeltas.size()!=m.vertices.size())||(!t.tangentDeltas.empty()&&t.tangentDeltas.size()!=m.vertices.size())||!std::isfinite(t.initialWeight)){why="Invalid morph target dimensions or weight.";return false;}for(const auto&v:t.positionDeltas)if(!finite(v)){why="Non-finite morph delta.";return false;}for(const auto&v:t.normalDeltas)if(!finite(v)){why="Non-finite morph delta.";return false;}for(const auto&v:t.tangentDeltas)if(!finite(v)){why="Non-finite morph delta.";return false;}}}
 for(const auto&a:d.animations){if(!validString(a.name)||!std::isfinite(a.durationTicks)||!std::isfinite(a.ticksPerSecond)||a.durationTicks<0||a.ticksPerSecond<0){why="Invalid animation duration.";return false;}for(const auto&c:a.channels){if(!validString(c.nodeName)){why="Animation channel name exceeds string limits.";return false;}auto check=[&](const auto&v){double last=-1;for(const auto&k:v){if(!std::isfinite(k.time)||k.time<last||k.time<0){return false;}last=k.time;++keys;}return true;};if(!check(c.translations)||!check(c.scales)||!check(c.rotations)){why="Animation keys are not finite and monotonic.";return false;}for(const auto&k:c.translations)if(!finite(k.value)){why="Invalid translation key.";return false;}for(const auto&k:c.scales)if(!finite(k.value)){why="Invalid scale key.";return false;}for(const auto&k:c.rotations)if(!std::isfinite(k.value.x)||!std::isfinite(k.value.y)||!std::isfinite(k.value.z)||!std::isfinite(k.value.w)){why="Invalid rotation key.";return false;}}}if(keys>l.maxAnimationKeys){why="Animation key limit exceeded.";return false;}
 return true;
}
void writeDocument(Writer&w,const CIRDocument&d){
 w.U<std::uint32_t>(CIRBinarySerializer::CurrentSchemaVersion);w.S(d.sourcePath.generic_string());
 w.V(d.nodes,[&](const CIRSceneNode&n){w.S(n.name);w.U<std::uint32_t>(static_cast<std::uint32_t>(n.parent));transform(w,n.localTransform);w.V(n.meshIndices,[&](auto x){w.U<std::uint32_t>(x);});w.V(n.children,[&](auto x){w.U<std::uint32_t>(x);});});
 w.V(d.materials,[&](const CIRPBRMaterial&m){w.S(m.name);for(float x:m.baseColor)w.F(x);vec3(w,m.emissive);w.F(m.metallic);w.F(m.roughness);w.F(m.opacity);w.F(m.alphaCutoff);w.S(m.baseColorTexture);w.S(m.metallicRoughnessTexture);w.S(m.normalTexture);w.S(m.occlusionTexture);w.S(m.emissiveTexture);w.U<std::uint8_t>(m.doubleSided?1:0);});
 w.V(d.meshes,[&](const CIRMesh&m){w.S(m.name);w.U<std::uint32_t>(m.materialIndex);w.V(m.vertices,[&](const CIRVertex&v){vec3(w,v.position);vec3(w,v.normal);vec3(w,v.tangent);for(float x:v.uv0)w.F(x);for(auto x:v.joints)w.U<std::uint32_t>(x);for(float x:v.weights)w.F(x);});w.V(m.indices,[&](auto x){w.U<std::uint32_t>(x);});w.V(m.bones,[&](const CIRBone&b){w.S(b.name);transform(w,b.inverseBind);});w.V(m.morphTargets,[&](const CIRMorphTarget&t){w.S(t.name);w.F(t.initialWeight);w.V(t.positionDeltas,[&](auto x){vec3(w,x);});w.V(t.normalDeltas,[&](auto x){vec3(w,x);});w.V(t.tangentDeltas,[&](auto x){vec3(w,x);});});});
 w.V(d.animations,[&](const CIRAnimation&a){w.S(a.name);w.D(a.durationTicks);w.D(a.ticksPerSecond);w.V(a.channels,[&](const CIRAnimationChannel&c){w.S(c.nodeName);w.V(c.translations,[&](const CIRVectorKey&k){w.D(k.time);vec3(w,k.value);});w.V(c.scales,[&](const CIRVectorKey&k){w.D(k.time);vec3(w,k.value);});w.V(c.rotations,[&](const CIRRotationKey&k){w.D(k.time);quat(w,k.value);});});});
}
CIRDocument readDocument(Reader&r){
 CIRDocument d;d.schemaVersion=r.U<std::uint32_t>();d.sourcePath=std::filesystem::u8path(r.S());
 d.nodes=r.V<CIRSceneNode>([&]{CIRSceneNode n;n.name=r.S();n.parent=static_cast<std::int32_t>(r.U<std::uint32_t>());n.localTransform=transform(r);n.meshIndices=r.V<std::uint32_t>([&]{return r.U<std::uint32_t>();});n.children=r.V<std::uint32_t>([&]{return r.U<std::uint32_t>();});return n;});
 d.materials=r.V<CIRPBRMaterial>([&]{CIRPBRMaterial m;m.name=r.S();for(float&x:m.baseColor)x=r.F();m.emissive=vec3(r);m.metallic=r.F();m.roughness=r.F();m.opacity=r.F();m.alphaCutoff=r.F();m.baseColorTexture=r.S();m.metallicRoughnessTexture=r.S();m.normalTexture=r.S();m.occlusionTexture=r.S();m.emissiveTexture=r.S();m.doubleSided=r.U<std::uint8_t>()!=0;return m;},4096);
 d.meshes=r.V<CIRMesh>([&]{CIRMesh m;m.name=r.S();m.materialIndex=r.U<std::uint32_t>();m.vertices=r.V<CIRVertex>([&]{CIRVertex v;v.position=vec3(r);v.normal=vec3(r);v.tangent=vec3(r);for(float&x:v.uv0)x=r.F();for(auto&x:v.joints)x=r.U<std::uint32_t>();for(float&x:v.weights)x=r.F();return v;});m.indices=r.V<std::uint32_t>([&]{return r.U<std::uint32_t>();});m.bones=r.V<CIRBone>([&]{CIRBone b;b.name=r.S();b.inverseBind=transform(r);return b;},65536);m.morphTargets=r.V<CIRMorphTarget>([&]{CIRMorphTarget t;t.name=r.S();t.initialWeight=r.F();t.positionDeltas=r.V<CIRVec3>([&]{return vec3(r);});t.normalDeltas=r.V<CIRVec3>([&]{return vec3(r);});t.tangentDeltas=r.V<CIRVec3>([&]{return vec3(r);});return t;},4096);return m;});
 d.animations=r.V<CIRAnimation>([&]{CIRAnimation a;a.name=r.S();a.durationTicks=r.D();a.ticksPerSecond=r.D();a.channels=r.V<CIRAnimationChannel>([&]{CIRAnimationChannel c;c.nodeName=r.S();c.translations=r.V<CIRVectorKey>([&]{CIRVectorKey k;k.time=r.D();k.value=vec3(r);return k;});c.scales=r.V<CIRVectorKey>([&]{CIRVectorKey k;k.time=r.D();k.value=vec3(r);return k;});c.rotations=r.V<CIRRotationKey>([&]{CIRRotationKey k;k.time=r.D();k.value=quat(r);return k;});return c;});return a;},4096);
 return d;
}
ImportDiagnostic error(ImportError code,const char* message){return{DiagnosticSeverity::Error,ImportStage::Validate,code,{},message,0,0};}
}
ImportResult<std::vector<std::byte>> CIRBinarySerializer::Serialize(const CIRDocument&d,const ImportLimits&l){
 ImportResult<std::vector<std::byte>> out;std::string why;if(!validate(d,l,why)){out.AddDiagnostic(error(ImportError::InvalidSourceData,why.c_str()));return out;}
 Writer w;w.b.insert(w.b.end(),std::begin(Magic),std::end(Magic));writeDocument(w,d);if(w.b.size()>l.maxTotalWorkingBytes){out.AddDiagnostic(error(ImportError::ResourceLimitExceeded,"Serialized CIR exceeds the configured byte budget."));return out;}out.value=std::move(w.b);return out;
}
ImportResult<CIRDocument> CIRBinarySerializer::Deserialize(std::span<const std::byte>b,const ImportLimits&l){
 ImportResult<CIRDocument> out;if(b.size()<sizeof(Magic)+sizeof(std::uint32_t)||b.size()>l.maxTotalWorkingBytes||!std::equal(std::begin(Magic),std::end(Magic),b.begin())){out.AddDiagnostic(error(ImportError::InvalidSourceData,"CIR header is invalid or payload exceeds limits."));return out;}
 const auto schemaOffset=sizeof(Magic);
 const std::uint32_t encodedSchema=std::to_integer<std::uint32_t>(b[schemaOffset])|
  (std::to_integer<std::uint32_t>(b[schemaOffset+1])<<8)|
  (std::to_integer<std::uint32_t>(b[schemaOffset+2])<<16)|
  (std::to_integer<std::uint32_t>(b[schemaOffset+3])<<24);
 if(encodedSchema!=CIRBinarySerializer::CurrentSchemaVersion){out.AddDiagnostic(error(ImportError::InvalidSourceData,"CIR schema version is unsupported."));return out;}
 Reader r{b.subspan(sizeof(Magic)),0,true,l.maxTotalWorkingBytes,0};auto d=readDocument(r);std::string why;if(!r.ok||r.p!=r.b.size()||!validate(d,l,why)){out.AddDiagnostic(error(ImportError::InvalidSourceData,r.ok?(why.empty()?"CIR payload contains trailing bytes.":why.c_str()):"CIR payload is truncated or contains oversized fields."));return out;}out.value=std::move(d);return out;
}
}
