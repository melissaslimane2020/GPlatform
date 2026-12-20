#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
int main(){
 SnapshotStore store;auto invalid=store.BeginTransaction();Node partial;partial.id="partial";partial.kind="asset";partial.source.system="registry";assert(invalid.AddNode(partial));auto rejected=invalid.Commit();assert(!rejected);
 auto valid=store.BeginTransaction();Node trusted;trusted.id="trusted";trusted.kind="asset";trusted.source.system="registry";trusted.source.record_id="42";trusted.source.revision="r2";trusted.source.fingerprint="sha256:abc";trusted.source.captured_at_utc="2026-12-20T00:00:00Z";trusted.source.entity_uri="asset://asset-registry/asset-42";trusted.source.trust=SourceTrust::Trusted;assert(valid.AddNode(trusted));assert(valid.Commit());
 return 0;
}
