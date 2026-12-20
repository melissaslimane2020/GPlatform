#pragma once
#include "GPlatform/DependencyGraph/Graph.hpp"
#include "GPlatform/Subsystems/Subsystems.hpp"
#include <optional>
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
   return GraphResult::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Domain adapter requires a stable ID and kind",node.id));
  auto tx=store.BeginTransaction();
  if(context){auto c=tx.SetContext(std::move(*context));if(!c)return GraphResult::Failure(c.Failure());}
  auto add=tx.AddNode(std::move(node));if(!add)return GraphResult::Failure(add.Failure());
  return tx.Commit();
 }
 static GraphResult PublishBatch(GPlatform::DependencyGraph::SnapshotStore& store,
  std::vector<GPlatform::DependencyGraph::Node> nodes,
  std::optional<GPlatform::DependencyGraph::Context> context = std::nullopt) {
  using namespace GPlatform::DependencyGraph;
  auto tx=store.BeginTransaction();
  if(context){auto c=tx.SetContext(std::move(*context));if(!c)return GraphResult::Failure(c.Failure());}
  for(auto& node:nodes){if(node.id.empty()||node.kind.empty())return GraphResult::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Domain adapter requires stable node IDs and kinds",node.id));auto add=tx.AddNode(std::move(node));if(!add)return GraphResult::Failure(add.Failure());}
  return tx.Commit();
 }
 static GraphResult PublishBatch(GPlatform::DependencyGraph::SnapshotStore& store,
  std::vector<GPlatform::DependencyGraph::Node> nodes,
  std::vector<GPlatform::DependencyGraph::Edge> edges,
  std::optional<GPlatform::DependencyGraph::Context> context = std::nullopt) {
  using namespace GPlatform::DependencyGraph;
  auto tx=store.BeginTransaction();
  if(context){auto c=tx.SetContext(std::move(*context));if(!c)return GraphResult::Failure(c.Failure());}
  for(auto& node:nodes){if(node.id.empty()||node.kind.empty())return GraphResult::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Domain adapter requires stable node IDs and kinds",node.id));auto add=tx.AddNode(std::move(node));if(!add)return GraphResult::Failure(add.Failure());}
  for(auto& edge:edges){auto add=tx.AddEdge(std::move(edge));if(!add)return GraphResult::Failure(add.Failure());}
  return tx.Commit();
 }
 static GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr> PublishEdge(
  GPlatform::DependencyGraph::SnapshotStore& store,GPlatform::DependencyGraph::Edge edge) {
  auto tx=store.BeginTransaction();auto add=tx.AddEdge(std::move(edge));
  if(!add)return GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>::Failure(add.Failure());
  return tx.Commit();
 }
};
}
