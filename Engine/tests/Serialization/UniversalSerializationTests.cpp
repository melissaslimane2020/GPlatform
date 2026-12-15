#include "Engine/Serialization/UniversalSerializer.hpp"
#include "Engine/Serialization/SchemaRegistry.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <limits>
#include <thread>
#include <vector>
using namespace Engine;
using namespace Engine::Serialization;
namespace {
Value sample(){
    Value::Object o;
    o.emplace("name",std::string("GPlatform"));o.emplace("revision",std::uint64_t(14));o.emplace("enabled",true);
    o.emplace("ratio",1.25);o.emplace("nothing",Value{});o.emplace("bytes",Value::Bytes{std::byte{0},std::byte{0xff}});
    o.emplace("items",Value::Array{Value{std::int64_t(-7)},Value{std::string("face")},Value{false}});
    return Value{std::move(o)};
}
void unit(){
    auto a=UniversalSerializer::encode(sample());assert(a);auto b=UniversalSerializer::encode(sample());assert(b&&a.value()==b.value());
    auto decoded=UniversalSerializer::decode(a.value());assert(decoded);auto round=UniversalSerializer::encode(decoded.value());assert(round&&round.value()==a.value());
    auto empty=UniversalSerializer::encode(Value{std::string{}});assert(empty&&UniversalSerializer::decode(empty.value()));
}
void integration(){
    SchemaRegistry registry;assert(registry.register_schema("engine.object",1));auto payload=UniversalSerializer::encode(sample());assert(payload);
    auto envelope=VersionedArchive::encode({"engine.object",1,payload.value()});auto restored=VersionedArchive::decode(envelope,registry);assert(restored);
    auto value=UniversalSerializer::decode(restored.value().payload);assert(value);assert(UniversalSerializer::encode(value.value()).value()==payload.value());
    assert(!registry.register_schema("engine.object",1));
}
void concurrency(){
    auto v=sample();std::atomic<bool> failed{false};std::vector<std::thread> threads;
    for(int t=0;t<8;++t)threads.emplace_back([&]{for(int i=0;i<3000;++i){auto e=UniversalSerializer::encode(v);if(!e){failed=true;break;}auto d=UniversalSerializer::decode(e.value());if(!d){failed=true;break;}}});
    for(auto& t:threads)t.join();assert(!failed.load());
}
void stress(){
    auto v=sample();constexpr int count=20000;std::size_t total=0;auto start=std::chrono::steady_clock::now();
    for(int i=0;i<count;++i){auto e=UniversalSerializer::encode(v);assert(e);total+=e.value().size();auto d=UniversalSerializer::decode(e.value());assert(d);}
    auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
    std::cout<<"roundtrips,bytes,elapsed_ns,roundtrips_per_second\n"<<count<<','<<total<<','<<ns<<','<<(ns?1.0e9*count/ns:0)<<'\n';
}
void recovery(){
    auto encoded=UniversalSerializer::encode(sample());assert(encoded);auto truncated=encoded.value();truncated.pop_back();assert(!UniversalSerializer::decode(truncated));
    auto trailing=encoded.value();trailing.push_back(std::byte{0});assert(!UniversalSerializer::decode(trailing));assert(UniversalSerializer::decode(encoded.value()));
}
void security(){
    Limits limits;limits.max_total_bytes=32;assert(!UniversalSerializer::encode(sample(),limits));
    limits=Limits{};limits.max_depth=1;Value deep{Value::Array{Value{Value::Array{Value{std::int64_t(1)}}}}};assert(!UniversalSerializer::encode(deep,limits));
    assert(!UniversalSerializer::encode(Value{std::numeric_limits<double>::infinity()}));
    limits=Limits{};limits.max_total_values=3;Value many{Value::Array{Value{std::int64_t(1)},Value{std::int64_t(2)},Value{std::int64_t(3)}}};
    assert(!UniversalSerializer::encode(many,limits));auto many_wire=UniversalSerializer::encode(many);assert(many_wire&&!UniversalSerializer::decode(many_wire.value(),limits));
    limits=Limits{};limits.max_total_string_bytes=4;Value strings{Value::Array{Value{std::string("abc")},Value{std::string("de")}}};
    assert(!UniversalSerializer::encode(strings,limits));auto strings_wire=UniversalSerializer::encode(strings);assert(strings_wire&&!UniversalSerializer::decode(strings_wire.value(),limits));
    auto object_wire=[](const std::string& first,const std::string& second){
        std::vector<std::byte> wire{std::byte{9}};auto append64=[&](std::uint64_t n){for(unsigned i=0;i<8;++i)wire.push_back(static_cast<std::byte>((n>>(8*i))&255));};
        append64(2);for(const auto& key:{first,second}){wire.push_back(std::byte{6});append64(key.size());for(unsigned char ch:key)wire.push_back(static_cast<std::byte>(ch));wire.push_back(std::byte{2});}return wire;
    };
    assert(!UniversalSerializer::decode(object_wire("x","x")));assert(!UniversalSerializer::decode(object_wire("z","a")));
    assert(!UniversalSerializer::decode(std::vector<std::byte>{std::byte{0xff}}));
    std::vector<std::byte> oversized{std::byte{8}};for(unsigned i=0;i<8;++i)oversized.push_back(std::byte{0xff});
    limits=Limits{};limits.max_container_items=8;assert(!UniversalSerializer::decode(oversized,limits));
}
}
int main(int argc,char**argv){
    assert(argc==2);std::string mode=argv[1];
    if(mode=="unit")unit();else if(mode=="integration")integration();else if(mode=="concurrency")concurrency();
    else if(mode=="stress")stress();else if(mode=="recovery")recovery();else if(mode=="security")security();else assert(false);
}
