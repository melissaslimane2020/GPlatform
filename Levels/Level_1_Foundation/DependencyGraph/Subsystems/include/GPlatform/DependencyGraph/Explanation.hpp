#pragma once
#include "Graph.hpp"
#include <string>
#include <vector>
namespace GPlatform::DependencyGraph {
struct ExplanationStep {
 std::string diagnostic_id;
 std::string statement;
 std::vector<std::string> evidence_ids;
 SourceReference source;
};
struct Explanation {
 std::string subject_id;
 std::string decision;
 std::vector<ExplanationStep> chain;
};
inline Explanation Explain(const Error& error){
 Explanation result;result.subject_id=error.subject;result.decision=error.message;
 for(const auto& diagnostic:error.diagnostics)result.chain.push_back({diagnostic.id,diagnostic.message,diagnostic.evidence_ids,diagnostic.source});
 if(result.chain.empty())result.chain.push_back({Diagnostic::StableId("graph.error",error.subject),error.message,error.related,{}});
 return result;
}
}