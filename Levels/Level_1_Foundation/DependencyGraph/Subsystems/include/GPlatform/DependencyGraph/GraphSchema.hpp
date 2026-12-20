#pragma once
#include "Graph.hpp"
#include <map>
#include <set>
namespace GPlatform::DependencyGraph {
inline constexpr std::uint32_t GraphSchemaMajorVersion=1;
inline constexpr std::uint32_t GraphSchemaMinorVersion=0;
struct EntitySchema {
 std::string kind;
 std::uint32_t version{1};
 std::set<std::string> required_properties;
 std::set<std::string> allowed_properties;
 bool allow_unknown_properties{true};
};
struct RelationshipSchema {
 EdgeType type{EdgeType::Requires};
 std::uint32_t version{1};
 std::set<std::string> required_properties;
 std::set<std::string> allowed_properties;
 bool allow_unknown_properties{true};
};
class GraphSchemaRegistry final {
 std::map<std::string,EntitySchema> entities_;
 std::map<EdgeType,RelationshipSchema> relationships_;
public:
 Result<void> Register(EntitySchema schema){
  if(!detail::ValidId(schema.kind)||schema.version==0)return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Entity schema requires a valid kind and positive version",schema.kind));
  for(const auto& key:schema.required_properties)if(!detail::ValidId(key))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Entity schema has an invalid required property key",key));
  for(const auto& key:schema.allowed_properties)if(!detail::ValidId(key))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Entity schema has an invalid allowed property key",key));
  if(!schema.allow_unknown_properties)for(const auto& key:schema.required_properties)if(!schema.allowed_properties.contains(key))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Required entity property is absent from the allow-list",key));
  if(entities_.contains(schema.kind))return Result<void>::Failure(detail::MakeError(ErrorCode::AlreadyExists,"Entity schema already registered",schema.kind));
  entities_.emplace(schema.kind,std::move(schema));return Result<void>::Success();
 }
 Result<void> Register(RelationshipSchema schema){
  if(schema.version==0||static_cast<unsigned>(schema.type)>static_cast<unsigned>(EdgeType::Replaces))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Relationship schema requires a declared type and positive version"));
  for(const auto& key:schema.required_properties)if(!detail::ValidId(key))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Relationship schema has an invalid required property key",key));
  for(const auto& key:schema.allowed_properties)if(!detail::ValidId(key))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Relationship schema has an invalid allowed property key",key));
  if(!schema.allow_unknown_properties)for(const auto& key:schema.required_properties)if(!schema.allowed_properties.contains(key))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Required relationship property is absent from the allow-list",key));
  if(relationships_.contains(schema.type))return Result<void>::Failure(detail::MakeError(ErrorCode::AlreadyExists,"Relationship schema already registered"));
  relationships_.emplace(schema.type,std::move(schema));return Result<void>::Success();
 }
 std::vector<Diagnostic> Validate(const Snapshot& snapshot)const{
  std::vector<Diagnostic> diagnostics;
  const auto add=[&](std::string code,std::string message,std::string subject,std::vector<std::string> evidence){
   Diagnostic d;d.code=std::move(code);d.id=Diagnostic::StableId(d.code,subject);d.message=std::move(message);d.subject_id=subject;d.evidence_ids=std::move(evidence);d.severity=DiagnosticSeverity::Error;diagnostics.push_back(std::move(d));
  };
  for(const auto&[id,node]:snapshot.Nodes())if(auto schema=entities_.find(node.kind);schema!=entities_.end()){
   for(const auto& key:schema->second.required_properties)if(!node.properties.contains(key))add("schema.node.required-property","Required property missing: "+key,id,{id});
   if(!schema->second.allow_unknown_properties)for(const auto&[key,_]:node.properties)if(!schema->second.allowed_properties.contains(key))add("schema.node.unknown-property","Property is not allowed by entity schema: "+key,id,{id});
  }
  for(const auto&[id,edge]:snapshot.Edges())if(auto schema=relationships_.find(edge.type);schema!=relationships_.end()){
   for(const auto& key:schema->second.required_properties)if(!edge.properties.contains(key))add("schema.edge.required-property","Required relationship property missing: "+key,id,{id,edge.from,edge.to});
   if(!schema->second.allow_unknown_properties)for(const auto&[key,_]:edge.properties)if(!schema->second.allowed_properties.contains(key))add("schema.edge.unknown-property","Relationship property is not allowed by schema: "+key,id,{id});
  }
  return diagnostics;
 }
};
}