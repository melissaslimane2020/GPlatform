#pragma once
#include "Graph.hpp"
#include "GraphFingerprint.hpp"
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace GPlatform::DependencyGraph {
namespace snapshot_repository_detail {
inline constexpr std::uint64_t MaxCollection=1000000,MaxString=16*1024*1024;
inline bool ValidSnapshotId(const std::string& id){return !id.empty()&&id.size()<=256&&std::all_of(id.begin(),id.end(),[](unsigned char ch){return std::isalnum(ch)||ch=='-'||ch=='_';});}
inline bool WriteU64(std::ostream& out,std::uint64_t value){for(unsigned i=0;i<8;++i){const char b=static_cast<char>((value>>(i*8))&0xff);out.write(&b,1);}return static_cast<bool>(out);}
inline bool ReadU64(std::istream& in,std::uint64_t& value){value=0;for(unsigned i=0;i<8;++i){char b{};if(!in.read(&b,1))return false;value|=static_cast<std::uint64_t>(static_cast<unsigned char>(b))<<(i*8);}return true;}
inline bool WriteString(std::ostream& out,const std::string& value){return WriteU64(out,value.size())&&(out.write(value.data(),static_cast<std::streamsize>(value.size())),static_cast<bool>(out));}
inline bool ReadString(std::istream& in,std::string& value){std::uint64_t size{};if(!ReadU64(in,size)||size>MaxString)return false;value.resize(static_cast<std::size_t>(size));return size==0||static_cast<bool>(in.read(value.data(),static_cast<std::streamsize>(size)));}
inline bool WriteStrings(std::ostream& out,const auto& values){if(!WriteU64(out,values.size()))return false;for(const auto& value:values)if(!WriteString(out,value))return false;return true;}
inline bool ReadStrings(std::istream& in,std::set<std::string>& values){std::uint64_t count{};if(!ReadU64(in,count)||count>MaxCollection)return false;for(std::uint64_t i=0;i<count;++i){std::string value;if(!ReadString(in,value)||!values.insert(std::move(value)).second)return false;}return true;}
inline bool WriteMap(std::ostream& out,const std::map<std::string,std::string>& values){if(!WriteU64(out,values.size()))return false;for(const auto&[k,v]:values)if(!WriteString(out,k)||!WriteString(out,v))return false;return true;}
inline bool ReadMap(std::istream& in,std::map<std::string,std::string>& values){std::uint64_t count{};if(!ReadU64(in,count)||count>MaxCollection)return false;for(std::uint64_t i=0;i<count;++i){std::string k,v;if(!ReadString(in,k)||!ReadString(in,v)||!values.emplace(std::move(k),std::move(v)).second)return false;}return true;}
inline bool WriteSource(std::ostream& o,const Source& s){return WriteString(o,s.system)&&WriteString(o,s.record_id)&&WriteString(o,s.revision)&&WriteString(o,s.fingerprint)&&WriteString(o,s.captured_at_utc)&&WriteString(o,s.entity_uri)&&WriteU64(o,static_cast<std::uint64_t>(s.trust))&&WriteU64(o,static_cast<std::uint64_t>(s.status));}
inline bool ReadSource(std::istream& i,Source& s){std::uint64_t trust{},status{};if(!ReadString(i,s.system)||!ReadString(i,s.record_id)||!ReadString(i,s.revision)||!ReadString(i,s.fingerprint)||!ReadString(i,s.captured_at_utc)||!ReadString(i,s.entity_uri)||!ReadU64(i,trust)||!ReadU64(i,status)||trust>static_cast<std::uint64_t>(SourceTrust::Revoked)||status>static_cast<std::uint64_t>(SourceStatus::Invalidated))return false;s.trust=static_cast<SourceTrust>(trust);s.status=static_cast<SourceStatus>(status);return detail::ValidSource(s);}
inline bool WriteScope(std::ostream& o,const ConstraintScope& s){return WriteString(o,s.project)&&WriteString(o,s.platform)&&WriteString(o,s.architecture)&&WriteString(o,s.build_configuration)&&WriteString(o,s.runtime_environment)&&WriteStrings(o,s.features);}
inline bool ReadScope(std::istream& i,ConstraintScope& s){return ReadString(i,s.project)&&ReadString(i,s.platform)&&ReadString(i,s.architecture)&&ReadString(i,s.build_configuration)&&ReadString(i,s.runtime_environment)&&ReadStrings(i,s.features);}
inline bool WriteConstraints(std::ostream& o,const std::vector<Constraint>& values){if(!WriteU64(o,values.size()))return false;for(const auto& c:values)if(!WriteString(o,c.id)||!WriteU64(o,static_cast<std::uint64_t>(c.type))||!WriteString(o,c.expected)||!WriteString(o,c.target_node)||!WriteString(o,c.explanation)||!WriteScope(o,c.scope)||!WriteString(o,c.property_key))return false;return true;}
inline bool ReadConstraints(std::istream& i,std::vector<Constraint>& values){std::uint64_t count{};if(!ReadU64(i,count)||count>MaxCollection)return false;for(std::uint64_t n=0;n<count;++n){Constraint c;std::uint64_t type{};if(!ReadString(i,c.id)||!ReadU64(i,type)||type>static_cast<std::uint64_t>(ConstraintType::ConflictsWithNode)||!ReadString(i,c.expected)||!ReadString(i,c.target_node)||!ReadString(i,c.explanation)||!ReadScope(i,c.scope)||!ReadString(i,c.property_key))return false;c.type=static_cast<ConstraintType>(type);values.push_back(std::move(c));}return true;}
inline bool WriteContext(std::ostream& o,const Context& c){return WriteString(o,c.project)&&WriteString(o,c.platform)&&WriteString(o,c.architecture)&&WriteString(o,c.build_configuration)&&WriteString(o,c.runtime_environment)&&WriteStrings(o,c.features)&&WriteMap(o,c.properties)&&WriteStrings(o,c.capabilities);}
inline bool ReadContext(std::istream& i,Context& c){return ReadString(i,c.project)&&ReadString(i,c.platform)&&ReadString(i,c.architecture)&&ReadString(i,c.build_configuration)&&ReadString(i,c.runtime_environment)&&ReadStrings(i,c.features)&&ReadMap(i,c.properties)&&ReadStrings(i,c.capabilities);}
inline bool WriteSnapshot(std::ostream& o,const Snapshot& s,const std::string& schemaVersion,const std::string& policyVersion){
 o.write("GPGSNAP02",9);if(!o||!WriteString(o,schemaVersion)||!WriteString(o,policyVersion)||!WriteString(o,s.Id())||!WriteU64(o,s.Revision())||!WriteContext(o,s.GetContext())||!WriteU64(o,s.Nodes().size()))return false;
 for(const auto&[_,n]:s.Nodes())if(!WriteString(o,n.id)||!WriteString(o,n.kind)||!WriteString(o,n.label)||!WriteString(o,n.version)||!WriteSource(o,n.source)||!WriteMap(o,n.properties)||!WriteConstraints(o,n.constraints))return false;
 if(!WriteU64(o,s.Edges().size()))return false;for(const auto&[_,e]:s.Edges())if(!WriteString(o,e.id)||!WriteString(o,e.from)||!WriteString(o,e.to)||!WriteU64(o,static_cast<std::uint64_t>(e.type))||!WriteSource(o,e.source)||!WriteString(o,e.reason)||!WriteMap(o,e.properties)||!WriteConstraints(o,e.constraints))return false;return WriteString(o,GraphFingerprint::Compute(s))&&static_cast<bool>(o);
}
struct DecodedSnapshot { std::string schema_version,policy_version,id; std::uint64_t revision{}; Context context; std::map<std::string,Node> nodes; std::map<std::string,Edge> edges; std::string fingerprint; };
inline std::optional<DecodedSnapshot> ReadSnapshot(std::istream& i){
 char magic[9]{};if(!i.read(magic,9))return{};const std::string format(magic,9);if(format!="GPGSNAP01"&&format!="GPGSNAP02")return{};std::string schema,policy,id,fingerprint;std::uint64_t revision{},count{};Context context;std::map<std::string,Node> nodes;std::map<std::string,Edge> edges;
 if(!ReadString(i,schema)||schema.empty()||!ReadString(i,policy)||policy.empty()||!ReadString(i,id)||!ReadU64(i,revision)||!ReadContext(i,context)||!ReadU64(i,count)||count>MaxCollection)return{};
 for(std::uint64_t n=0;n<count;++n){Node node;if(!ReadString(i,node.id)||!ReadString(i,node.kind)||!ReadString(i,node.label)||!ReadString(i,node.version)||!ReadSource(i,node.source)||!ReadMap(i,node.properties)||!ReadConstraints(i,node.constraints)||!nodes.emplace(node.id,std::move(node)).second)return{};}
 if(!ReadU64(i,count)||count>MaxCollection)return{};
 for(std::uint64_t n=0;n<count;++n){Edge edge;std::uint64_t type{};if(!ReadString(i,edge.id)||!ReadString(i,edge.from)||!ReadString(i,edge.to)||!ReadU64(i,type)||type>static_cast<std::uint64_t>(EdgeType::Replaces)||!ReadSource(i,edge.source)||!ReadString(i,edge.reason)||!ReadMap(i,edge.properties)||!ReadConstraints(i,edge.constraints))return{};edge.type=static_cast<EdgeType>(type);if(!edges.emplace(edge.id,std::move(edge)).second)return{};}
 if(format=="GPGSNAP02"&&(!ReadString(i,fingerprint)||fingerprint.size()!=21||fingerprint.rfind("gpf1-",0)!=0))return{};
 if(i.peek()!=std::char_traits<char>::eof()||!detail::Validate(context,nodes,edges))return{};
 return DecodedSnapshot{std::move(schema),std::move(policy),std::move(id),revision,std::move(context),std::move(nodes),std::move(edges),std::move(fingerprint)};
}
}
struct SnapshotMetadata { std::string id,fingerprint,schema_version,policy_version;std::uint64_t revision{}; };
struct SnapshotRetentionPolicy { std::size_t maximum_snapshots{1000}; };
class SnapshotRepository final {
 std::filesystem::path root_;SnapshotRetentionPolicy retention_;std::string schema_version_{"1"},policy_version_{"1"};
 std::filesystem::path FileFor(const std::string& id)const{return root_/(id+".gpg");}
public:
 explicit SnapshotRepository(std::filesystem::path root,SnapshotRetentionPolicy policy={},std::string schemaVersion="1",std::string policyVersion="1"):root_(std::move(root)),retention_(policy),schema_version_(std::move(schemaVersion)),policy_version_(std::move(policyVersion)){}
 Result<void> Save(const SnapshotPtr& snapshot);
 Result<SnapshotPtr> Load(const std::string& id) const;
 Result<std::vector<SnapshotMetadata>> List() const;
 Result<void> Prune();
 const std::filesystem::path& Root()const noexcept{return root_;}
};
}