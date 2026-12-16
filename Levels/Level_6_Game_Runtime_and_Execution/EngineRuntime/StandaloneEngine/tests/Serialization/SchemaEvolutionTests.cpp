#include "Engine/Serialization/SchemaRegistry.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>
using namespace Engine;
namespace {
using Bytes=std::vector<std::byte>;
Bytes bytes(std::string_view s){Bytes b;for(unsigned char c:s)b.push_back(static_cast<std::byte>(c));return b;}
std::string str(const Bytes& b){std::string s;for(auto x:b)s.push_back(static_cast<char>(std::to_integer<unsigned char>(x)));return s;}
void setup3(SchemaRegistry& r){
    assert(r.register_schema("test.record",3));
    assert(r.register_migration("test.record",1,2,[](std::span<const std::byte> in){auto b=Bytes(in.begin(),in.end());b.push_back(std::byte{'2'});return Result<Bytes>::success(std::move(b));}));
    assert(r.register_migration("test.record",2,3,[](std::span<const std::byte> in){auto b=Bytes(in.begin(),in.end());b.push_back(std::byte{'3'});return Result<Bytes>::success(std::move(b));}));
}
void unit(){
    SchemaRegistry r;setup3(r);assert(r.latest_version("test.record")==3);assert(r.supports_version("test.record",1));
    auto out=r.migrate("test.record",1,bytes("v"));assert(out&&str(out.value())=="v23");
    auto same=r.migrate("test.record",2,2,bytes("same"));assert(same&&str(same.value())=="same");
    assert(!r.register_migration("test.record",1,2,[](auto){return Result<Bytes>::success({});}));
    assert(!r.register_migration("test.record",3,4,[](auto){return Result<Bytes>::success({});}));
}
void integration(){
    SchemaRegistry r;setup3(r);auto archive=VersionedArchive::encode({"test.record",1,bytes("data")});
    auto restored=VersionedArchive::decode(archive,r);assert(restored&&restored.value().version==3&&str(restored.value().payload)=="data23");
    auto current=VersionedArchive::encode({"test.record",3,bytes("current")});auto no_op=VersionedArchive::decode(current,r);
    assert(no_op&&str(no_op.value().payload)=="current");
}
void concurrency(){
    SchemaRegistry r;setup3(r);std::atomic<bool> failed{false};std::vector<std::thread> workers;
    for(int i=0;i<8;++i)workers.emplace_back([&]{for(int n=0;n<4000;++n){auto x=r.migrate("test.record",1,bytes("x"));if(!x||str(x.value())!="x23"){failed=true;break;}}});
    for(auto& t:workers)t.join();assert(!failed.load());
}
void stress(){
    SchemaRegistry r;setup3(r);constexpr int n=25000;auto start=std::chrono::steady_clock::now();std::size_t total=0;
    for(int i=0;i<n;++i){auto x=r.migrate("test.record",1,bytes("payload"));assert(x);total+=x.value().size();}
    auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
    std::cout<<"migrations,output_bytes,elapsed_ns,migrations_per_second\n"<<n<<','<<total<<','<<ns<<','<<(ns?1.0e9*n/ns:0)<<'\n';
}
void recovery(){
    SchemaRegistry r;assert(r.register_schema("recover",3));
    assert(r.register_migration("recover",1,2,[](auto in){return Result<Bytes>::success(Bytes(in.begin(),in.end()));}));
    assert(r.register_migration("recover",2,3,[](auto)->Result<Bytes>{return Result<Bytes>::failure(ErrorCode::CorruptData,"injected failure");}));
    auto failed=r.migrate("recover",1,bytes("stable"));assert(!failed);
    auto unaffected=r.migrate("recover",1,2,bytes("stable"));assert(unaffected&&str(unaffected.value())=="stable");
}
void security(){
    SchemaRegistry r;assert(r.register_schema("secure",4));
    assert(r.register_migration("secure",1,2,[](auto in){return Result<Bytes>::success(Bytes(in.begin(),in.end()));}));
    assert(r.register_migration("secure",2,4,[](auto in){return Result<Bytes>::success(Bytes(in.begin(),in.end()));}));
    assert(r.register_migration("secure",1,3,[](auto in){return Result<Bytes>::success(Bytes(in.begin(),in.end()));}));
    assert(r.register_migration("secure",3,4,[](auto in){return Result<Bytes>::success(Bytes(in.begin(),in.end()));}));
    assert(!r.register_migration("secure",1,3,[](auto in){return Result<Bytes>::success(Bytes(in.begin(),in.end()));}));
    auto ambiguous=r.migrate("secure",1,4,bytes("x"));assert(!ambiguous&&ambiguous.error().code==ErrorCode::InvalidState);
    SchemaRegistry oversized;assert(oversized.register_schema("large",2));
    assert(oversized.register_migration("large",1,2,[](auto)->Result<Bytes>{return Result<Bytes>::success(Bytes(100,std::byte{1}));}));
    auto limited=oversized.migrate("large",1,bytes("x"),16);assert(!limited);
    SchemaRegistry throwing;assert(throwing.register_schema("throws",2));
    assert(throwing.register_migration("throws",1,2,[](auto)->Result<Bytes>{throw std::runtime_error("hostile callback");}));
    assert(!throwing.migrate("throws",1,bytes("x")));
    assert(!r.migrate("missing",1,bytes("x")));assert(!r.migrate("secure",0,bytes("x")));
}
}
int main(int argc,char**argv){
    assert(argc==2);std::string mode=argv[1];
    if(mode=="unit")unit();else if(mode=="integration")integration();else if(mode=="concurrency")concurrency();
    else if(mode=="stress")stress();else if(mode=="recovery")recovery();else if(mode=="security")security();else assert(false);
}
