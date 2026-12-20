#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
static Node N(const char* id,const char* kind){Node n;n.id=id;n.kind=kind;n.source.system="dependency-resolver-tests";n.source.record_id=id;n.source.revision="1";return n;}
static Edge E(const char* id,const char* from,const char* to,EdgeType type){Edge e;e.id=id;e.from=from;e.to=to;e.type=type;e.source.system="dependency-resolver-tests";e.source.record_id=id;e.source.revision="1";return e;}
int main(){
 SnapshotStore store;auto tx=store.BeginTransaction();assert(tx.AddNode(N("app","application")));assert(tx.AddNode(N("gpu","capability")));
 auto p1=N("provider-1","provider");p1.version="1.8.0";auto p2=N("provider-2","provider");p2.version="2.4.0";
 assert(tx.AddNode(p1));assert(tx.AddNode(p2));assert(tx.AddEdge(E("app-needs-gpu","app","gpu",EdgeType::Requires)));
 assert(tx.AddEdge(E("p1-provides","provider-1","gpu",EdgeType::Provides)));assert(tx.AddEdge(E("p2-provides","provider-2","gpu",EdgeType::Provides)));
 auto snapshot=tx.Commit();assert(snapshot);ResolutionRequest request;request.roots={"app"};CapabilityRequirement requirement;requirement.capability="gpu";requirement.version_range="^2.0.0";request.capabilities.push_back(requirement);
 auto resolved=DependencyResolver::Resolve(*snapshot.Value(),request);assert(resolved&&resolved.Value().decisions.size()==1&&resolved.Value().decisions[0].provider=="provider-2");
 auto conflict=store.BeginTransaction();assert(conflict.AddEdge(E("app-conflicts-p2","app","provider-2",EdgeType::ConflictsWith)));auto conflicted=conflict.Commit();assert(conflicted);
 auto rejected=DependencyResolver::Resolve(*conflicted.Value(),request);assert(!rejected);
 return 0;
}
