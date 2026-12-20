#pragma once
#include "Graph.hpp"
#include "SourceTrust.hpp"
#include <cstdint>
#include <iosfwd>
#include <mutex>
#include <string>
#include <vector>
namespace GPlatform::DependencyGraph {
// The FNV-1a chain checksum detects accidental corruption; it is not a cryptographic signature.
struct GraphAuditEntry {
 std::uint64_t sequence{};
 std::string actor,action,snapshot_id,previous_snapshot_id;
 std::uint64_t revision{};
 bool approved{};
 std::vector<std::string> source_systems,changed_node_ids,removed_node_ids,changed_edge_ids,removed_edge_ids;
 std::string previous_hash,chain_hash;
};
class GraphAuditTrail final {
 mutable std::mutex mutex_;
 std::vector<GraphAuditEntry> entries_;
 friend void RecordGraphAudit(const std::shared_ptr<GraphAuditTrail>&,const GraphEvent&,const std::string&,bool);
 void Append(const GraphEvent&,const std::string&,bool);
public:
 std::vector<GraphAuditEntry> Entries()const;
 bool Verify()const;
 GPlatform::DependencyGraph::Result<void> Save(std::ostream& output)const;
 static GPlatform::DependencyGraph::Result<std::shared_ptr<GraphAuditTrail>> Load(std::istream& input);
};
std::shared_ptr<GraphAuditTrail> CreateGraphAuditTrail();
void RecordGraphAudit(const std::shared_ptr<GraphAuditTrail>& trail,const GraphEvent& event,const std::string& actor,bool approved);
}