#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
static Node N(const char* id,const char* record){Node n;n.id=id;n.kind="asset";n.source.system="asset-index";n.source.record_id=record;n.source.revision="r1";return n;}
int main(){
 SnapshotStore store;IngestionBatch duplicateIds;duplicateIds.nodes={N("same","a"),N("same","b")};auto duplicateResult=GraphIngestion::Ingest(store,duplicateIds);assert(!duplicateResult&&duplicateResult.Failure().code==ErrorCode::AlreadyExists);
 IngestionBatch missingProvenance;Node anonymous;anonymous.id="anonymous";anonymous.kind="asset";missingProvenance.nodes.push_back(anonymous);auto provenanceFailure=GraphIngestion::Ingest(store,missingProvenance);assert(!provenanceFailure&&provenanceFailure.Failure().code==ErrorCode::InvalidArgument);
 IngestionBatch missingEdgeSource;missingEdgeSource.nodes={N("edge-from","from"),N("edge-to","to")};IngestionEdge unattributed;unattributed.edge.id="unattributed-edge";unattributed.from_node="edge-from";unattributed.to_node="edge-to";missingEdgeSource.edges.push_back(unattributed);auto edgeProvenanceFailure=GraphIngestion::Ingest(store,missingEdgeSource);assert(!edgeProvenanceFailure&&edgeProvenanceFailure.Failure().code==ErrorCode::InvalidArgument);
 IngestionBatch batch;batch.nodes={N("one","1"),N("two","2"),N("duplicate-a","3"),N("duplicate-b","3")};Node normalized=N(" normalized "," normalized-1 ");normalized.kind=" asset ";normalized.source.system=" asset-index ";normalized.source.record_id=" normalized-1 ";batch.nodes.push_back(normalized);
 IngestionEdge good;good.edge.id="one-two";good.edge.type=EdgeType::Uses;good.edge.source.system="asset-index";good.edge.source.record_id="1";good.edge.source.revision="r1";good.from={"asset-index","1"};good.to={"asset-index","2"};
 IngestionEdge missing;missing.edge.id="missing";missing.edge.type=EdgeType::Uses;missing.edge.source={"asset-index","1","r1"};missing.from={"asset-index","1"};missing.to={"asset-index","absent"};
 IngestionEdge ambiguous;ambiguous.edge.id="ambiguous";ambiguous.edge.type=EdgeType::Uses;ambiguous.edge.source={"asset-index","1","r1"};ambiguous.from={"asset-index","1"};ambiguous.to={"asset-index","3"};
 batch.edges={good,missing,ambiguous};auto report=GraphIngestion::Ingest(store,batch);assert(report);
 assert(report.Value().accepted_edges==1&&report.Value().unresolved_edges==1&&report.Value().ambiguous_edges==1);
 assert(report.Value().snapshot->FindEdge("one-two")&&report.Value().snapshot->FindEdge("padded-edge")&&!report.Value().snapshot->FindEdge("missing"));assert(report.Value().snapshot->FindNode("normalized"));
 IngestionBatch refresh;refresh.nodes={N("one","1")};refresh.replace_node_sources.insert("asset-index");refresh.replace_edge_sources.insert("asset-index");auto refreshed=GraphIngestion::Ingest(store,refresh);assert(refreshed&&!refreshed.Value().snapshot->FindEdge("one-two"));assert(refreshed.Value().snapshot->FindNode("two")->properties.at("ingestion.active")=="false");assert(refreshed.Value().snapshot->FindNode("one")->properties.at("ingestion.active")=="true");
 {
  SnapshotStore store;IngestionBatch batch;Node node;node.id="blocked";node.kind="asset";node.source={"untrusted-feed","blocked","1"};batch.nodes.push_back(node);
  GraphPrincipal importer{"importer",{GraphPermission::Read,GraphPermission::Modify,GraphPermission::Ingest}};SourceTrustPolicy policy;policy.allow_unverified_ingestion=false;
  auto denied=GraphIngestion::Ingest(store,batch,importer,policy);assert(!denied&&denied.Failure().code==ErrorCode::InvalidState);assert(store.Current()->Revision()==0);
  GraphPrincipal noIngest{"no-ingest",{GraphPermission::Read,GraphPermission::Modify}};policy.allow_unverified_ingestion=true;
  auto unauthorized=GraphIngestion::Ingest(store,batch,noIngest,policy);assert(!unauthorized&&unauthorized.Failure().code==ErrorCode::InvalidState);assert(store.Current()->Revision()==0);
 }
return 0;
}
