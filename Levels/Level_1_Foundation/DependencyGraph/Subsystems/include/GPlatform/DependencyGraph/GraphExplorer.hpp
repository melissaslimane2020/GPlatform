#pragma once
#include "Explanation.hpp"
#include "GraphAnalyzer.hpp"
#include <optional>
namespace GPlatform::DependencyGraph {
struct GraphExplorerFilter {
 std::string query,kind,source_system,context_key;
 std::optional<EdgeType> edge_type;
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
class GraphExplorerQuery final {
 static bool Matches(const Node& node,const GraphExplorerFilter& filter){
  if(!filter.kind.empty()&&node.kind!=filter.kind)return false;
  if(filter.query.empty())return true;
  if(node.id.find(filter.query)!=std::string::npos||node.kind.find(filter.query)!=std::string::npos||node.label.find(filter.query)!=std::string::npos)return true;
  for(const auto&[key,value]:node.properties)if(key.find(filter.query)!=std::string::npos||value.find(filter.query)!=std::string::npos)return true;
  return false;
 }
public:
 static Result<GraphExplorerPage> Search(const Snapshot& snapshot,const GraphExplorerFilter& filter={}){
  if(filter.page_size==0||filter.page_size>1000)return Result<GraphExplorerPage>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Explorer page_size must be between 1 and 1000"));
  std::vector<std::string> nodes,edges;
  for(const auto&[id,node]:snapshot.Nodes())if(Matches(node,filter))nodes.push_back(id);
  std::vector<const Edge*> candidates;
  if(!filter.source_system.empty())candidates=snapshot.EdgesBySource(filter.source_system);
  else if(filter.edge_type)candidates=snapshot.OutgoingByType(*filter.edge_type);
  else if(!filter.context_key.empty())candidates=snapshot.EdgesByContext(filter.context_key);
  else for(const auto&[_,edge]:snapshot.Edges())candidates.push_back(&edge);
  for(const auto* edge:candidates){
   if(filter.edge_type&&edge->type!=*filter.edge_type)continue;
   if(!filter.source_system.empty()&&edge->source.system!=filter.source_system)continue;
   if(!filter.context_key.empty()){
    const auto& key=filter.context_key;
    const bool match=std::find(snapshot.EdgesByContext(key).begin(),snapshot.EdgesByContext(key).end(),edge)!=snapshot.EdgesByContext(key).end();
    if(!match)continue;
   }
   if(!filter.query.empty()&&edge->id.find(filter.query)==std::string::npos&&edge->from.find(filter.query)==std::string::npos&&edge->to.find(filter.query)==std::string::npos&&edge->reason.find(filter.query)==std::string::npos)continue;
   edges.push_back(edge->id);
  }
  GraphExplorerPage page;page.snapshot_id=snapshot.Id();page.revision=snapshot.Revision();page.total_nodes=nodes.size();page.total_edges=edges.size();
  const auto end=(std::min)(filter.offset+filter.page_size,(std::max)(nodes.size(),edges.size()));
  const auto nodeEnd=(std::min)(end,nodes.size()),edgeEnd=(std::min)(end,edges.size());
  if(filter.offset<nodes.size())page.node_ids.assign(nodes.begin()+static_cast<std::ptrdiff_t>(filter.offset),nodes.begin()+static_cast<std::ptrdiff_t>(nodeEnd));
  if(filter.offset<edges.size())page.edge_ids.assign(edges.begin()+static_cast<std::ptrdiff_t>(filter.offset),edges.begin()+static_cast<std::ptrdiff_t>(edgeEnd));
  if(end<(std::max)(nodes.size(),edges.size()))page.next_offset=end;
  return Result<GraphExplorerPage>::Success(std::move(page));
 }
 static Result<GraphNodeDetails> Details(const Snapshot& snapshot,const std::string& id){
  const auto* node=snapshot.FindNode(id);if(!node)return Result<GraphNodeDetails>::Failure(detail::MakeError(ErrorCode::NotFound,"Explorer node not found",id));
  GraphNodeDetails details;details.node=*node;for(const auto* edge:snapshot.Incoming(id))details.incoming_edge_ids.push_back(edge->id);for(const auto* edge:snapshot.Outgoing(id))details.outgoing_edge_ids.push_back(edge->id);
  return Result<GraphNodeDetails>::Success(std::move(details));
 }
 static Result<ImpactReport> Impact(const Snapshot& snapshot,const std::string& id,const std::set<EdgeType>& types={}){return GraphAnalyzer::AnalyzeImpact(snapshot,id,types);}
 static GraphDifference Compare(const Snapshot& before,const Snapshot& after){return GraphAnalyzer::Compare(before,after);}
 static Explanation Explain(const Error& error){return DependencyGraph::Explain(error);}
};
}