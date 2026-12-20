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
 ResolutionRequest bounded=request;bounded.capabilities={requirement,requirement};bounded.policy.maximum_search_states=1;auto exhausted=DependencyResolver::Resolve(*snapshot.Value(),bounded);assert(!exhausted&&exhausted.Failure().code==ErrorCode::ResourceLimitExceeded);
 auto scopedConflict=store.BeginTransaction();Context windows;windows.platform="windows";assert(scopedConflict.SetContext(windows));
 auto provider3=N("provider-3","provider");provider3.version="2.9.0";assert(scopedConflict.AddNode(provider3));
 auto linuxCapability=N("linux-gpu-capability","capability");assert(scopedConflict.AddNode(linuxCapability));
 Constraint linuxOnly;linuxOnly.id="linux-only";linuxOnly.type=ConstraintType::RequiresFeature;linuxOnly.expected="linux-gpu";linuxOnly.scope.platform="linux";
 auto conditional=E("conditional-conflict","app","provider-2",EdgeType::ConflictsWith);conditional.constraints.push_back(linuxOnly);assert(scopedConflict.AddEdge(conditional));
 auto scopedRequirement=E("linux-only-requirement","app","linux-gpu-capability",EdgeType::Requires);scopedRequirement.constraints.push_back(linuxOnly);assert(scopedConflict.AddEdge(scopedRequirement));
 auto scopedProvider=E("linux-only-provider","provider-3","gpu",EdgeType::Provides);scopedProvider.constraints.push_back(linuxOnly);assert(scopedConflict.AddEdge(scopedProvider));auto scopedSnapshot=scopedConflict.Commit();assert(scopedSnapshot);auto scopedResolution=DependencyResolver::Resolve(*scopedSnapshot.Value(),request);assert(scopedResolution&&scopedResolution.Value().decisions[0].provider=="provider-2");
 auto conflict=store.BeginTransaction();assert(conflict.AddEdge(E("app-conflicts-p2","app","provider-2",EdgeType::ConflictsWith)));auto conflicted=conflict.Commit();assert(conflicted);
 auto rejected=DependencyResolver::Resolve(*conflicted.Value(),request);assert(!rejected);
 return 0;
}
