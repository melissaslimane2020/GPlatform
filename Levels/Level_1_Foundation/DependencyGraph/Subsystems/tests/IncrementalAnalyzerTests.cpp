#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
int main(){
 SnapshotStore store;auto before=store.Current();auto tx=store.BeginTransaction();Node a;a.id="a";a.kind="asset";Node b;b.id="b";b.kind="asset";assert(tx.AddNode(a));assert(tx.AddNode(b));Edge e;e.id="a-b";e.from="a";e.to="b";e.type=EdgeType::References;assert(tx.AddEdge(e));auto after=tx.Commit();assert(after);
 IncrementalAnalyzer analyzer;auto update=analyzer.Advance(*before,*after.Value());assert(update&&update.Value().full_rebuild_required);
 auto ancestors=analyzer.Ancestors(*after.Value(),"b");assert(ancestors&&ancestors.Value().size()==1&&ancestors.Value()[0]=="a");
 auto descendants=analyzer.Descendants(*after.Value(),"a");assert(descendants&&descendants.Value().size()==1&&descendants.Value()[0]=="b");
 return 0;
}
