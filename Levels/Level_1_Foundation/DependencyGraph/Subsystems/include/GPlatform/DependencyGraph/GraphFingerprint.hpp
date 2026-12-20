#pragma once
#include "Graph.hpp"
#include "DependencyResolver.hpp"
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>

namespace GPlatform::DependencyGraph {
class GraphFingerprint final {
 static void Add(std::uint64_t& hash,std::string_view value){const std::uint64_t size=value.size();for(unsigned i=0;i<8;++i){hash^=static_cast<unsigned char>((size>>(i*8))&0xff);hash*=1099511628211ull;}for(unsigned char ch:value){hash^=ch;hash*=1099511628211ull;}}
 static void Add(std::uint64_t& hash,std::uint64_t value){for(unsigned i=0;i<8;++i){hash^=static_cast<unsigned char>((value>>(i*8))&0xff);hash*=1099511628211ull;}}
 static void AddSource(std::uint64_t& h,const Source& s){Add(h,s.system);Add(h,s.record_id);Add(h,s.revision);Add(h,s.fingerprint);Add(h,s.captured_at_utc);Add(h,s.entity_uri);Add(h,static_cast<std::uint64_t>(s.trust));Add(h,static_cast<std::uint64_t>(s.status));}
 static void AddScope(std::uint64_t& h,const ConstraintScope& s){Add(h,s.project);Add(h,s.platform);Add(h,s.architecture);Add(h,s.build_configuration);Add(h,s.runtime_environment);Add(h,s.features.size());for(const auto& f:s.features)Add(h,f);}
 static void AddConstraint(std::uint64_t& h,const Constraint& c){Add(h,c.id);Add(h,static_cast<std::uint64_t>(c.type));Add(h,c.expected);Add(h,c.target_node);Add(h,c.explanation);Add(h,c.property_key);AddScope(h,c.scope);}
 static void AddConstraints(std::uint64_t& h,const std::vector<Constraint>& values){std::vector<const Constraint*> ordered;ordered.reserve(values.size());for(const auto& value:values)ordered.push_back(&value);std::sort(ordered.begin(),ordered.end(),[](const auto* a,const auto* b){return a->id<b->id;});Add(h,ordered.size());for(const auto* value:ordered)AddConstraint(h,*value);}
public:
 static std::string Compute(const Snapshot& s,std::string_view schema_version="1",std::string_view policy_version="1"){
  std::uint64_t hash=14695981039346656037ull;Add(hash,std::string_view("GPlatform.DependencyGraph.Fingerprint.v1"));Add(hash,schema_version);Add(hash,policy_version);
  const auto& c=s.GetContext();Add(hash,c.project);Add(hash,c.platform);Add(hash,c.architecture);Add(hash,c.build_configuration);Add(hash,c.runtime_environment);Add(hash,c.features.size());for(const auto& f:c.features)Add(hash,f);Add(hash,c.properties.size());for(const auto&[k,v]:c.properties){Add(hash,k);Add(hash,v);}Add(hash,c.capabilities.size());for(const auto& v:c.capabilities)Add(hash,v);
  Add(hash,s.Nodes().size());for(const auto&[id,n]:s.Nodes()){Add(hash,id);Add(hash,n.kind);Add(hash,n.label);Add(hash,n.version);AddSource(hash,n.source);Add(hash,n.properties.size());for(const auto&[k,v]:n.properties){Add(hash,k);Add(hash,v);}AddConstraints(hash,n.constraints);}
  Add(hash,s.Edges().size());for(const auto&[id,e]:s.Edges()){Add(hash,id);Add(hash,e.from);Add(hash,e.to);Add(hash,static_cast<std::uint64_t>(e.type));AddSource(hash,e.source);Add(hash,e.reason);Add(hash,e.properties.size());for(const auto&[k,v]:e.properties){Add(hash,k);Add(hash,v);}AddConstraints(hash,e.constraints);}
  std::ostringstream out;out<<"gpf1-"<<std::hex<<std::setfill('0')<<std::setw(16)<<hash;return out.str();
 }
 static std::string Compute(const Snapshot& s,const ResolutionPolicy& policy,std::string_view schema_version="1",std::string_view policy_version="1"){
  std::uint64_t hash=14695981039346656037ull;Add(hash,std::string_view("GPlatform.DependencyGraph.ResolutionFingerprint.v1"));
  Add(hash,Compute(s,schema_version,policy_version));Add(hash,static_cast<std::uint64_t>(policy.preference));
  Add(hash,static_cast<std::uint64_t>(policy.include_optional?1:0));Add(hash,static_cast<std::uint64_t>(policy.maximum_search_states));
  Add(hash,policy.priority_property);Add(hash,policy.preferred_sources.size());for(const auto& source:policy.preferred_sources)Add(hash,source);
  std::ostringstream out;out<<"gpr1-"<<std::hex<<std::setfill('0')<<std::setw(16)<<hash;return out.str();
 }
};
}