#include "GPlatform/DependencyGraph/GraphAudit.hpp"
#include <sstream>
#include <iomanip>
#include <limits>
namespace GPlatform::DependencyGraph {
namespace {
std::string ChainHash(const GraphAuditEntry& entry){
 std::string payload;
 const auto field=[&](std::string_view value){payload+=std::to_string(value.size());payload.push_back(':');payload.append(value);};
 const auto number=[&](std::uint64_t value){field(std::to_string(value));};
 const auto append=[&](const std::vector<std::string>& values){number(values.size());for(const auto& value:values)field(value);};
 number(entry.sequence);field(entry.actor);field(entry.action);field(entry.snapshot_id);field(entry.previous_snapshot_id);number(entry.revision);field(entry.approved?"1":"0");field(entry.previous_hash);
 append(entry.source_systems);append(entry.changed_node_ids);append(entry.removed_node_ids);append(entry.changed_edge_ids);append(entry.removed_edge_ids);
 std::uint64_t hash=14695981039346656037ull;for(const unsigned char ch:payload){hash^=ch;hash*=1099511628211ull;}
 constexpr char digits[]="0123456789abcdef";std::string result(16,'0');for(int i=15;i>=0;--i){result[static_cast<std::size_t>(i)]=digits[hash&0xf];hash>>=4;}return result;
}
}
void GraphAuditTrail::Append(const GraphEvent& event,const std::string& actor,bool approved){
 std::lock_guard lock(mutex_);GraphAuditEntry entry;entry.sequence=entries_.size()+1;entry.actor=actor;entry.action=approved?"snapshot.approved":"snapshot.committed";entry.snapshot_id=event.snapshot_id;entry.previous_snapshot_id=event.previous_snapshot_id;entry.revision=event.revision;entry.approved=approved;entry.changed_node_ids=event.changed_node_ids;entry.removed_node_ids=event.removed_node_ids;entry.changed_edge_ids=event.changed_edge_ids;entry.removed_edge_ids=event.removed_edge_ids;
 for(const auto& source:event.sources)if(std::find(entry.source_systems.begin(),entry.source_systems.end(),source.system)==entry.source_systems.end())entry.source_systems.push_back(source.system);
 if(!entries_.empty())entry.previous_hash=entries_.back().chain_hash;entry.chain_hash=ChainHash(entry);entries_.push_back(std::move(entry));
}
std::vector<GraphAuditEntry> GraphAuditTrail::Entries()const{std::lock_guard lock(mutex_);return entries_;}
bool GraphAuditTrail::Verify()const{std::lock_guard lock(mutex_);std::string previous;std::uint64_t sequence=1;for(const auto& entry:entries_){if(entry.sequence!=sequence++||entry.previous_hash!=previous||entry.chain_hash!=ChainHash(entry))return false;previous=entry.chain_hash;}return true;}
std::shared_ptr<GraphAuditTrail> CreateGraphAuditTrail(){return std::make_shared<GraphAuditTrail>();}
void RecordGraphAudit(const std::shared_ptr<GraphAuditTrail>& trail,const GraphEvent& event,const std::string& actor,bool approved){if(trail)trail->Append(event,actor,approved);}

GPlatform::DependencyGraph::Result<void> GraphAuditTrail::Save(std::ostream& output)const{
 const auto entries=Entries();if(!Verify())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Cannot persist an invalid graph audit chain"));
 output<<"GPGAUD01 "<<entries.size()<<"\n";
 const auto writeVector=[&](const std::vector<std::string>& values){output<<values.size();for(const auto& value:values)output<<' '<<std::quoted(value);output<<' ';};
 for(const auto& entry:entries){
  output<<entry.sequence<<' '<<entry.revision<<' '<<entry.approved<<' '<<std::quoted(entry.actor)<<' '<<std::quoted(entry.action)<<' '<<std::quoted(entry.snapshot_id)<<' '<<std::quoted(entry.previous_snapshot_id)<<' '<<std::quoted(entry.previous_hash)<<' '<<std::quoted(entry.chain_hash)<<' ';
  writeVector(entry.source_systems);writeVector(entry.changed_node_ids);writeVector(entry.removed_node_ids);writeVector(entry.changed_edge_ids);writeVector(entry.removed_edge_ids);output<<"\n";
 }
 if(!output)return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Failed to write graph audit stream"));
 return Result<void>::Success();
}
GPlatform::DependencyGraph::Result<std::shared_ptr<GraphAuditTrail>> GraphAuditTrail::Load(std::istream& input){
 std::string magic;std::size_t count{};if(!(input>>magic>>count)||magic!="GPGAUD01"||count>1000000)return Result<std::shared_ptr<GraphAuditTrail>>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Invalid or oversized graph audit stream"));
 auto trail=std::make_shared<GraphAuditTrail>();std::vector<GraphAuditEntry> loaded;loaded.reserve(count);
 const auto readVector=[&](std::vector<std::string>& values)->bool{std::size_t size{};if(!(input>>size)||size>1000000)return false;values.reserve(size);for(std::size_t i=0;i<size;++i){std::string value;if(!(input>>std::quoted(value)))return false;values.push_back(std::move(value));}return true;};
 for(std::size_t i=0;i<count;++i){
  GraphAuditEntry entry;if(!(input>>entry.sequence>>entry.revision>>entry.approved>>std::quoted(entry.actor)>>std::quoted(entry.action)>>std::quoted(entry.snapshot_id)>>std::quoted(entry.previous_snapshot_id)>>std::quoted(entry.previous_hash)>>std::quoted(entry.chain_hash))||
   !readVector(entry.source_systems)||!readVector(entry.changed_node_ids)||!readVector(entry.removed_node_ids)||!readVector(entry.changed_edge_ids)||!readVector(entry.removed_edge_ids))
   return Result<std::shared_ptr<GraphAuditTrail>>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Truncated or malformed graph audit entry",std::to_string(i)));
  loaded.push_back(std::move(entry));
 }
 {std::lock_guard lock(trail->mutex_);trail->entries_=std::move(loaded);}
 if(!trail->Verify())return Result<std::shared_ptr<GraphAuditTrail>>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Graph audit chain integrity verification failed"));
 return Result<std::shared_ptr<GraphAuditTrail>>::Success(std::move(trail));
}

}
