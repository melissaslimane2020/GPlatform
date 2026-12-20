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
 Result<IncrementalUpdateReport> Advance(const Snapshot& previous,const Snapshot& current){
  std::lock_guard lock(mutex_);IncrementalUpdateReport report;report.difference=GraphAnalyzer::Compare(previous,current);
  if(report.difference.Empty()){fingerprint_=GraphFingerprint::Compute(current);return Result<IncrementalUpdateReport>::Success(std::move(report));}
  std::set<std::string> seeds(report.difference.added_nodes.begin(),report.difference.added_nodes.end());
  seeds.insert(report.difference.removed_nodes.begin(),report.difference.removed_nodes.end());seeds.insert(report.difference.changed_nodes.begin(),report.difference.changed_nodes.end());
  auto collectEndpoints=[&](const Snapshot& s,const std::vector<std::string>& ids){for(const auto& id:ids)if(const auto* e=s.FindEdge(id)){seeds.insert(e->from);seeds.insert(e->to);}};
  collectEndpoints(previous,report.difference.added_edges);collectEndpoints(current,report.difference.added_edges);
  collectEndpoints(previous,report.difference.removed_edges);collectEndpoints(current,report.difference.removed_edges);
  collectEndpoints(previous,report.difference.changed_edges);collectEndpoints(current,report.difference.changed_edges);
  if(report.difference.context_changed){report.full_rebuild_required=true;report.reason="Graph context changed; all context-dependent analyses must be rebuilt.";}
  else{
   auto affected=Closure(previous,seeds);auto now=Closure(current,seeds);affected.insert(now.begin(),now.end());
   report.invalidated_nodes.assign(affected.begin(),affected.end());
   const auto total=(std::max)(previous.Nodes().size(),current.Nodes().size());
   if(total>0&&affected.size()*2>total){report.full_rebuild_required=true;report.reason="Affected region exceeds half of the graph; full analysis is safer.";}
  }
  if(report.full_rebuild_required){ancestors_cache_.clear();descendants_cache_.clear();if(report.invalidated_nodes.empty())for(const auto&[id,_]:current.Nodes())report.invalidated_nodes.push_back(id);}
  else{
   for(const auto& id:report.invalidated_nodes){ancestors_cache_.erase(id);descendants_cache_.erase(id);}
  }
  fingerprint_=GraphFingerprint::Compute(current);return Result<IncrementalUpdateReport>::Success(std::move(report));
 }
 Result<std::vector<std::string>> Ancestors(const Snapshot& snapshot,const std::string& id){
  std::lock_guard lock(mutex_);const auto currentFingerprint=GraphFingerprint::Compute(snapshot);if(fingerprint_!=currentFingerprint){ancestors_cache_.clear();descendants_cache_.clear();fingerprint_=currentFingerprint;}if(!snapshot.FindNode(id))return Result<std::vector<std::string>>::Failure(detail::MakeError(ErrorCode::NotFound,"Node not found",id));
  auto found=ancestors_cache_.find(id);if(found!=ancestors_cache_.end())return Result<std::vector<std::string>>::Success(found->second);
  auto computed=GraphAnalyzer::Ancestors(snapshot,id);if(computed)ancestors_cache_[id]=computed.Value();return computed;
 }
 Result<std::vector<std::string>> Descendants(const Snapshot& snapshot,const std::string& id){
  std::lock_guard lock(mutex_);const auto currentFingerprint=GraphFingerprint::Compute(snapshot);if(fingerprint_!=currentFingerprint){ancestors_cache_.clear();descendants_cache_.clear();fingerprint_=currentFingerprint;}if(!snapshot.FindNode(id))return Result<std::vector<std::string>>::Failure(detail::MakeError(ErrorCode::NotFound,"Node not found",id));
  auto found=descendants_cache_.find(id);if(found!=descendants_cache_.end())return Result<std::vector<std::string>>::Success(found->second);
  auto computed=GraphAnalyzer::Descendants(snapshot,id);if(computed)descendants_cache_[id]=computed.Value();return computed;
 }
 void Clear(){std::lock_guard lock(mutex_);fingerprint_.clear();ancestors_cache_.clear();descendants_cache_.clear();}
};
}