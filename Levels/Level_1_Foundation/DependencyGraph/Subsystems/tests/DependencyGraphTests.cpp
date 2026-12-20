#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
static Node N(const char*id,const char*k="asset"){Node n;n.id=id;n.kind=k;return n;}
static Edge E(const char*id,const char*a,const char*b,EdgeType t){Edge e;e.id=id;e.from=a;e.to=b;e.type=t;return e;}
int main(){
 SnapshotStore s;auto old=s.Current();assert(old&&old->Revision()==0);
 auto tx=s.BeginTransaction();Context c;c.project="sample";c.platform="windows";c.architecture="x64";c.build_configuration="release";c.features.insert("mesh");assert(tx.SetContext(c));assert(tx.AddNode(N("mesh")));assert(tx.AddNode(N("renderer","service")));assert(tx.AddEdge(E("build","renderer","mesh",EdgeType::BuildsOn)));Constraint p;p.id="platform";p.type=ConstraintType::PlatformEquals;p.expected="windows";assert(tx.AddConstraint("renderer",p));auto snap=tx.Commit();assert(snap&&snap.Value()->Revision()==1&&snap.Value()->Outgoing("renderer").size()==1&&old->Nodes().empty());
 auto dangling=s.BeginTransaction();assert(dangling.AddEdge(E("dangling","renderer","missing",EdgeType::Requires)));auto bad=dangling.Commit();assert(!bad&&bad.Failure().code==ErrorCode::DanglingReference&&s.Current()->Revision()==1);
 auto stale=s.BeginTransaction();auto winner=s.BeginTransaction();assert(winner.AddNode(N("audio","service")));assert(winner.Commit());assert(stale.AddNode(N("stale")));auto race=stale.Commit();assert(!race&&race.Failure().code==ErrorCode::RevisionConflict&&!s.Current()->FindNode("stale"));
 auto cycle=s.BeginTransaction();assert(cycle.AddNode(N("A")));assert(cycle.AddNode(N("B")));assert(cycle.AddEdge(E("AB","A","B",EdgeType::Requires)));assert(cycle.AddEdge(E("BA","B","A",EdgeType::BuildsOn)));auto cyc=cycle.Commit();assert(!cyc&&cyc.Failure().code==ErrorCode::CycleDetected&&s.Current()->Revision()==2);
 auto context=s.BeginTransaction();Context linux;linux.platform="linux";linux.architecture="x64";linux.build_configuration="release";assert(context.SetContext(linux));auto invalid=context.Commit();assert(!invalid&&invalid.Failure().code==ErrorCode::ConstraintViolation&&s.Current()->Revision()==2);
 auto rollback=s.BeginTransaction();assert(rollback.RemoveNode("mesh"));rollback.Rollback();assert(s.Current()->FindNode("mesh"));
 auto feature=s.BeginTransaction();assert(feature.AddNode(N("flag")));Constraint f;f.id="requires";f.type=ConstraintType::RequiresFeature;f.expected="not-enabled";assert(feature.AddConstraint("flag",f));auto fail=feature.Commit();assert(!fail&&fail.Failure().code==ErrorCode::ConstraintViolation);
 return 0;
}