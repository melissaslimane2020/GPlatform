#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
int main(){
 SnapshotStore store;auto tx=store.BeginTransaction();Context context;context.platform="windows";context.properties["renderer"]="d3d11";assert(tx.SetContext(context));
 Node n;n.id="renderer";n.kind="service";n.source={"constraint-tests","renderer","1"};Constraint platform;platform.id="platform";platform.type=ConstraintType::PlatformEquals;platform.expected="windows";assert(tx.AddNode(n));assert(tx.AddConstraint("renderer",platform));
 Node asset;asset.id="asset";asset.kind="asset";asset.source={"constraint-tests","asset","1"};assert(tx.AddNode(asset));Edge edge;edge.id="uses";edge.from="renderer";edge.to="asset";edge.type=EdgeType::Uses;edge.source={"constraint-tests","uses","1"};assert(tx.AddEdge(edge));
 Constraint property;property.id="renderer-property";property.type=ConstraintType::PropertyEquals;property.property_key="renderer";property.expected="d3d11";assert(tx.AddEdgeConstraint("uses",property));
 auto snapshot=tx.Commit();assert(snapshot&&ConstraintEvaluator::Evaluate(*snapshot.Value()).empty());
 auto invalid=store.BeginTransaction();Context wrong=context;wrong.properties["renderer"]="vulkan";assert(invalid.SetContext(wrong));auto rejected=invalid.Commit();assert(!rejected&&rejected.Failure().code==ErrorCode::ConstraintViolation);
 return 0;
}
