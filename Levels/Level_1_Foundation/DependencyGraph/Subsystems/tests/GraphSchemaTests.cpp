#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
static Node NodeValue(const std::string& id){Node n;n.id=id;n.kind="mesh";n.source={"schema-tests",id,"1"};return n;}
int main(){
 static_assert(GraphSchemaMajorVersion==1);
 SnapshotStore store;auto tx=store.BeginTransaction();auto node=NodeValue("mesh-01");node.properties["mesh.format"]="gltf";assert(tx.AddNode(node));auto committed=tx.Commit();assert(committed);
 GraphSchemaRegistry schema;EntitySchema mesh;mesh.kind="mesh";mesh.version=2;mesh.required_properties.insert("mesh.format");mesh.allowed_properties.insert("mesh.format");mesh.allow_unknown_properties=false;assert(schema.Register(mesh));auto diagnostics=schema.Validate(*committed.Value());assert(diagnostics.empty());
 auto missing=NodeValue("mesh-02");auto tx2=store.BeginTransaction();assert(tx2.AddNode(missing));auto snap2=tx2.Commit();assert(snap2);auto violations=schema.Validate(*snap2.Value());assert(violations.size()==1&&violations[0].code=="schema.node.required-property"&&violations[0].subject_id=="mesh-02");
 auto badMetadata=NodeValue("bad-metadata");badMetadata.properties[""]="invalid";auto tx3=store.BeginTransaction();assert(tx3.AddNode(badMetadata));auto invalid=tx3.Commit();assert(!invalid&&invalid.Failure().code==ErrorCode::InvalidArgument&&!invalid.Failure().diagnostics.empty());
 auto badSource=NodeValue("bad-source");badSource.source.system=std::string(129,'s');auto txSource=store.BeginTransaction();assert(txSource.AddNode(badSource));auto invalidSource=txSource.Commit();assert(!invalidSource&&invalidSource.Failure().code==ErrorCode::InvalidArgument);
 auto badConstraint=NodeValue("bad-constraint");Constraint c;c.id="requires-feature";c.type=ConstraintType::RequiresFeature;auto tx4=store.BeginTransaction();assert(tx4.AddNode(badConstraint));assert(tx4.AddConstraint("bad-constraint",c));auto invalidConstraint=tx4.Commit();assert(!invalidConstraint&&invalidConstraint.Failure().code==ErrorCode::InvalidArgument);
 auto errorA=detail::MakeError(ErrorCode::ConstraintViolation,"same failure","mesh-02",{"evidence-1"});auto errorB=detail::MakeError(ErrorCode::ConstraintViolation,"same failure","mesh-02",{"evidence-1"});assert(errorA.diagnostics.size()==1&&errorA.diagnostics[0].id==errorB.diagnostics[0].id);auto explanation=Explain(errorA);assert(explanation.subject_id=="mesh-02"&&explanation.chain.size()==1);
 return 0;
}