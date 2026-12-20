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
 o.write("GPGSNAP01",9);if(!o||!WriteString(o,schemaVersion)||!WriteString(o,policyVersion)||!WriteString(o,s.Id())||!WriteU64(o,s.Revision())||!WriteContext(o,s.GetContext())||!WriteU64(o,s.Nodes().size()))return false;
 for(const auto&[_,n]:s.Nodes())if(!WriteString(o,n.id)||!WriteString(o,n.kind)||!WriteString(o,n.label)||!WriteString(o,n.version)||!WriteSource(o,n.source)||!WriteMap(o,n.properties)||!WriteConstraints(o,n.constraints))return false;
 if(!WriteU64(o,s.Edges().size()))return false;for(const auto&[_,e]:s.Edges())if(!WriteString(o,e.id)||!WriteString(o,e.from)||!WriteString(o,e.to)||!WriteU64(o,static_cast<std::uint64_t>(e.type))||!WriteSource(o,e.source)||!WriteString(o,e.reason)||!WriteMap(o,e.properties)||!WriteConstraints(o,e.constraints))return false;return static_cast<bool>(o);
}
struct DecodedSnapshot { std::string schema_version,policy_version,id; std::uint64_t revision{}; Context context; std::map<std::string,Node> nodes; std::map<std::string,Edge> edges; };
inline std::optional<DecodedSnapshot> ReadSnapshot(std::istream& i){
 char magic[9]{};if(!i.read(magic,9)||std::string(magic,9)!="GPGSNAP01")return{};std::string schema,policy,id;std::uint64_t revision{},count{};Context context;std::map<std::string,Node> nodes;std::map<std::string,Edge> edges;
 if(!ReadString(i,schema)||schema.empty()||!ReadString(i,policy)||policy.empty()||!ReadString(i,id)||!ReadU64(i,revision)||!ReadContext(i,context)||!ReadU64(i,count)||count>MaxCollection)return{};
 for(std::uint64_t n=0;n<count;++n){Node node;if(!ReadString(i,node.id)||!ReadString(i,node.kind)||!ReadString(i,node.label)||!ReadString(i,node.version)||!ReadSource(i,node.source)||!ReadMap(i,node.properties)||!ReadConstraints(i,node.constraints)||!nodes.emplace(node.id,std::move(node)).second)return{};}
 if(!ReadU64(i,count)||count>MaxCollection)return{};
 for(std::uint64_t n=0;n<count;++n){Edge edge;std::uint64_t type{};if(!ReadString(i,edge.id)||!ReadString(i,edge.from)||!ReadString(i,edge.to)||!ReadU64(i,type)||type>static_cast<std::uint64_t>(EdgeType::Replaces)||!ReadSource(i,edge.source)||!ReadString(i,edge.reason)||!ReadMap(i,edge.properties)||!ReadConstraints(i,edge.constraints))return{};edge.type=static_cast<EdgeType>(type);if(!edges.emplace(edge.id,std::move(edge)).second)return{};}
 if(i.peek()!=std::char_traits<char>::eof()||!detail::Validate(context,nodes,edges))return{};
 return DecodedSnapshot{std::move(schema),std::move(policy),std::move(id),revision,std::move(context),std::move(nodes),std::move(edges)};
}
}
struct SnapshotMetadata { std::string id,fingerprint,schema_version,policy_version;std::uint64_t revision{}; };
struct SnapshotRetentionPolicy { std::size_t maximum_snapshots{1000}; };
class SnapshotRepository final {
 std::filesystem::path root_;SnapshotRetentionPolicy retention_;std::string schema_version_{"1"},policy_version_{"1"};
 std::filesystem::path FileFor(const std::string& id)const{return root_/(id+".gpg");}
public:
 explicit SnapshotRepository(std::filesystem::path root,SnapshotRetentionPolicy policy={},std::string schemaVersion="1",std::string policyVersion="1"):root_(std::move(root)),retention_(policy),schema_version_(std::move(schemaVersion)),policy_version_(std::move(policyVersion)){}
 Result<void> Save(const SnapshotPtr& snapshot){
  if(!snapshot)return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Cannot persist an empty snapshot"));if(!snapshot_repository_detail::ValidSnapshotId(snapshot->Id()))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Snapshot ID is not a safe repository filename",snapshot->Id()));
  std::error_code ec;std::filesystem::create_directories(root_,ec);if(ec)return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Cannot create snapshot repository: "+ec.message()));
  const auto destination=FileFor(snapshot->Id());if(std::filesystem::exists(destination,ec))return Result<void>::Failure(detail::MakeError(ErrorCode::AlreadyExists,"Snapshot already exists",snapshot->Id()));
  const auto temporary=destination.string()+".tmp-"+detail::NewStoreIdentity();{std::ofstream out(temporary,std::ios::binary|std::ios::trunc);if(!out||!snapshot_repository_detail::WriteSnapshot(out,*snapshot,schema_version_,policy_version_)){out.close();std::filesystem::remove(temporary,ec);return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Snapshot serialization failed",snapshot->Id()));}out.flush();if(!out){out.close();std::filesystem::remove(temporary,ec);return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Snapshot flush failed",snapshot->Id()));}}
  std::filesystem::rename(temporary,destination,ec);if(ec){const auto message=ec.message();std::error_code cleanupError;std::filesystem::remove(temporary,cleanupError);return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Atomic snapshot publish failed: "+message,snapshot->Id()));}
  const auto history=root_/"history.log";{std::ofstream log(history,std::ios::app);if(!log){std::filesystem::remove(destination,ec);return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Cannot append snapshot audit history",snapshot->Id()));}log<<snapshot->Revision()<<' '<<snapshot->Id()<<' '<<schema_version_<<' '<<policy_version_<<' '<<GraphFingerprint::Compute(*snapshot)<<'\n';log.flush();if(!log){log.close();std::filesystem::remove(destination,ec);return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Snapshot audit history write failed",snapshot->Id()));}}
  auto pruned=Prune();if(!pruned)return pruned;return Result<void>::Success();
 }
 Result<SnapshotPtr> Load(const std::string& id)const{
  if(!snapshot_repository_detail::ValidSnapshotId(id))return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Snapshot ID is not a safe repository filename",id));
  std::ifstream in(FileFor(id),std::ios::binary);if(!in)return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::NotFound,"Historical snapshot not found",id));
  auto decoded=snapshot_repository_detail::ReadSnapshot(in);if(!decoded||decoded->id!=id||decoded->schema_version!=schema_version_||decoded->policy_version!=policy_version_)return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Snapshot file is corrupt or incompatible",id));auto snapshot=SnapshotPtr(new Snapshot(std::move(decoded->id),decoded->revision,std::move(decoded->context),std::move(decoded->nodes),std::move(decoded->edges)));return Result<SnapshotPtr>::Success(std::move(snapshot));
 }
 Result<std::vector<SnapshotMetadata>> List()const{
  std::vector<SnapshotMetadata> items;std::error_code ec;if(!std::filesystem::exists(root_,ec))return Result<std::vector<SnapshotMetadata>>::Success({});
  for(const auto& entry:std::filesystem::directory_iterator(root_,ec)){if(ec)return Result<std::vector<SnapshotMetadata>>::Failure(detail::MakeError(ErrorCode::InvalidState,"Cannot enumerate snapshot repository: "+ec.message()));if(entry.path().extension()!=".gpg")continue;std::ifstream in(entry.path(),std::ios::binary);auto decoded=snapshot_repository_detail::ReadSnapshot(in);if(!decoded)return Result<std::vector<SnapshotMetadata>>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Corrupt snapshot encountered",entry.path().filename().string()));auto snapshot=SnapshotPtr(new Snapshot(decoded->id,decoded->revision,std::move(decoded->context),std::move(decoded->nodes),std::move(decoded->edges)));items.push_back({snapshot->Id(),GraphFingerprint::Compute(*snapshot),decoded->schema_version,decoded->policy_version,snapshot->Revision()});}
  std::sort(items.begin(),items.end(),[](const auto&a,const auto&b){return a.revision==b.revision?a.id<b.id:a.revision<b.revision;});return Result<std::vector<SnapshotMetadata>>::Success(std::move(items));
 }
 Result<void> Prune(){
  if(retention_.maximum_snapshots==0)return Result<void>::Success();auto listed=List();if(!listed)return Result<void>::Failure(listed.Failure());auto& items=listed.Value();if(items.size()<=retention_.maximum_snapshots)return Result<void>::Success();
  const auto removeCount=items.size()-retention_.maximum_snapshots;for(std::size_t i=0;i<removeCount;++i){std::error_code ec;std::filesystem::remove(FileFor(items[i].id),ec);if(ec)return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Snapshot retention cleanup failed: "+ec.message(),items[i].id));}return Result<void>::Success();
 }
 const std::filesystem::path& Root()const noexcept{return root_;}
};
}