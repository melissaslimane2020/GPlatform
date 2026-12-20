#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
static Constraint C(const char* id,const char* feature){Constraint c;c.id=id;c.type=ConstraintType::RequiresFeature;c.expected=feature;return c;}
int main(){
 SnapshotStore first,second;auto a=first.BeginTransaction();auto b=second.BeginTransaction();Context context;context.features={"mesh","render"};assert(a.SetContext(context));assert(b.SetContext(context));
 Node left;left.id="node";left.kind="asset";left.source={"fingerprint-tests","node","1"};Node right=left;assert(a.AddNode(left));assert(b.AddNode(right));
 assert(a.AddConstraint("node",C("mesh-feature","mesh")));assert(a.AddConstraint("node",C("render-feature","render")));
 assert(b.AddConstraint("node",C("render-feature","render")));assert(b.AddConstraint("node",C("mesh-feature","mesh")));
 auto sa=a.Commit();auto sb=b.Commit();assert(sa&&sb);assert(sa.Value()->Id()!=sb.Value()->Id());
 assert(GraphFingerprint::Compute(*sa.Value())==GraphFingerprint::Compute(*sb.Value()));assert(GraphAnalyzer::Compare(*sa.Value(),*sb.Value()).Empty());
 ResolutionPolicy defaultPolicy;ResolutionPolicy withoutOptional=defaultPolicy;withoutOptional.include_optional=false;
 assert(GraphFingerprint::Compute(*sa.Value(),defaultPolicy)!=GraphFingerprint::Compute(*sa.Value(),withoutOptional));
 ResolutionPolicy preferredA;preferredA.preferred_sources={"source-a","source-b"};ResolutionPolicy preferredB;preferredB.preferred_sources={"source-b","source-a"};
 assert(GraphFingerprint::Compute(*sa.Value(),preferredA)!=GraphFingerprint::Compute(*sa.Value(),preferredB));
 return 0;
}
