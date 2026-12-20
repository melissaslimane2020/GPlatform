#pragma once
#include "Graph.hpp"
#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace GPlatform::DependencyGraph {
enum class ReferenceResolutionState { Resolved, Unresolved, Ambiguous, Invalid };
struct ExternalReference { std::string system, record_id; };
struct IngestionEdge { Edge edge; ExternalReference from, to; std::string from_node, to_node; };
struct IngestionBatch { std::vector<Node> nodes; std::vector<IngestionEdge> edges; std::optional<Context> context; std::set<std::string> replace_edge_sources, replace_node_sources; };
struct IngestionIssue {
 ReferenceResolutionState state{ReferenceResolutionState::Invalid};
 std::string edge_id, system, record_id, message;
 std::vector<std::string> candidates;
};
struct IngestionReport {
 SnapshotPtr snapshot;
 std::size_t accepted_nodes{}, accepted_edges{}, unresolved_edges{}, ambiguous_edges{}, invalid_references{};
 std::vector<IngestionIssue> issues;
};
class GraphIngestion final {
 static std::string Trim(std::string value);
 static void Normalize(Source& source);
 static void Normalize(Constraint& constraint);
 static Result<void> Normalize(Context& context);
 static void Normalize(Node& node);
 static void Normalize(Edge& edge);
 static void Normalize(ExternalReference& reference);
 static std::string Key(const std::string& system,const std::string& record){return std::to_string(system.size())+":"+system+std::to_string(record.size())+":"+record;}
public:
 static Result<IngestionReport> Ingest(SnapshotStore& store,const IngestionBatch& batch);
 static Result<IngestionReport> Ingest(SnapshotStore& store,const IngestionBatch& batch,const GraphPrincipal& principal,const SourceTrustPolicy& policy);
};
}