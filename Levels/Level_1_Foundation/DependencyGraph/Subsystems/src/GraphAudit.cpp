#include "GPlatform/DependencyGraph/GraphAudit.hpp"
#include <sstream>
namespace GPlatform::DependencyGraph {
namespace {
std::string ChainHash(const GraphAuditEntry& entry){
 std::string payload=std::to_string(entry.sequence)+"|"+entry.actor+"|"+entry.action+"|"+entry.snapshot_id+"|"+entry.previous_snapshot_id+"|"+std::to_string(entry.revision)+"|"+(entry.approved?"1":"0")+"|"+entry.previous_hash;
 const auto append=[&](const std::vector<std::string>& values){for(const auto& value:values)payload+="|"+value;};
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
}
