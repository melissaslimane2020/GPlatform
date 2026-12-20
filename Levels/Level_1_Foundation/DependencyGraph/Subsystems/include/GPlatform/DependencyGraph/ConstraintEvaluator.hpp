#pragma once
#include "Graph.hpp"
#include <string>
#include <vector>

namespace GPlatform::DependencyGraph {
struct ConstraintDiagnostic {
 std::string constraint_id, subject, message;
 ErrorCode code{ErrorCode::ConstraintViolation};
};
class ConstraintEvaluator final {
 static void EvaluateOne(const Constraint& x,const std::string& subject,const Node* owner,const Context& c,const std::map<std::string,Node>& nodes,std::vector<ConstraintDiagnostic>& out) {
  if(!detail::Active(x.scope,c))return;
  auto fail=[&](ErrorCode code,const std::string& message){out.push_back({x.id,subject,message,code});};
  switch(x.type){
   case ConstraintType::RequiresFeature:if(x.expected.empty()||!c.features.contains(x.expected))fail(ErrorCode::ConstraintViolation,"Required feature is not enabled: "+x.expected);break;
   case ConstraintType::PlatformEquals:if(c.platform!=x.expected)fail(ErrorCode::ConstraintViolation,"Platform does not match: "+x.expected);break;
   case ConstraintType::ArchitectureEquals:if(c.architecture!=x.expected)fail(ErrorCode::ConstraintViolation,"Architecture does not match: "+x.expected);break;
   case ConstraintType::BuildConfigurationEquals:if(c.build_configuration!=x.expected)fail(ErrorCode::ConstraintViolation,"Build configuration does not match: "+x.expected);break;
   case ConstraintType::ProjectEquals:if(c.project!=x.expected)fail(ErrorCode::ConstraintViolation,"Project does not match: "+x.expected);break;
   case ConstraintType::RuntimeEnvironmentEquals:if(c.runtime_environment!=x.expected)fail(ErrorCode::ConstraintViolation,"Runtime environment does not match: "+x.expected);break;
   case ConstraintType::RequiresCapability:if(x.expected.empty()||!c.capabilities.contains(x.expected))fail(ErrorCode::ConstraintViolation,"Required capability is unavailable: "+x.expected);break;
   case ConstraintType::PropertyEquals:{auto i=c.properties.find(x.property_key);if(x.property_key.empty()||i==c.properties.end()||i->second!=x.expected)fail(ErrorCode::ConstraintViolation,"Context property constraint failed: "+x.property_key);break;}
   case ConstraintType::VersionAtLeast:case ConstraintType::VersionAtMost:{int cmp=owner?detail::CompareVersion(owner->version,x.expected):2;if(cmp==2||(x.type==ConstraintType::VersionAtLeast&&cmp<0)||(x.type==ConstraintType::VersionAtMost&&cmp>0))fail(ErrorCode::ConstraintViolation,"Version constraint failed against "+x.expected);break;}
   case ConstraintType::RequiresNode:if(!nodes.contains(x.target_node))fail(ErrorCode::DanglingReference,"Required node is missing: "+x.target_node);break;
   case ConstraintType::ConflictsWithNode:if(nodes.contains(x.target_node))fail(ErrorCode::ConstraintViolation,"Conflicting node is present: "+x.target_node);break;
  }
 }
public:
 static std::vector<ConstraintDiagnostic> Evaluate(const Snapshot& s) {
  std::vector<ConstraintDiagnostic> out;
  for(const auto&[id,n]:s.Nodes())for(const auto& c:n.constraints)EvaluateOne(c,id,&n,s.GetContext(),s.Nodes(),out);
  for(const auto&[id,e]:s.Edges()){auto owner=s.FindNode(e.to);for(const auto& c:e.constraints)EvaluateOne(c,id,owner,s.GetContext(),s.Nodes(),out);}
  return out;
 }
};
}
