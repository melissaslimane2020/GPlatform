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
 static std::string Key(const std::string& system,const std::string& record){return std::to_string(system.size())+":"+system+std::to_string(record.size())+":"+record;}
public:
 static Result<IngestionReport> Ingest(SnapshotStore& store,const IngestionBatch& batch){
  auto tx=store.BeginTransaction();IngestionReport report;std::map<std::string,std::vector<std::string>> index;std::set<std::string> knownNodes;
  if(batch.context){auto contextResult=tx.SetContext(*batch.context);if(!contextResult)return Result<IngestionReport>::Failure(contextResult.Failure());}
  const auto baseSnapshot=store.Current();for(const auto&[id,node]:baseSnapshot->Nodes()){const auto active=node.properties.find("ingestion.active");if(active==node.properties.end()||active->second!="false")if(!batch.replace_node_sources.contains(node.source.system))knownNodes.insert(id);if(batch.replace_node_sources.contains(node.source.system)){auto stale=node;stale.properties["ingestion.active"]="false";auto updated=tx.UpdateNode(std::move(stale));if(!updated)return Result<IngestionReport>::Failure(updated.Failure());}}
  if(!batch.replace_edge_sources.empty())for(const auto&[id,edge]:baseSnapshot->Edges())if(batch.replace_edge_sources.contains(edge.source.system)){auto removed=tx.RemoveEdge(id);if(!removed)return Result<IngestionReport>::Failure(removed.Failure());}
  std::set<std::string> incomingNodeIds;for(const auto& node:batch.nodes)incomingNodeIds.insert(node.id);
  for(const auto&[id,node]:baseSnapshot->Nodes()){const auto active=node.properties.find("ingestion.active");if(!incomingNodeIds.contains(id)&&!batch.replace_node_sources.contains(node.source.system)&&(active==node.properties.end()||active->second!="false")&&!node.source.Empty()&&node.source.CompleteIdentity())index[Key(node.source.system,node.source.record_id)].push_back(id);}
  std::set<std::string> processedNodeIds;for(auto node:batch.nodes){
   if(!processedNodeIds.insert(node.id).second)return Result<IngestionReport>::Failure(detail::MakeError(ErrorCode::AlreadyExists,"Ingestion batch contains duplicate node identity",node.id));
   if(!detail::ValidId(node.id)||node.kind.empty()||!detail::ValidSource(node.source)||(!node.source.Empty()&&!node.source.CompleteIdentity()))
    return Result<IngestionReport>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Ingestion node identity or provenance is invalid",node.id));
   knownNodes.insert(node.id);if(batch.replace_node_sources.contains(node.source.system))node.properties["ingestion.active"]="true";const auto key=Key(node.source.system,node.source.record_id);
   auto& ids=index[key];if(std::find(ids.begin(),ids.end(),node.id)==ids.end())ids.push_back(node.id);
   if(baseSnapshot->FindNode(node.id)){auto updated=tx.UpdateNode(node);if(!updated)return Result<IngestionReport>::Failure(updated.Failure());}
   else {auto added=tx.AddNode(node);if(!added)return Result<IngestionReport>::Failure(added.Failure());}
   ++report.accepted_nodes;
  }
  for(auto& item:batch.edges){
   auto resolve=[&](const std::string& direct,const ExternalReference& ref)->std::pair<ReferenceResolutionState,std::vector<std::string>>{
    if(!direct.empty())return knownNodes.contains(direct)?std::make_pair(ReferenceResolutionState::Resolved,std::vector<std::string>{direct}):std::make_pair(ReferenceResolutionState::Unresolved,std::vector<std::string>{});
    if(ref.system.empty()||ref.record_id.empty())return {ReferenceResolutionState::Invalid,{}};
    auto found=index.find(Key(ref.system,ref.record_id));if(found==index.end()||found->second.empty())return {ReferenceResolutionState::Unresolved,{}};
    auto ids=found->second;std::sort(ids.begin(),ids.end());ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
    return ids.size()==1?std::make_pair(ReferenceResolutionState::Resolved,ids):std::make_pair(ReferenceResolutionState::Ambiguous,ids);
   };
   auto from=resolve(item.from_node,item.from),to=resolve(item.to_node,item.to);
   if(from.first!=ReferenceResolutionState::Resolved||to.first!=ReferenceResolutionState::Resolved){
    const auto state=from.first!=ReferenceResolutionState::Resolved?from.first:to.first;
    IngestionIssue issue;issue.state=state;issue.edge_id=item.edge.id;issue.message="External edge endpoint could not be resolved to exactly one graph node.";
    const bool failedFrom=from.first!=ReferenceResolutionState::Resolved;const auto& failed=failedFrom?item.from:item.to;const auto& direct=failedFrom?item.from_node:item.to_node;issue.system=direct.empty()?failed.system:"graph-node-id";issue.record_id=direct.empty()?failed.record_id:direct;
    issue.candidates=from.first!=ReferenceResolutionState::Resolved?from.second:to.second;report.issues.push_back(std::move(issue));
    if(state==ReferenceResolutionState::Unresolved)++report.unresolved_edges;else if(state==ReferenceResolutionState::Ambiguous)++report.ambiguous_edges;else ++report.invalid_references;
    continue;
   }
   item.edge.from=from.second.front();item.edge.to=to.second.front();
   const auto edgeId=item.edge.id;const bool sourceWasReplaced=batch.replace_edge_sources.contains(item.edge.source.system);auto updated=(!sourceWasReplaced&&baseSnapshot->FindEdge(edgeId))?tx.UpdateEdge(std::move(item.edge)):tx.AddEdge(std::move(item.edge));if(!updated)return Result<IngestionReport>::Failure(updated.Failure());++report.accepted_edges;
  }
  auto committed=tx.Commit();if(!committed)return Result<IngestionReport>::Failure(committed.Failure());report.snapshot=committed.Value();return Result<IngestionReport>::Success(std::move(report));
 }
};
}