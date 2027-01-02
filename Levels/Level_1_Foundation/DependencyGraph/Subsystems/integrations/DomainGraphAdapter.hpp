#pragma once
#include "GPlatform/DependencyGraph/Graph.hpp"
#include "GPlatform/DependencyGraph/GraphIngestion.hpp"
#include "GPlatform/Subsystems/Subsystems.hpp"
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace GPlatform::Subsystems::Integrations {
class DomainGraphAdapter final {
public:
 using GraphResult = GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>;
 static GraphResult Publish(GPlatform::DependencyGraph::SnapshotStore& store,
  GPlatform::DependencyGraph::Node node,
  std::optional<GPlatform::DependencyGraph::Context> context = std::nullopt) {
  using namespace GPlatform::DependencyGraph;
  if(node.id.empty()||node.kind.empty())
   return GraphResult::Failure(detail::MakeError(GPlatform::DependencyGraph::ErrorCode::InvalidArgument,"Domain adapter requires a stable ID and kind",node.id));
  IngestionBatch batch;batch.nodes.push_back(std::move(node));batch.context=std::move(context);
  auto ingested=GraphIngestion::Ingest(store,batch);if(!ingested)return GraphResult::Failure(ingested.Failure());return GraphResult::Success(ingested.Value().snapshot);
 }
 static GraphResult PublishBatch(GPlatform::DependencyGraph::SnapshotStore& store,
  std::vector<GPlatform::DependencyGraph::Node> nodes,
  std::optional<GPlatform::DependencyGraph::Context> context = std::nullopt) {
  using namespace GPlatform::DependencyGraph;
  IngestionBatch batch;batch.nodes=std::move(nodes);batch.context=std::move(context);
  auto ingested=GraphIngestion::Ingest(store,batch);if(!ingested)return GraphResult::Failure(ingested.Failure());return GraphResult::Success(ingested.Value().snapshot);
 }
 static GraphResult PublishBatch(GPlatform::DependencyGraph::SnapshotStore& store,
  std::vector<GPlatform::DependencyGraph::Node> nodes,
  std::vector<GPlatform::DependencyGraph::Edge> edges,
  std::optional<GPlatform::DependencyGraph::Context> context = std::nullopt,
  std::set<std::string> replaceEdgeSources = {},
  std::set<std::string> replaceNodeSources = {}) {
  using namespace GPlatform::DependencyGraph;
  IngestionBatch batch;batch.nodes=std::move(nodes);batch.context=std::move(context);batch.replace_edge_sources=std::move(replaceEdgeSources);batch.replace_node_sources=std::move(replaceNodeSources);batch.edges.reserve(edges.size());
  for(auto& edge:edges){IngestionEdge item;item.from_node=edge.from;item.to_node=edge.to;item.edge=std::move(edge);batch.edges.push_back(std::move(item));}
  auto ingested=GraphIngestion::Ingest(store,batch);if(!ingested)return GraphResult::Failure(ingested.Failure());return GraphResult::Success(ingested.Value().snapshot);
 }
 static GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr> PublishEdge(
  GPlatform::DependencyGraph::SnapshotStore& store,GPlatform::DependencyGraph::Edge edge) {
  auto tx=store.BeginTransaction();const auto edgeId=edge.id;auto result=store.Current()->FindEdge(edgeId)?tx.UpdateEdge(std::move(edge)):tx.AddEdge(std::move(edge));
  if(!result)return GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>::Failure(result.Failure());
  return tx.Commit();
 }
};
}
