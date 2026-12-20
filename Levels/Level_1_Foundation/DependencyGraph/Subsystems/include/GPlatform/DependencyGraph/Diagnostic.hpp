#pragma once
#include "SourceReference.hpp"
#include <cstdint>
#include <string>
#include <vector>
namespace GPlatform::DependencyGraph {
enum class DiagnosticSeverity { Info, Warning, Error, Critical };
struct Diagnostic {
 std::string id;
 std::string code;
 DiagnosticSeverity severity{DiagnosticSeverity::Error};
 std::string message;
 std::string subject_id;
 SourceReference source;
 std::vector<std::string> evidence_ids;
 std::vector<std::string> related_node_ids;
 std::vector<std::string> related_edge_ids;
 std::vector<std::string> related_constraint_ids;
 std::string context_key;
 std::string recommended_action;
 static std::string StableId(const std::string& code,const std::string& subject){
  std::uint64_t hash=14695981039346656037ull;
  for(const unsigned char ch:code+"|"+subject){hash^=ch;hash*=1099511628211ull;}
  constexpr char digits[]="0123456789abcdef";std::string out(16,'0');
  for(int i=15;i>=0;--i){out[static_cast<std::size_t>(i)]=digits[hash&0xf];hash>>=4;}
  return out;
 }
};
}