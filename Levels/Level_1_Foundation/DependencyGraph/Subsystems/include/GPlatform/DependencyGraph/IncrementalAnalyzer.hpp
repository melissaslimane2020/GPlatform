#pragma once
#include "GraphAnalyzer.hpp"
#include "GraphFingerprint.hpp"
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace GPlatform::DependencyGraph {
struct IncrementalUpdateReport {
 GraphDifference difference;
 std::vector<std::string> invalidated_nodes;
 bool full_rebuild_required{false};
 std::string reason;
};
class IncrementalAnalyzer final {
 mutable std::mutex mutex_;
 std::string fingerprint_;
 std::map<std::string,std::vector<std::string>> ancestors_cache_,descendants_cache_;
 static std::set<std::string> Closure(const Snapshot& s,const std::set<std::string>& seeds){
  std::set<std::string> visited=seeds;std::vector<std::string> work(seeds.begin(),seeds.end());
  while(!work.empty()){auto id=work.back();work.pop_back();for(const auto* edge:s.Incoming(id))if(visited.insert(edge->from).second)work.push_back(edge->from);for(const auto* edge:s.Outgoing(id))if(visited.insert(edge->to).second)work.push_back(edge->to);}
  return visited;
 }
public:
 Result<IncrementalUpdateReport> Advance(const Snapshot& previous,const Snapshot& current);
 Result<std::vector<std::string>> Ancestors(const Snapshot& snapshot,const std::string& id);
 Result<std::vector<std::string>> Descendants(const Snapshot& snapshot,const std::string& id);
 void Clear();
};
}