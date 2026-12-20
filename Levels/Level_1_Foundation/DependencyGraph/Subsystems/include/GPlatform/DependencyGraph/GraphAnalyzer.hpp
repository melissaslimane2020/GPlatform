#pragma once
#include "Graph.hpp"
#include "AnalysisOptions.hpp"
#include <algorithm>
#include <queue>
#include <set>
#include <string>
#include <vector>

namespace GPlatform::DependencyGraph {
struct DependencyPath { std::vector<std::string> nodes; std::vector<std::string> edges; std::vector<std::string> reasons; };
struct GraphDifference {
 std::vector<std::string> added_nodes, removed_nodes, changed_nodes;
 std::vector<std::string> added_edges, removed_edges, changed_edges;
 bool context_changed{false};
 bool Empty() const noexcept { return !context_changed&&added_nodes.empty()&&removed_nodes.empty()&&changed_nodes.empty()&&added_edges.empty()&&removed_edges.empty()&&changed_edges.empty(); }
};
struct ImpactReport {
 std::string subject;
 std::vector<std::string> directly_related, transitively_affected;
 std::vector<DependencyPath> evidence_paths;
};
class GraphAnalyzer final {
 static bool Includes(const std::set<EdgeType>& types, EdgeType t) { return types.empty() || types.contains(t); }
 static std::vector<const Edge*> OrderedEdges(const Snapshot& s,const std::string& id,bool outgoing,const std::set<EdgeType>& types) {
  auto all=outgoing?s.Outgoing(id):s.Incoming(id);
  std::erase_if(all,[&](const Edge* e){return !Includes(types,e->type);});
  std::sort(all.begin(),all.end(),[](auto a,auto b){return a->id<b->id;}); return all;
 }
 static bool SameConstraints(const std::vector<Constraint>& a,const std::vector<Constraint>& b){
  if(a.size()!=b.size())return false;std::vector<const Constraint*> left,right;for(const auto& x:a)left.push_back(&x);for(const auto& x:b)right.push_back(&x);
  auto byId=[](const auto* x,const auto* y){return x->id<y->id;};std::sort(left.begin(),left.end(),byId);std::sort(right.begin(),right.end(),byId);
  for(std::size_t i=0;i<left.size();++i){const auto& x=*left[i];const auto& y=*right[i];if(x.id!=y.id||x.type!=y.type||x.expected!=y.expected||x.target_node!=y.target_node||x.explanation!=y.explanation||x.property_key!=y.property_key||x.scope.project!=y.scope.project||x.scope.platform!=y.scope.platform||x.scope.architecture!=y.scope.architecture||x.scope.build_configuration!=y.scope.build_configuration||x.scope.runtime_environment!=y.scope.runtime_environment||x.scope.features!=y.scope.features)return false;}return true;
 }
public:
 static Result<std::vector<std::string>> Ancestors(const Snapshot& s,const std::string& id,const std::set<EdgeType>& types={}) {
  if(!s.FindNode(id)) return Result<std::vector<std::string>>::Failure(detail::MakeError(ErrorCode::NotFound,"Node not found",id));
  std::set<std::string> seen; std::queue<std::string> q;
  for(auto e:OrderedEdges(s,id,false,types)) if(seen.insert(e->from).second) q.push(e->from);
  while(!q.empty()){auto n=q.front();q.pop();for(auto e:OrderedEdges(s,n,false,types))if(seen.insert(e->from).second)q.push(e->from);}
  return Result<std::vector<std::string>>::Success(std::vector<std::string>(seen.begin(),seen.end()));
 }
 static Result<std::vector<std::string>> Descendants(const Snapshot& s,const std::string& id,const std::set<EdgeType>& types={}) {
  if(!s.FindNode(id)) return Result<std::vector<std::string>>::Failure(detail::MakeError(ErrorCode::NotFound,"Node not found",id));
  std::set<std::string> seen; std::queue<std::string> q;
  for(auto e:OrderedEdges(s,id,true,types)) if(seen.insert(e->to).second) q.push(e->to);
  while(!q.empty()){auto n=q.front();q.pop();for(auto e:OrderedEdges(s,n,true,types))if(seen.insert(e->to).second)q.push(e->to);}
  return Result<std::vector<std::string>>::Success(std::vector<std::string>(seen.begin(),seen.end()));
 }
 static Result<std::vector<DependencyPath>> Paths(const Snapshot& s,const std::string& from,const std::string& to,const std::set<EdgeType>& types={},std::size_t limit=64) {
  return Paths(s,from,to,types,limit,AnalysisOptions{});
 }
 static Result<std::vector<DependencyPath>> Paths(const Snapshot& s,const std::string& from,const std::string& to,const std::set<EdgeType>& types,std::size_t limit,const AnalysisOptions& options) {
  if(!s.FindNode(from)||!s.FindNode(to))return Result<std::vector<DependencyPath>>::Failure(detail::MakeError(ErrorCode::NotFound,"Path endpoint not found",!s.FindNode(from)?from:to));
  if(limit==0||options.max_results==0||options.max_visited_nodes==0||options.timeout.count()<=0)return Result<std::vector<DependencyPath>>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Path and analysis limits must be positive",from));
  const auto deadline=std::chrono::steady_clock::now()+options.timeout;
  const auto resultLimit=(std::min)(limit,options.max_results);
  struct Frame{std::string node;const std::vector<std::string>* edge_ids{};std::size_t next{};};
  std::vector<DependencyPath> out;DependencyPath current;current.nodes.push_back(from);std::set<std::string> active{from};
  std::vector<Frame> stack;stack.push_back({from,&s.OutgoingIds(from),0});std::size_t scanned=0;
  const auto unwind=[&](){const auto node=stack.back().node;stack.pop_back();active.erase(node);current.nodes.pop_back();if(!current.edges.empty()){current.edges.pop_back();current.reasons.pop_back();}};
  while(!stack.empty()){
   if(options.cancellation.IsCancellationRequested())return Result<std::vector<DependencyPath>>::Failure(detail::MakeError(ErrorCode::Cancelled,"Path analysis was cancelled",from));
   if(std::chrono::steady_clock::now()>=deadline)return Result<std::vector<DependencyPath>>::Failure(detail::MakeError(ErrorCode::Timeout,"Path analysis exceeded its time budget",from));
   auto& frame=stack.back();
   if(frame.node==to){
    if(out.size()>=resultLimit)return Result<std::vector<DependencyPath>>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Path result limit exceeded; result would be incomplete",from));
    out.push_back(current);unwind();continue;
   }
   if(frame.next>=frame.edge_ids->size()){unwind();continue;}
   if(++scanned>options.max_visited_nodes)return Result<std::vector<DependencyPath>>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Path edge-scan limit exceeded",from));
   const auto* edge=s.FindEdge((*frame.edge_ids)[frame.next++]);
   if(!edge||!Includes(types,edge->type)||active.contains(edge->to))continue;
   if(current.edges.size()+1>options.max_depth)return Result<std::vector<DependencyPath>>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Path depth limit exceeded",from));
   current.edges.push_back(edge->id);current.reasons.push_back(edge->reason);current.nodes.push_back(edge->to);active.insert(edge->to);stack.push_back({edge->to,&s.OutgoingIds(edge->to),0});
  }
  return Result<std::vector<DependencyPath>>::Success(std::move(out));
 }
 static Result<std::vector<std::vector<std::string>>> WeakComponents(const Snapshot& s,const std::set<EdgeType>& types={}) {
  std::set<std::string> unseen;for(const auto&[id,_]:s.Nodes())unseen.insert(id);
  std::vector<std::vector<std::string>> groups;
  while(!unseen.empty()){auto seed=*unseen.begin();unseen.erase(seed);std::queue<std::string>q;q.push(seed);std::vector<std::string>g;
   while(!q.empty()){auto n=q.front();q.pop();g.push_back(n);
    for(auto e:s.Outgoing(n))if(Includes(types,e->type)&&unseen.erase(e->to))q.push(e->to);
    for(auto e:s.Incoming(n))if(Includes(types,e->type)&&unseen.erase(e->from))q.push(e->from);
   }std::sort(g.begin(),g.end());groups.push_back(std::move(g));
  }return Result<std::vector<std::vector<std::string>>>::Success(std::move(groups));
 }
 static Result<DependencyPath> FindPath(const Snapshot& s,const std::string& from,const std::string& to,const std::set<EdgeType>& types={},const AnalysisOptions& options={}) {
  if(!s.FindNode(from)||!s.FindNode(to))return Result<DependencyPath>::Failure(detail::MakeError(ErrorCode::NotFound,"Path endpoint not found",!s.FindNode(from)?from:to));
  if(options.max_visited_nodes==0||options.timeout.count()<=0)return Result<DependencyPath>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Path analysis limits must be positive",from));
  DependencyPath result;if(from==to){result.nodes.push_back(from);return Result<DependencyPath>::Success(std::move(result));}
  const auto deadline=std::chrono::steady_clock::now()+options.timeout;
  std::queue<std::string> queue;std::set<std::string> visited{from};std::map<std::string,std::pair<std::string,std::string>> parent;std::map<std::string,std::size_t> depth{{from,0}};queue.push(from);std::size_t scanned=0;
  while(!queue.empty()){
   if(options.cancellation.IsCancellationRequested())return Result<DependencyPath>::Failure(detail::MakeError(ErrorCode::Cancelled,"Path search was cancelled",from));
   if(std::chrono::steady_clock::now()>=deadline)return Result<DependencyPath>::Failure(detail::MakeError(ErrorCode::Timeout,"Path search exceeded its time budget",from));
   const auto node=queue.front();queue.pop();
   for(const auto& edgeId:s.OutgoingIds(node)){
    if(options.cancellation.IsCancellationRequested())return Result<DependencyPath>::Failure(detail::MakeError(ErrorCode::Cancelled,"Path search was cancelled",from));
    if(std::chrono::steady_clock::now()>=deadline)return Result<DependencyPath>::Failure(detail::MakeError(ErrorCode::Timeout,"Path search exceeded its time budget",from));
    if(++scanned>options.max_visited_nodes)return Result<DependencyPath>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Path search edge-scan limit exceeded",from));
    const auto* edge=s.FindEdge(edgeId);if(!edge||!Includes(types,edge->type)||!visited.insert(edge->to).second)continue;
    const auto nextDepth=depth[node]+1;if(nextDepth>options.max_depth)return Result<DependencyPath>::Failure(detail::MakeError(ErrorCode::ResourceLimitExceeded,"Path search depth limit exceeded",from));
    parent.emplace(edge->to,std::make_pair(node,edge->id));depth.emplace(edge->to,nextDepth);
    if(edge->to==to){
     std::vector<std::string> nodes{to},edges;auto current=to;
     while(current!=from){const auto& step=parent.at(current);edges.push_back(step.second);current=step.first;nodes.push_back(current);}
     std::reverse(nodes.begin(),nodes.end());std::reverse(edges.begin(),edges.end());result.nodes=std::move(nodes);result.edges=std::move(edges);
     for(const auto& id:result.edges)result.reasons.push_back(s.FindEdge(id)->reason);
     return Result<DependencyPath>::Success(std::move(result));
    }
    queue.push(edge->to);
   }
  }
  return Result<DependencyPath>::Failure(detail::MakeError(ErrorCode::NotFound,"No path exists between the requested nodes",from,{to}));
 }
 static Result<ImpactReport> AnalyzeImpact(const Snapshot& s,const std::string& id,const std::set<EdgeType>& types={}) {
  auto direct=OrderedEdges(s,id,false,types);auto ancestors=Ancestors(s,id,types);
  if(!ancestors)return Result<ImpactReport>::Failure(ancestors.Failure());
  ImpactReport r;r.subject=id;for(auto e:direct)r.directly_related.push_back(e->from);r.transitively_affected=ancestors.Value();
  for(const auto& consumer:r.transitively_affected){auto p=FindPath(s,consumer,id,types);if(!p)return Result<ImpactReport>::Failure(p.Failure());r.evidence_paths.push_back(std::move(p.Value()));}
  return Result<ImpactReport>::Success(std::move(r));
 }
 static GraphDifference Compare(const Snapshot& a,const Snapshot& b) {
  GraphDifference d;
  const auto& ac=a.GetContext();const auto& bc=b.GetContext();d.context_changed=ac.project!=bc.project||ac.platform!=bc.platform||ac.architecture!=bc.architecture||ac.build_configuration!=bc.build_configuration||ac.runtime_environment!=bc.runtime_environment||ac.features!=bc.features||ac.properties!=bc.properties||ac.capabilities!=bc.capabilities;
  for(const auto&[id,n]:a.Nodes()){auto p=b.FindNode(id);if(!p)d.removed_nodes.push_back(id);else if(n.kind!=p->kind||n.label!=p->label||n.version!=p->version||n.source.system!=p->source.system||n.source.record_id!=p->source.record_id||n.source.revision!=p->source.revision||n.source.fingerprint!=p->source.fingerprint||n.source.captured_at_utc!=p->source.captured_at_utc||n.source.entity_uri!=p->source.entity_uri||n.source.trust!=p->source.trust||n.source.status!=p->source.status||n.properties!=p->properties||!SameConstraints(n.constraints,p->constraints))d.changed_nodes.push_back(id);}
  for(const auto&[id,n]:b.Nodes())if(!a.FindNode(id))d.added_nodes.push_back(id);
  for(const auto&[id,e]:a.Edges()){auto p=b.FindEdge(id);if(!p)d.removed_edges.push_back(id);else if(e.from!=p->from||e.to!=p->to||e.type!=p->type||e.reason!=p->reason||e.source.system!=p->source.system||e.source.record_id!=p->source.record_id||e.source.revision!=p->source.revision||e.source.fingerprint!=p->source.fingerprint||e.source.captured_at_utc!=p->source.captured_at_utc||e.source.entity_uri!=p->source.entity_uri||e.source.trust!=p->source.trust||e.source.status!=p->source.status||e.properties!=p->properties||!SameConstraints(e.constraints,p->constraints))d.changed_edges.push_back(id);}
  for(const auto&[id,e]:b.Edges())if(!a.FindEdge(id))d.added_edges.push_back(id);
  return d;
 }
 static Result<std::vector<std::vector<std::string>>> StronglyConnectedComponents(const Snapshot& s,const std::set<EdgeType>& types={}) {
  std::map<std::string,std::vector<std::string>> adjacency,reverse;
  for(const auto&[id,_]:s.Nodes()){adjacency[id];reverse[id];}
  for(const auto&[_,edge]:s.Edges())if(Includes(types,edge.type)){adjacency[edge.from].push_back(edge.to);reverse[edge.to].push_back(edge.from);}
  for(auto&[_,neighbors]:adjacency)std::sort(neighbors.begin(),neighbors.end());
  for(auto&[_,neighbors]:reverse)std::sort(neighbors.begin(),neighbors.end());
  struct Frame{std::string node;std::size_t next{};};
  std::set<std::string> visited;std::vector<std::string> finish;finish.reserve(s.Nodes().size());
  for(const auto&[root,_]:adjacency){
   if(!visited.insert(root).second)continue;
   std::vector<Frame> stack{{root,0}};
   while(!stack.empty()){
    auto& frame=stack.back();const auto& neighbors=adjacency.at(frame.node);
    if(frame.next<neighbors.size()){
     const auto next=neighbors[frame.next++];if(visited.insert(next).second)stack.push_back({next,0});
    }else{finish.push_back(frame.node);stack.pop_back();}
   }
  }
  std::set<std::string> assigned;std::vector<std::vector<std::string>> groups;groups.reserve(s.Nodes().size());
  for(auto it=finish.rbegin();it!=finish.rend();++it){
   if(!assigned.insert(*it).second)continue;
   std::vector<std::string> group,work{*it};
   while(!work.empty()){
    auto node=std::move(work.back());work.pop_back();group.push_back(node);
    for(const auto& previous:reverse.at(node))if(assigned.insert(previous).second)work.push_back(previous);
   }
   std::sort(group.begin(),group.end());groups.push_back(std::move(group));
  }
  std::sort(groups.begin(),groups.end(),[](const auto&a,const auto&b){return a.front()<b.front();});
  return Result<std::vector<std::vector<std::string>>>::Success(std::move(groups));
 }
 static Result<std::vector<std::string>> TopologicalOrder(const Snapshot& s,const std::set<EdgeType>& types={EdgeType::Requires,EdgeType::OptionalRequires,EdgeType::BuildsOn,EdgeType::LoadsAfter,EdgeType::InitializesAfter}) {
  std::map<std::string,std::size_t> degree;std::map<std::string,std::vector<std::string>> users;
  for(const auto&[id,_]:s.Nodes())degree[id]=0;
  for(const auto&[_,e]:s.Edges())if(Includes(types,e.type)){++degree[e.from];users[e.to].push_back(e.from);}
  for(auto&[_,v]:users)std::sort(v.begin(),v.end());
  std::set<std::string> ready;for(const auto&[id,d]:degree)if(d==0)ready.insert(id);
  std::vector<std::string> order;while(!ready.empty()){auto id=*ready.begin();ready.erase(ready.begin());order.push_back(id);for(const auto& next:users[id])if(--degree[next]==0)ready.insert(next);}
  if(order.size()!=degree.size())return Result<std::vector<std::string>>::Failure(detail::MakeError(ErrorCode::CycleDetected,"Selected edge types contain a directed cycle"));
  return Result<std::vector<std::string>>::Success(std::move(order));
 }
 static std::size_t InDegree(const Snapshot& s,const std::string& id,const std::set<EdgeType>& types={}) {std::size_t n=0;for(auto e:s.Incoming(id))if(Includes(types,e->type))++n;return n;}
 static std::size_t OutDegree(const Snapshot& s,const std::string& id,const std::set<EdgeType>& types={}) {std::size_t n=0;for(auto e:s.Outgoing(id))if(Includes(types,e->type))++n;return n;}
};

class BoundedGraphAnalyzer final {
 using Clock=std::chrono::steady_clock;
 static Error LimitError(ErrorCode code,const std::string& message,const std::string& subject={}){return detail::MakeError(code,message,subject);}
 static std::optional<Error> Check(const AnalysisOptions& options,Clock::time_point deadline,const std::string& subject){
  if(options.cancellation.IsCancellationRequested())return LimitError(ErrorCode::Cancelled,"Graph analysis was cancelled",subject);
  if(Clock::now()>=deadline)return LimitError(ErrorCode::Timeout,"Graph analysis exceeded its time budget",subject);
  return std::nullopt;
 }
public:
 static Result<std::vector<std::string>> Ancestors(const Snapshot& snapshot,const std::string& id,const std::set<EdgeType>& types,const AnalysisOptions& options){
  if(!snapshot.FindNode(id))return Result<std::vector<std::string>>::Failure(detail::MakeError(ErrorCode::NotFound,"Node not found",id));
  if(options.max_results==0||options.max_visited_nodes==0||options.timeout.count()<=0)return Result<std::vector<std::string>>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Analysis limits must be positive",id));
  const auto deadline=Clock::now()+options.timeout;if(auto error=Check(options,deadline,id))return Result<std::vector<std::string>>::Failure(*error);std::set<std::string> seen;std::queue<std::pair<std::string,std::size_t>> queue;std::size_t scanned=0;
  const auto enqueue=[&](const Edge& edge,std::size_t depth)->std::optional<Error>{
   if(!types.empty()&&!types.contains(edge.type))return std::nullopt;if(seen.contains(edge.from))return std::nullopt;
   if(depth>options.max_depth||seen.size()>=options.max_results||scanned+seen.size()>=options.max_visited_nodes)return LimitError(ErrorCode::ResourceLimitExceeded,"Ancestor traversal limit exceeded",id);
   seen.insert(edge.from);queue.push({edge.from,depth});return std::nullopt;
  };
  for(const auto& edgeId:snapshot.IncomingIds(id)){if(++scanned+seen.size()>options.max_visited_nodes)return Result<std::vector<std::string>>::Failure(LimitError(ErrorCode::ResourceLimitExceeded,"Ancestor edge-scan limit exceeded",id));if(auto error=Check(options,deadline,id))return Result<std::vector<std::string>>::Failure(*error);const auto* edge=snapshot.FindEdge(edgeId);if(edge)if(auto error=enqueue(*edge,1))return Result<std::vector<std::string>>::Failure(*error);}
  while(!queue.empty()){
   if(auto error=Check(options,deadline,id))return Result<std::vector<std::string>>::Failure(*error);
   auto [node,depth]=queue.front();queue.pop();
   for(const auto& edgeId:snapshot.IncomingIds(node)){if(++scanned+seen.size()>options.max_visited_nodes)return Result<std::vector<std::string>>::Failure(LimitError(ErrorCode::ResourceLimitExceeded,"Ancestor edge-scan limit exceeded",id));if(auto error=Check(options,deadline,id))return Result<std::vector<std::string>>::Failure(*error);const auto* edge=snapshot.FindEdge(edgeId);if(edge)if(auto error=enqueue(*edge,depth+1))return Result<std::vector<std::string>>::Failure(*error);}
  }
  return Result<std::vector<std::string>>::Success(std::vector<std::string>(seen.begin(),seen.end()));
 }
 static Result<std::vector<std::string>> Descendants(const Snapshot& snapshot,const std::string& id,const std::set<EdgeType>& types,const AnalysisOptions& options){
  if(!snapshot.FindNode(id))return Result<std::vector<std::string>>::Failure(detail::MakeError(ErrorCode::NotFound,"Node not found",id));
  if(options.max_results==0||options.max_visited_nodes==0||options.timeout.count()<=0)return Result<std::vector<std::string>>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Analysis limits must be positive",id));
  const auto deadline=Clock::now()+options.timeout;if(auto error=Check(options,deadline,id))return Result<std::vector<std::string>>::Failure(*error);std::set<std::string> seen;std::queue<std::pair<std::string,std::size_t>> queue;std::size_t scanned=0;
  const auto enqueue=[&](const Edge& edge,std::size_t depth)->std::optional<Error>{
   if(!types.empty()&&!types.contains(edge.type))return std::nullopt;if(seen.contains(edge.to))return std::nullopt;
   if(depth>options.max_depth||seen.size()>=options.max_results||scanned+seen.size()>=options.max_visited_nodes)return LimitError(ErrorCode::ResourceLimitExceeded,"Descendant traversal limit exceeded",id);
   seen.insert(edge.to);queue.push({edge.to,depth});return std::nullopt;
  };
  for(const auto& edgeId:snapshot.OutgoingIds(id)){if(++scanned+seen.size()>options.max_visited_nodes)return Result<std::vector<std::string>>::Failure(LimitError(ErrorCode::ResourceLimitExceeded,"Descendant edge-scan limit exceeded",id));if(auto error=Check(options,deadline,id))return Result<std::vector<std::string>>::Failure(*error);const auto* edge=snapshot.FindEdge(edgeId);if(edge)if(auto error=enqueue(*edge,1))return Result<std::vector<std::string>>::Failure(*error);}
  while(!queue.empty()){
   if(auto error=Check(options,deadline,id))return Result<std::vector<std::string>>::Failure(*error);
   auto [node,depth]=queue.front();queue.pop();
   for(const auto& edgeId:snapshot.OutgoingIds(node)){if(++scanned+seen.size()>options.max_visited_nodes)return Result<std::vector<std::string>>::Failure(LimitError(ErrorCode::ResourceLimitExceeded,"Descendant edge-scan limit exceeded",id));if(auto error=Check(options,deadline,id))return Result<std::vector<std::string>>::Failure(*error);const auto* edge=snapshot.FindEdge(edgeId);if(edge)if(auto error=enqueue(*edge,depth+1))return Result<std::vector<std::string>>::Failure(*error);}
  }
  return Result<std::vector<std::string>>::Success(std::vector<std::string>(seen.begin(),seen.end()));
 }
 static Result<std::vector<DependencyPath>> Paths(const Snapshot& snapshot,const std::string& from,const std::string& to,const std::set<EdgeType>& types,std::size_t limit,const AnalysisOptions& options){
  if(!snapshot.FindNode(from)||!snapshot.FindNode(to))return Result<std::vector<DependencyPath>>::Failure(detail::MakeError(ErrorCode::NotFound,"Path endpoint not found",!snapshot.FindNode(from)?from:to));
  if(limit==0||options.max_results==0||options.max_visited_nodes==0||options.timeout.count()<=0)return Result<std::vector<DependencyPath>>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Path and analysis limits must be positive",from));
  const auto deadline=Clock::now()+options.timeout;
  struct Frame{std::string node;const std::vector<std::string>* edge_ids{};std::size_t next{};};
  std::vector<DependencyPath> paths;DependencyPath current;current.nodes.push_back(from);std::set<std::string> active{from};
  std::vector<Frame> stack;stack.push_back({from,&snapshot.OutgoingIds(from),0});std::size_t visited=0;
  while(!stack.empty()){
   if(auto error=Check(options,deadline,from))return Result<std::vector<DependencyPath>>::Failure(*error);
   auto& frame=stack.back();
   if(frame.node==to){
    if(paths.size()>=limit||paths.size()>=options.max_results)return Result<std::vector<DependencyPath>>::Failure(LimitError(ErrorCode::ResourceLimitExceeded,"Path result limit exceeded",from));
    paths.push_back(current);const auto node=frame.node;stack.pop_back();active.erase(node);current.nodes.pop_back();if(!current.edges.empty()){current.edges.pop_back();current.reasons.pop_back();}continue;
   }
   if(frame.next>=frame.edge_ids->size()){
    const auto node=frame.node;stack.pop_back();active.erase(node);current.nodes.pop_back();if(!current.edges.empty()){current.edges.pop_back();current.reasons.pop_back();}continue;
   }
   if(++visited>options.max_visited_nodes)return Result<std::vector<DependencyPath>>::Failure(LimitError(ErrorCode::ResourceLimitExceeded,"Path edge-scan limit exceeded",from));if(auto error=Check(options,deadline,from))return Result<std::vector<DependencyPath>>::Failure(*error);const auto* edge=snapshot.FindEdge((*frame.edge_ids)[frame.next++]);if(!edge||(!types.empty()&&!types.contains(edge->type))||active.contains(edge->to))continue;
   if(current.edges.size()+1>options.max_depth)return Result<std::vector<DependencyPath>>::Failure(LimitError(ErrorCode::ResourceLimitExceeded,"Path depth limit exceeded",from));
   current.edges.push_back(edge->id);current.reasons.push_back(edge->reason);current.nodes.push_back(edge->to);active.insert(edge->to);stack.push_back({edge->to,&snapshot.OutgoingIds(edge->to),0});
  }
  return Result<std::vector<DependencyPath>>::Success(std::move(paths));
 }

};

}
