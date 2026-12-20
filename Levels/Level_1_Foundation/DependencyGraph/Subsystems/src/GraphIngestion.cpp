#include "GPlatform/DependencyGraph/GraphIngestion.hpp"
#include <cctype>

namespace GPlatform::DependencyGraph {
std::string GraphIngestion::Trim(std::string value){auto first=std::find_if_not(value.begin(),value.end(),[](unsigned char ch){return std::isspace(ch)!=0;});auto last=std::find_if_not(value.rbegin(),value.rend(),[](unsigned char ch){return std::isspace(ch)!=0;}).base();if(first>=last)return{};return std::string(first,last);}
void GraphIngestion::Normalize(Source& source){source.system=Trim(std::move(source.system));source.record_id=Trim(std::move(source.record_id));source.revision=Trim(std::move(source.revision));source.fingerprint=Trim(std::move(source.fingerprint));source.captured_at_utc=Trim(std::move(source.captured_at_utc));source.entity_uri=Trim(std::move(source.entity_uri));}
void GraphIngestion::Normalize(Constraint& constraint){constraint.id=Trim(std::move(constraint.id));constraint.expected=Trim(std::move(constraint.expected));constraint.target_node=Trim(std::move(constraint.target_node));constraint.property_key=Trim(std::move(constraint.property_key));constraint.scope.project=Trim(std::move(constraint.scope.project));constraint.scope.platform=Trim(std::move(constraint.scope.platform));constraint.scope.architecture=Trim(std::move(constraint.scope.architecture));constraint.scope.build_configuration=Trim(std::move(constraint.scope.build_configuration));constraint.scope.runtime_environment=Trim(std::move(constraint.scope.runtime_environment));std::set<std::string> features;for(auto feature:constraint.scope.features)features.insert(Trim(std::move(feature)));constraint.scope.features=std::move(features);}
void GraphIngestion::Normalize(Node& node){node.id=Trim(std::move(node.id));node.kind=Trim(std::move(node.kind));node.version=Trim(std::move(node.version));Normalize(node.source);for(auto& constraint:node.constraints)Normalize(constraint);}
void GraphIngestion::Normalize(Edge& edge){edge.id=Trim(std::move(edge.id));edge.from=Trim(std::move(edge.from));edge.to=Trim(std::move(edge.to));edge.reason=Trim(std::move(edge.reason));Normalize(edge.source);for(auto& constraint:edge.constraints)Normalize(constraint);}
void GraphIngestion::Normalize(ExternalReference& reference){reference.system=Trim(std::move(reference.system));reference.record_id=Trim(std::move(reference.record_id));}
Result<void> GraphIngestion::Normalize(Context& context){context.project=Trim(std::move(context.project));context.platform=Trim(std::move(context.platform));context.architecture=Trim(std::move(context.architecture));context.build_configuration=Trim(std::move(context.build_configuration));context.runtime_environment=Trim(std::move(context.runtime_environment));std::set<std::string> features,capabilities;for(auto value:context.features){value=Trim(std::move(value));if(value.empty())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Context contains an empty feature identifier"));features.insert(std::move(value));}for(auto value:context.capabilities){value=Trim(std::move(value));if(value.empty())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Context contains an empty capability identifier"));capabilities.insert(std::move(value));}std::map<std::string,std::string> properties;for(const auto& property:context.properties){auto key=Trim(property.first);auto value=Trim(property.second);if(key.empty())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Context contains an empty property key"));auto existing=properties.find(key);if(existing!=properties.end()){if(existing->second!=value)return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Context property keys collide after normalization",existing->first));}else properties.emplace(std::move(key),std::move(value));}context.features=std::move(features);context.capabilities=std::move(capabilities);context.properties=std::move(properties);return Result<void>::Success();}

Result<IngestionReport> GraphIngestion::Ingest(SnapshotStore& store,const IngestionBatch& batch) {
 return Ingest(store,batch,GraphPrincipal::LocalSystem(),SourceTrustPolicy{});
}
Result<IngestionReport> GraphIngestion::Ingest(SnapshotStore& store,const IngestionBatch& batch,const GraphPrincipal& principal,const SourceTrustPolicy& policy) {
  auto tx=store.BeginTransaction();auto access=tx.SetPrincipal(principal,policy);if(!access)return Result<IngestionReport>::Failure(access.Failure());IngestionReport report;std::map<std::string,std::vector<std::string>> index;std::set<std::string> knownNodes;
  if(batch.context){auto normalizedContext=*batch.context;auto normalization=Normalize(normalizedContext);if(!normalization)return Result<IngestionReport>::Failure(normalization.Failure());auto contextResult=tx.SetContext(std::move(normalizedContext));if(!contextResult)return Result<IngestionReport>::Failure(contextResult.Failure());}
  const auto baseSnapshot=store.Current();for(const auto&[id,node]:baseSnapshot->Nodes()){const auto active=node.properties.find("ingestion.active");if(active==node.properties.end()||active->second!="false")if(!batch.replace_node_sources.contains(node.source.system))knownNodes.insert(id);if(batch.replace_node_sources.contains(node.source.system)){auto stale=node;stale.properties["ingestion.active"]="false";auto updated=tx.UpdateNode(std::move(stale));if(!updated)return Result<IngestionReport>::Failure(updated.Failure());}}
  if(!batch.replace_edge_sources.empty())for(const auto&[id,edge]:baseSnapshot->Edges())if(batch.replace_edge_sources.contains(edge.source.system)){auto removed=tx.RemoveEdge(id);if(!removed)return Result<IngestionReport>::Failure(removed.Failure());}
  std::set<std::string> incomingNodeIds;for(auto node:batch.nodes){Normalize(node);incomingNodeIds.insert(node.id);}
  for(const auto&[id,node]:baseSnapshot->Nodes()){const auto active=node.properties.find("ingestion.active");if(!incomingNodeIds.contains(id)&&!batch.replace_node_sources.contains(node.source.system)&&(active==node.properties.end()||active->second!="false")&&!node.source.Empty()&&node.source.CompleteIdentity())index[Key(node.source.system,node.source.record_id)].push_back(id);}
  std::set<std::string> processedNodeIds;for(auto node:batch.nodes){
   Normalize(node);if(!processedNodeIds.insert(node.id).second)return Result<IngestionReport>::Failure(detail::MakeError(ErrorCode::AlreadyExists,"Ingestion batch contains duplicate node identity",node.id));
   if(!detail::ValidId(node.id)||node.kind.empty()||node.source.Empty()||!detail::ValidSource(node.source)||!node.source.CompleteIdentity())
    return Result<IngestionReport>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Ingestion node identity or provenance is invalid",node.id));
   if(!policy.CanIngest(node.source,principal))return Result<IngestionReport>::Failure(detail::MakeError(ErrorCode::InvalidState,"Source trust policy denies node ingestion",node.id));
   knownNodes.insert(node.id);if(batch.replace_node_sources.contains(node.source.system))node.properties["ingestion.active"]="true";const auto key=Key(node.source.system,node.source.record_id);
   auto& ids=index[key];if(std::find(ids.begin(),ids.end(),node.id)==ids.end())ids.push_back(node.id);
   if(baseSnapshot->FindNode(node.id)){auto updated=tx.UpdateNode(node);if(!updated)return Result<IngestionReport>::Failure(updated.Failure());}
   else {auto added=tx.AddNode(node);if(!added)return Result<IngestionReport>::Failure(added.Failure());}
   ++report.accepted_nodes;
  }
  for(auto item:batch.edges){
   Normalize(item.edge);Normalize(item.from);Normalize(item.to);item.from_node=Trim(std::move(item.from_node));item.to_node=Trim(std::move(item.to_node));
   if(!detail::ValidId(item.edge.id)||item.edge.source.Empty()||!detail::ValidSource(item.edge.source)||!item.edge.source.CompleteIdentity())return Result<IngestionReport>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Ingestion edge identity or provenance is invalid",item.edge.id));
   if(!policy.CanIngest(item.edge.source,principal))return Result<IngestionReport>::Failure(detail::MakeError(ErrorCode::InvalidState,"Source trust policy denies relationship ingestion",item.edge.id));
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
}
