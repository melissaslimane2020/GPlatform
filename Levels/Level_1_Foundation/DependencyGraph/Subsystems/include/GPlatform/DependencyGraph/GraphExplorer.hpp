#pragma once
#include "Explanation.hpp"
#include "GraphAudit.hpp"
#include "GraphAnalyzer.hpp"
#include <optional>
namespace GPlatform::DependencyGraph {
struct GraphExplorerFilter {
 std::string query,kind,source_system,context_key;
 std::optional<EdgeType> edge_type;
 AnalysisOptions options{};
 std::size_t offset{},page_size{100};
};
struct GraphExplorerPage {
 std::string snapshot_id;
 std::uint64_t revision{};
 std::size_t total_nodes{},total_edges{};
 std::vector<std::string> node_ids,edge_ids;
 std::optional<std::size_t> next_offset;
};
struct GraphNodeDetails {
 Node node;
 std::vector<std::string> incoming_edge_ids,outgoing_edge_ids;
};

struct GraphConflict {
 std::string left_id,right_id,relation_id,reason;
};
class GraphExplorerQuery final {
 static bool Matches(const Node& node,const GraphExplorerFilter& filter){
  if(!filter.kind.empty()&&node.kind!=filter.kind)return false;
  if(!filter.source_system.empty()&&node.source.system!=filter.source_system)return false;
  if(filter.query.empty())return true;
  if(node.id.find(filter.query)!=std::string::npos||node.kind.find(filter.query)!=std::string::npos||node.label.find(filter.query)!=std::string::npos)return true;
  for(const auto&[key,value]:node.properties)if(key.find(filter.query)!=std::string::npos||value.find(filter.query)!=std::string::npos)return true;
  return false;
 }
public:
 static Result<GraphExplorerPage> Search(const Snapshot& snapshot,const GraphExplorerFilter& filter={}){
  if(filter.page_size==0||filter.page_size>1000)return Result<GraphExplorerPage>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Explorer page_size must be between 1 and 1000"));
  if(filter.options.max_visited_nodes==0||filter.options.max_results==0||filter.options.timeout.count()<=0)return Result<GraphExplorerPage>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Explorer resource limits must be positive"));
  const auto deadline=std::chrono::steady_clock::now()+filter.options.timeout;std::size_t visited=0;if(filter.options.cancellation.IsCancellationRequested())return Result<GraphExplorerPage>::Failure(detail::MakeError(ErrorCode::Cancelled,"Graph explorer query was cancelled"));
  const auto check=[&]()->std::optional<Error>{if(filter.options.cancellation.IsCancellationRequested())return detail::MakeError(ErrorCode::Cancelled,"Graph explorer query was cancelled");if(std::chrono::steady_clock::now()>=deadline)return detail::MakeError(ErrorCode::Timeout,"Graph explorer query exceeded its time budget");if(visited>filter.options.max_visited_nodes)return detail::MakeError(ErrorCode::ResourceLimitExceeded,"Graph explorer scan limit exceeded");return std::nullopt;};
  std::vector<std::string> nodes,edges;
  for(const auto&[id,node]:snapshot.Nodes()){++visited;if(auto error=check())return Result<GraphExplorerPage>::Failure(*error);if(Matches(node,filter)){nodes.push_back(id);if(nodes.size()+edges.size()>filter.options.max_results)return Result<GraphExplorerPage>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Graph explorer result limit exceeded"));}}
  const std::vector<std::string>* candidateIds=nullptr;
  if(!filter.context_key.empty())candidateIds=&snapshot.EdgeIdsByContext(filter.context_key);
  else if(!filter.source_system.empty())candidateIds=&snapshot.EdgeIdsBySource(filter.source_system);
  else if(filter.edge_type)candidateIds=&snapshot.EdgeIdsByType(*filter.edge_type);
  if(candidateIds&&candidateIds->size()>filter.options.max_visited_nodes-visited)return Result<GraphExplorerPage>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Graph explorer edge scan limit exceeded"));
  const auto inspect=[&](const Edge& edge)->std::optional<Error>{
   ++visited;if(auto error=check())return error;
   if(filter.edge_type&&edge.type!=*filter.edge_type)return std::nullopt;
   if(!filter.source_system.empty()&&edge.source.system!=filter.source_system)return std::nullopt;
   if(!filter.query.empty()&&edge.id.find(filter.query)==std::string::npos&&edge.from.find(filter.query)==std::string::npos&&edge.to.find(filter.query)==std::string::npos&&edge.reason.find(filter.query)==std::string::npos)return std::nullopt;
   edges.push_back(edge.id);if(nodes.size()+edges.size()>filter.options.max_results)return detail::MakeError(ErrorCode::ResourceLimitExceeded,"Graph explorer result limit exceeded");
   return std::nullopt;
  };
  if(candidateIds){for(const auto& id:*candidateIds){const auto* edge=snapshot.FindEdge(id);if(edge)if(auto error=inspect(*edge))return Result<GraphExplorerPage>::Failure(*error);}}
  else for(const auto&[_,edge]:snapshot.Edges())if(auto error=inspect(edge))return Result<GraphExplorerPage>::Failure(*error);
  GraphExplorerPage page;page.snapshot_id=snapshot.Id();page.revision=snapshot.Revision();page.total_nodes=nodes.size();page.total_edges=edges.size();
  const auto maximum=(std::max)(nodes.size(),edges.size());const auto end=filter.offset>=maximum?maximum:filter.offset+(std::min)(filter.page_size,maximum-filter.offset);
  const auto nodeEnd=(std::min)(end,nodes.size()),edgeEnd=(std::min)(end,edges.size());
  if(filter.offset<nodes.size())page.node_ids.assign(nodes.begin()+static_cast<std::ptrdiff_t>(filter.offset),nodes.begin()+static_cast<std::ptrdiff_t>(nodeEnd));
  if(filter.offset<edges.size())page.edge_ids.assign(edges.begin()+static_cast<std::ptrdiff_t>(filter.offset),edges.begin()+static_cast<std::ptrdiff_t>(edgeEnd));
  if(end<(std::max)(nodes.size(),edges.size()))page.next_offset=end;
  return Result<GraphExplorerPage>::Success(std::move(page));
 }
 static Result<GraphNodeDetails> Details(const Snapshot& snapshot,const std::string& id,const AnalysisOptions& options={}){
  if(options.max_visited_nodes==0||options.max_results==0||options.timeout.count()<=0)return Result<GraphNodeDetails>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Detail query limits must be positive"));
  if(options.cancellation.IsCancellationRequested())return Result<GraphNodeDetails>::Failure(detail::MakeError(ErrorCode::Cancelled,"Detail query was cancelled"));
  const auto* node=snapshot.FindNode(id);if(!node)return Result<GraphNodeDetails>::Failure(detail::MakeError(ErrorCode::NotFound,"Explorer node not found",id));
  const auto& incoming=snapshot.IncomingIds(id);const auto& outgoing=snapshot.OutgoingIds(id);if(incoming.size()+outgoing.size()>options.max_visited_nodes||incoming.size()+outgoing.size()>options.max_results)return Result<GraphNodeDetails>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Node detail relationship limit exceeded",id));
  const auto deadline=std::chrono::steady_clock::now()+options.timeout;GraphNodeDetails details;details.node=*node;
  for(const auto& edgeId:incoming){if(options.cancellation.IsCancellationRequested())return Result<GraphNodeDetails>::Failure(detail::MakeError(ErrorCode::Cancelled,"Detail query was cancelled",id));if(std::chrono::steady_clock::now()>=deadline)return Result<GraphNodeDetails>::Failure(detail::MakeError(ErrorCode::Timeout,"Detail query exceeded its time budget",id));details.incoming_edge_ids.push_back(edgeId);}
  for(const auto& edgeId:outgoing){if(options.cancellation.IsCancellationRequested())return Result<GraphNodeDetails>::Failure(detail::MakeError(ErrorCode::Cancelled,"Detail query was cancelled",id));if(std::chrono::steady_clock::now()>=deadline)return Result<GraphNodeDetails>::Failure(detail::MakeError(ErrorCode::Timeout,"Detail query exceeded its time budget",id));details.outgoing_edge_ids.push_back(edgeId);}
  return Result<GraphNodeDetails>::Success(std::move(details));
 }
 static Result<ImpactReport> Impact(const Snapshot& snapshot,const std::string& id,const std::set<EdgeType>& types={},const AnalysisOptions& options={}){
  if(options.cancellation.IsCancellationRequested())return Result<ImpactReport>::Failure(detail::MakeError(ErrorCode::Cancelled,"Impact analysis was cancelled",id));
  if(options.timeout.count()<=0)return Result<ImpactReport>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Impact time budget must be positive",id));
  const auto deadline=std::chrono::steady_clock::now()+options.timeout;std::size_t visited=0;
  if(!snapshot.FindNode(id))return Result<ImpactReport>::Failure(detail::MakeError(ErrorCode::NotFound,"Impact subject not found",id));
  auto ancestors=BoundedGraphAnalyzer::Ancestors(snapshot,id,types,options);if(!ancestors)return Result<ImpactReport>::Failure(ancestors.Failure());
  ImpactReport report;report.subject=id;for(const auto& edgeId:snapshot.IncomingIds(id)){if(options.cancellation.IsCancellationRequested())return Result<ImpactReport>::Failure(detail::MakeError(ErrorCode::Cancelled,"Impact analysis was cancelled",id));if(std::chrono::steady_clock::now()>=deadline)return Result<ImpactReport>::Failure(detail::MakeError(ErrorCode::Timeout,"Impact analysis exceeded its time budget",id));if(++visited>options.max_visited_nodes)return Result<ImpactReport>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Impact scan limit exceeded",id));const auto* edge=snapshot.FindEdge(edgeId);if(edge&&(types.empty()||types.contains(edge->type)))report.directly_related.push_back(edge->from);if(report.directly_related.size()>options.max_results)return Result<ImpactReport>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Impact direct-result limit exceeded",id));}
  report.transitively_affected=ancestors.Value();return Result<ImpactReport>::Success(std::move(report));
 }
 static Result<GraphDifference> Compare(const Snapshot& before,const Snapshot& after,const AnalysisOptions& options={}){
  if(options.max_visited_nodes==0||options.timeout.count()<=0)return Result<GraphDifference>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Snapshot comparison limits must be positive"));
  if(options.cancellation.IsCancellationRequested())return Result<GraphDifference>::Failure(detail::MakeError(ErrorCode::Cancelled,"Snapshot comparison was cancelled"));
  const auto total=before.Nodes().size()+before.Edges().size()+after.Nodes().size()+after.Edges().size();if(total>options.max_visited_nodes)return Result<GraphDifference>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Snapshot comparison scan limit exceeded"));
  const auto deadline=std::chrono::steady_clock::now()+options.timeout;auto diff=GraphAnalyzer::Compare(before,after);
  if(options.cancellation.IsCancellationRequested())return Result<GraphDifference>::Failure(detail::MakeError(ErrorCode::Cancelled,"Snapshot comparison was cancelled"));
  if(std::chrono::steady_clock::now()>=deadline)return Result<GraphDifference>::Failure(detail::MakeError(ErrorCode::Timeout,"Snapshot comparison exceeded its time budget"));
  return Result<GraphDifference>::Success(std::move(diff));
 }
 static Result<std::vector<DependencyPath>> Paths(const Snapshot& snapshot,const std::string& from,const std::string& to,const AnalysisOptions& options={},std::size_t limit=64,const std::set<EdgeType>& types={}){return BoundedGraphAnalyzer::Paths(snapshot,from,to,types,limit,options);}
 static Result<std::vector<GraphConflict>> Conflicts(const Snapshot& snapshot,const AnalysisOptions& options={}){
  if(options.max_visited_nodes==0||options.max_results==0||options.timeout.count()<=0)return Result<std::vector<GraphConflict>>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Conflict query limits must be positive"));
  if(options.cancellation.IsCancellationRequested())return Result<std::vector<GraphConflict>>::Failure(detail::MakeError(ErrorCode::Cancelled,"Conflict query was cancelled"));
  const auto deadline=std::chrono::steady_clock::now()+options.timeout;std::size_t visited=0;std::vector<GraphConflict> conflicts;
  const auto check=[&]()->std::optional<Error>{if(options.cancellation.IsCancellationRequested())return detail::MakeError(ErrorCode::Cancelled,"Conflict query was cancelled");if(std::chrono::steady_clock::now()>=deadline)return detail::MakeError(ErrorCode::Timeout,"Conflict query exceeded its time budget");if(visited>options.max_visited_nodes)return detail::MakeError(ErrorCode::ResourceLimitExceeded,"Conflict query scan limit exceeded");return std::nullopt;};
  for(const auto&[id,edge]:snapshot.Edges()){++visited;if(auto error=check())return Result<std::vector<GraphConflict>>::Failure(*error);if(edge.type==EdgeType::ConflictsWith){conflicts.push_back({edge.from,edge.to,id,edge.reason});if(conflicts.size()>options.max_results)return Result<std::vector<GraphConflict>>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Conflict result limit exceeded"));}}
  for(const auto&[id,node]:snapshot.Nodes()){++visited;if(auto error=check())return Result<std::vector<GraphConflict>>::Failure(*error);for(const auto& constraint:node.constraints)if(constraint.type==ConstraintType::ConflictsWithNode&&!constraint.target_node.empty()){conflicts.push_back({id,constraint.target_node,constraint.id,constraint.explanation});if(conflicts.size()>options.max_results)return Result<std::vector<GraphConflict>>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Conflict result limit exceeded"));}}
  return Result<std::vector<GraphConflict>>::Success(std::move(conflicts));
 }
 static Result<std::vector<Diagnostic>> Diagnostics(const Snapshot& snapshot,const GraphAuditTrail* audit=nullptr,const AnalysisOptions& options={}){
  if(options.max_visited_nodes==0||options.max_results==0||options.timeout.count()<=0)return Result<std::vector<Diagnostic>>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Diagnostic query limits must be positive"));
  if(options.cancellation.IsCancellationRequested())return Result<std::vector<Diagnostic>>::Failure(detail::MakeError(ErrorCode::Cancelled,"Diagnostic query was cancelled"));
  const auto deadline=std::chrono::steady_clock::now()+options.timeout;std::size_t visited=0;std::vector<Diagnostic> diagnostics;
  const auto add=[&](const std::string& code,const std::string& subject,const SourceReference& source,const std::string& message){
   Diagnostic d;d.code=code;d.id=Diagnostic::StableId(code,subject);d.severity=source.trust==SourceTrust::Revoked?DiagnosticSeverity::Critical:DiagnosticSeverity::Warning;d.message=message;d.subject_id=subject;d.source=source;d.evidence_ids.push_back(subject);d.recommended_action="Verify the source record and its provenance before approval or export.";diagnostics.push_back(std::move(d));
  };
  const auto check=[&]()->std::optional<Error>{if(options.cancellation.IsCancellationRequested())return detail::MakeError(ErrorCode::Cancelled,"Diagnostic query was cancelled");if(std::chrono::steady_clock::now()>=deadline)return detail::MakeError(ErrorCode::Timeout,"Diagnostic query exceeded its time budget");if(visited>options.max_visited_nodes)return detail::MakeError(ErrorCode::ResourceLimitExceeded,"Diagnostic query scan limit exceeded");return std::nullopt;};
  for(const auto&[id,node]:snapshot.Nodes()){++visited;if(auto error=check())return Result<std::vector<Diagnostic>>::Failure(*error);if(node.source.trust==SourceTrust::Unverified)add("source.unverified",id,node.source,"Node source has not been independently verified.");if(node.source.status==SourceStatus::Stale)add("source.stale",id,node.source,"Node source is marked stale.");if(node.source.trust==SourceTrust::Revoked)add("source.revoked",id,node.source,"Node source has been revoked.");}
  for(const auto&[id,edge]:snapshot.Edges()){++visited;if(auto error=check())return Result<std::vector<Diagnostic>>::Failure(*error);if(edge.source.trust==SourceTrust::Unverified)add("source.unverified",id,edge.source,"Relationship source has not been independently verified.");if(edge.source.status==SourceStatus::Stale)add("source.stale",id,edge.source,"Relationship source is marked stale.");if(edge.source.trust==SourceTrust::Revoked)add("source.revoked",id,edge.source,"Relationship source has been revoked.");}
  if(diagnostics.size()>options.max_results)return Result<std::vector<Diagnostic>>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Diagnostic result limit exceeded"));
  if(audit&&!audit->Verify()){Diagnostic d;d.code="audit.chain.invalid";d.id=Diagnostic::StableId(d.code,snapshot.Id());d.severity=DiagnosticSeverity::Critical;d.message="The graph audit chain failed its integrity check.";d.subject_id=snapshot.Id();d.recommended_action="Stop approval/export and investigate the audit trail.";diagnostics.push_back(std::move(d));}
  if(diagnostics.size()>options.max_results)return Result<std::vector<Diagnostic>>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Diagnostic result limit exceeded"));
  return Result<std::vector<Diagnostic>>::Success(std::move(diagnostics));
 }
 static Explanation Explain(const Error& error){return DependencyGraph::Explain(error);}
};
}