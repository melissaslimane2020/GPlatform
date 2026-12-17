#include "GPlatform/Configuration/Configuration.hpp"
#include <cassert>
using namespace GPlatform::Configuration;
int main(){
 auto p=ConfigurationPath::Parse("graphics.vsync");assert(p&&p.Value().Segments().size()==2);
 ConfigurationService service;ConfigurationRule rule;rule.path=p.Value();rule.expected_type="boolean";assert(service.Define(rule));
 assert(service.Set(p.Value(),true));auto value=service.Get(p.Value());assert(value&&std::get<bool>(value->Data()));
 auto tx=service.BeginTransaction();tx.Set("audio.volume",0.75);assert(service.Commit(tx));assert(tx.Committed());
 ConfigurationSerializer serializer;auto snapshot=service.Snapshot();auto encoded=serializer.Serialize(snapshot.values);assert(encoded);
 ConfigurationDeserializer deserializer;auto decoded=deserializer.Deserialize(encoded.Value());assert(decoded&&decoded.Value().size()==2);
 return 0;
}

