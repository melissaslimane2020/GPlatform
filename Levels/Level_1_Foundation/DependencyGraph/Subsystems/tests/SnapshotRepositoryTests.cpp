#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
#include <filesystem>
using namespace GPlatform::DependencyGraph;
int main(){
 SnapshotStore store;auto tx=store.BeginTransaction();Node n;n.id="persisted";n.kind="asset";assert(tx.AddNode(n));auto first=tx.Commit();assert(first);
 auto root=std::filesystem::temp_directory_path()/("gplatform-snapshot-test-"+detail::NewStoreIdentity());SnapshotRepository repository(root,{1});
 assert(repository.Save(first.Value()));auto loaded=repository.Load(first.Value()->Id());assert(loaded);
 assert(GraphFingerprint::Compute(*loaded.Value())==GraphFingerprint::Compute(*first.Value()));
 auto update=store.BeginTransaction();n.label="updated";assert(update.UpdateNode(n));auto second=update.Commit();assert(second&&repository.Save(second.Value()));
 assert(!repository.Load(first.Value()->Id()));auto listed=repository.List();assert(listed&&listed.Value().size()==1&&listed.Value()[0].revision==2);
 SnapshotRepository incompatible(root,{1},"1","policy-2");assert(!incompatible.Load(second.Value()->Id()));
 assert(!repository.Load("../history.log"));std::filesystem::remove_all(root);return 0;
}
