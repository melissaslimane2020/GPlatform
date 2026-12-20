#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iterator>
using namespace GPlatform::DependencyGraph;
int main(){
 SnapshotStore store;auto tx=store.BeginTransaction();Node n;n.id="persisted";n.kind="asset";n.source={"snapshot-tests","persisted","1"};assert(tx.AddNode(n));auto first=tx.Commit();assert(first);
 auto root=std::filesystem::temp_directory_path()/("gplatform-snapshot-test-"+detail::NewStoreIdentity());SnapshotRepository repository(root,{1});
 assert(repository.Save(first.Value()));auto loaded=repository.Load(first.Value()->Id());assert(loaded);
 assert(GraphFingerprint::Compute(*loaded.Value())==GraphFingerprint::Compute(*first.Value()));
 auto update=store.BeginTransaction();n.label="updated";assert(update.UpdateNode(n));auto second=update.Commit();assert(second&&repository.Save(second.Value()));
 assert(!repository.Load(first.Value()->Id()));auto listed=repository.List();assert(listed&&listed.Value().size()==1&&listed.Value()[0].revision==2);
 SnapshotRepository incompatible(root,{1},"1","policy-2");assert(!incompatible.Load(second.Value()->Id()));
 const auto snapshotPath=root/(second.Value()->Id()+".gpg");std::ifstream source(snapshotPath,std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(source)),std::istreambuf_iterator<char>());source.close();const auto labelOffset=bytes.find("updated");assert(labelOffset!=std::string::npos);bytes.replace(labelOffset,7,"changed");std::ofstream tampered(snapshotPath,std::ios::binary|std::ios::trunc);tampered.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));tampered.close();assert(!repository.Load(second.Value()->Id()));assert(!repository.List());
 assert(!repository.Load("../history.log"));std::filesystem::remove_all(root);return 0;
}
