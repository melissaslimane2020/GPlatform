#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
int main(){
 SnapshotStore store;auto before=store.Current();auto tx=store.BeginTransaction();Node a;a.id="a";a.kind="asset";a.source={"incremental-tests","a","1"};Node b;b.id="b";b.kind="asset";b.source={"incremental-tests","b","1"};assert(tx.AddNode(a));assert(tx.AddNode(b));Edge e;e.id="a-b";e.from="a";e.to="b";e.type=EdgeType::References;e.source={"incremental-tests","a-b","1"};assert(tx.AddEdge(e));auto after=tx.Commit();assert(after);
 IncrementalAnalyzer analyzer;auto update=analyzer.Advance(*before,*after.Value());assert(update&&update.Value().full_rebuild_required);
 auto ancestors=analyzer.Ancestors(*after.Value(),"b");assert(ancestors&&ancestors.Value().size()==1&&ancestors.Value()[0]=="a");
 auto descendants=analyzer.Descendants(*after.Value(),"a");assert(descendants&&descendants.Value().size()==1&&descendants.Value()[0]=="b");
 SnapshotStore partialStore;auto baseTx=partialStore.BeginTransaction();Node stable1;stable1.id="stable-1";stable1.kind="asset";stable1.source={"incremental-tests","stable-1","1"};Node stable2;stable2.id="stable-2";stable2.kind="asset";stable2.source={"incremental-tests","stable-2","1"};assert(baseTx.AddNode(stable1));assert(baseTx.AddNode(stable2));auto base=baseTx.Commit();assert(base);IncrementalAnalyzer partial;assert(partial.Ancestors(*base.Value(),"stable-1"));auto change=partialStore.BeginTransaction();Node x;x.id="x";x.kind="asset";x.source={"incremental-tests","x","1"};Node y;y.id="y";y.kind="asset";y.source={"incremental-tests","y","1"};assert(change.AddNode(x));assert(change.AddNode(y));Edge xy;xy.id="x-y";xy.from="x";xy.to="y";xy.type=EdgeType::References;xy.source={"incremental-tests","x-y","1"};assert(change.AddEdge(xy));auto changed=change.Commit();assert(changed);auto partialUpdate=partial.Advance(*base.Value(),*changed.Value());assert(partialUpdate&&!partialUpdate.Value().full_rebuild_required&&partialUpdate.Value().invalidated_nodes.size()==2);auto unaffected=partial.Ancestors(*changed.Value(),"stable-1");assert(unaffected&&unaffected.Value().empty());
 for(const auto& [id,node] : changed.Value()->Nodes()){
  (void)node;
  auto incrementalAncestors=partial.Ancestors(*changed.Value(),id);
  auto fullAncestors=GraphAnalyzer::Ancestors(*changed.Value(),id);
  auto incrementalDescendants=partial.Descendants(*changed.Value(),id);
  auto fullDescendants=GraphAnalyzer::Descendants(*changed.Value(),id);
  assert(incrementalAncestors&&fullAncestors&&incrementalAncestors.Value()==fullAncestors.Value());
  assert(incrementalDescendants&&fullDescendants&&incrementalDescendants.Value()==fullDescendants.Value());
 }
 auto contextChange=partialStore.BeginTransaction();Context changedContext;changedContext.platform="linux";assert(contextChange.SetContext(changedContext));auto contextSnapshot=contextChange.Commit();assert(contextSnapshot);
 auto contextUpdate=partial.Advance(*changed.Value(),*contextSnapshot.Value());assert(contextUpdate&&contextUpdate.Value().full_rebuild_required&&contextUpdate.Value().invalidated_nodes.size()==contextSnapshot.Value()->Nodes().size());
 return 0;
}
