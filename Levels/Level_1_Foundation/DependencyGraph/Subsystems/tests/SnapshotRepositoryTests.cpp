#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
#include <filesystem>
using namespace GPlatform::DependencyGraph;
int main(){
 SnapshotStore store;auto tx=store.BeginTransaction();Node n;n.id="persisted";n.kind="asset";assert(tx.AddNode(n));auto snapshot=tx.Commit();assert(snapshot);
 auto root=std::filesystem::temp_directory_path()/("gplatform-snapshot-test-"+detail::NewStoreIdentity());SnapshotRepository repository(root,{8});
 assert(repository.Save(snapshot.Value()));auto loaded=repository.Load(snapshot.Value()->Id());assert(loaded);
 assert(GraphFingerprint::Compute(*loaded.Value())==GraphFingerprint::Compute(*snapshot.Value()));
 auto listed=repository.List();assert(listed&&listed.Value().size()==1&&listed.Value()[0].revision==1);
 assert(!repository.Load("../history.log"));std::filesystem::remove_all(root);return 0;
}
