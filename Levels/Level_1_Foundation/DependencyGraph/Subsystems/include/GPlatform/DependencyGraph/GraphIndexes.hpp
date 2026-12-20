#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>
namespace GPlatform::DependencyGraph {
class GraphIndexes final {
 std::uint64_t revision_{};
 std::map<std::string,std::vector<std::string>> outgoing_,incoming_,types_,contexts_,sources_;
 static const std::vector<std::string>& Lookup(const std::map<std::string,std::vector<std::string>>& index,const std::string& key){static const std::vector<std::string> empty;const auto found=index.find(key);return found==index.end()?empty:found->second;}
public:
 explicit GraphIndexes(std::uint64_t revision=0):revision_(revision){}
 std::uint64_t Revision()const noexcept{return revision_;}
 void AddAdjacency(const std::string& edge,const std::string& from,const std::string& to){outgoing_[from].push_back(edge);incoming_[to].push_back(edge);}
 void AddType(const std::string& edge,unsigned type){types_[std::to_string(type)].push_back(edge);}
 void AddSource(const std::string& edge,const std::string& source){if(!source.empty())sources_[source].push_back(edge);}
 void AddContext(const std::string& edge,const std::string& context){if(context.empty())return;auto& ids=contexts_[context];if(std::find(ids.begin(),ids.end(),edge)==ids.end())ids.push_back(edge);}
 const std::vector<std::string>& Outgoing(const std::string& node)const{return Lookup(outgoing_,node);}
 const std::vector<std::string>& Incoming(const std::string& node)const{return Lookup(incoming_,node);}
 const std::vector<std::string>& ByType(unsigned type)const{return Lookup(types_,std::to_string(type));}
 const std::vector<std::string>& BySource(const std::string& source)const{return Lookup(sources_,source);}
 const std::vector<std::string>& ByContext(const std::string& context)const{return Lookup(contexts_,context);}
 std::size_t ApproximateMemoryBytes()const noexcept{
  std::size_t total=0;const auto count=[&](const auto& index){for(const auto&[key,ids]:index){total+=key.capacity()+ids.capacity()*sizeof(std::string);for(const auto& id:ids)total+=id.capacity();}};
  count(outgoing_);count(incoming_);count(types_);count(contexts_);count(sources_);return total;
 }
 static std::string ContextKey(const std::string& project,const std::string& platform,const std::string& architecture,const std::string& configuration,const std::string& runtime){return project+"\x1f"+platform+"\x1f"+architecture+"\x1f"+configuration+"\x1f"+runtime;}
};
}