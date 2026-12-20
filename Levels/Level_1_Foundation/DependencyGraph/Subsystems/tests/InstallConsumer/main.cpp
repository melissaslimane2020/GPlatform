#include <GPlatform/DependencyGraph/DependencyGraph.hpp>
int main() {
    GPlatform::DependencyGraph::SnapshotStore graph;
    auto transaction = graph.BeginTransaction();
    GPlatform::DependencyGraph::Node node;
    node.id = "consumer-node";
    node.kind = "test";
    node.source = {"external-consumer", "consumer-node", "1"};
    if (!transaction.AddNode(std::move(node))) return 1;
    return transaction.Commit() ? 0 : 2;
}
