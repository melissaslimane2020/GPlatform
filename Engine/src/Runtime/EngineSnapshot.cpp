#include "Engine/Runtime/Engine.hpp"
#include "Engine/Recovery/CrashRecoveryStore.hpp"
#include <cmath>
#include <limits>
#include <map>
#include <string>
namespace Engine {
namespace {
using Serialization::Value;using Object=Value::Object;using Array=Value::Array;
const Value* field(const Object& o,const char* key){auto i=o.find(key);return i==o.end()?nullptr:&i->second;}
template<class T> bool number(const Value* v,T& out){if(!v)return false;if constexpr(std::is_same_v<T,bool>){auto p=std::get_if<bool>(&v->data);if(!p)return false;out=*p;return true;}else if constexpr(std::is_unsigned_v<T>){auto p=std::get_if<std::uint64_t>(&v->data);if(!p||*p>std::numeric_limits<T>::max())return false;out=static_cast<T>(*p);return true;}else{auto p=std::get_if<std::int64_t>(&v->data);if(!p||*p<0||static_cast<std::uint64_t>(*p)>std::numeric_limits<T>::max())return false;out=static_cast<T>(*p);return true;}}
bool string_value(const Value* v,std::string& out){if(!v)return false;auto p=std::get_if<std::string>(&v->data);if(!p)return false;out=*p;return true;}
constexpr std::string_view SnapshotKey="engine.runtime.snapshot.v1";
}
Result<std::vector<std::byte>> EngineSnapshotCodec::encode(const EngineRuntimeSnapshot& s){
 if(s.version!=EngineRuntimeSnapshot::CurrentVersion||!s.tick_rate_numerator||!s.tick_rate_denominator||static_cast<unsigned>(s.fault_policy)>1||s.subsystems.size()>65536||s.faults.size()>256)return Result<std::vector<std::byte>>::failure(ErrorCode::InvalidArgument,"Invalid runtime snapshot metadata");
 Array systems;systems.reserve(s.subsystems.size());
 for(const auto& x:s.subsystems){if(x.name.empty()||x.name.size()>128||static_cast<unsigned>(x.health)>3)return Result<std::vector<std::byte>>::failure(ErrorCode::InvalidArgument,"Invalid subsystem snapshot entry");Object o;o.emplace("name",Value{x.name});o.emplace("health",Value{static_cast<std::uint64_t>(x.health)});o.emplace("state",x.state);systems.emplace_back(std::move(o));}
 Array faults;faults.reserve(s.faults.size());
 for(const auto& f:s.faults){if(f.subsystem.size()>128||f.error.message.size()>4096||f.error.context.size()>4096||static_cast<unsigned>(f.error.code)>static_cast<unsigned>(ErrorCode::Internal))return Result<std::vector<std::byte>>::failure(ErrorCode::InvalidArgument,"Invalid fault record in snapshot");Object o;o.emplace("subsystem",Value{f.subsystem});o.emplace("code",Value{static_cast<std::uint64_t>(f.error.code)});o.emplace("message",Value{f.error.message});o.emplace("context",Value{f.error.context});o.emplace("tick",Value{f.tick});faults.emplace_back(std::move(o));}
 Object root;root.emplace("version",Value{static_cast<std::uint64_t>(s.version)});root.emplace("tick",Value{s.tick_count});root.emplace("deterministic",Value{s.deterministic});root.emplace("rate_num",Value{static_cast<std::uint64_t>(s.tick_rate_numerator)});root.emplace("rate_den",Value{static_cast<std::uint64_t>(s.tick_rate_denominator)});root.emplace("rng",Value{s.rng_state});root.emplace("fault_policy",Value{static_cast<std::uint64_t>(s.fault_policy)});root.emplace("subsystems",Value{std::move(systems)});root.emplace("faults",Value{std::move(faults)});
 return Serialization::UniversalSerializer::encode(Value{std::move(root)});
}
Result<EngineRuntimeSnapshot> EngineSnapshotCodec::decode(std::span<const std::byte> bytes){
 auto d=Serialization::UniversalSerializer::decode(bytes);if(!d)return Result<EngineRuntimeSnapshot>::failure(d.error());auto root=std::get_if<Object>(&d.value().data);if(!root)return Result<EngineRuntimeSnapshot>::failure(ErrorCode::CorruptData,"Snapshot root is not an object");
 EngineRuntimeSnapshot s;std::uint64_t version{},policy{};
 if(!number(field(*root,"version"),version)||version!=EngineRuntimeSnapshot::CurrentVersion||!number(field(*root,"tick"),s.tick_count)||!number(field(*root,"deterministic"),s.deterministic)||!number(field(*root,"rate_num"),s.tick_rate_numerator)||!number(field(*root,"rate_den"),s.tick_rate_denominator)||!number(field(*root,"rng"),s.rng_state)||!number(field(*root,"fault_policy"),policy)||!s.tick_rate_numerator||!s.tick_rate_denominator||policy>1)return Result<EngineRuntimeSnapshot>::failure(ErrorCode::CorruptData,"Snapshot metadata is missing or invalid");
 s.version=static_cast<std::uint32_t>(version);s.fault_policy=static_cast<FaultIsolationPolicy>(policy);
 auto sv=field(*root,"subsystems");auto systems=sv?std::get_if<Array>(&sv->data):nullptr;auto fv=field(*root,"faults");auto faults=fv?std::get_if<Array>(&fv->data):nullptr;
 if(!systems||!faults||systems->size()>65536||faults->size()>256)return Result<EngineRuntimeSnapshot>::failure(ErrorCode::CorruptData,"Snapshot subsystem or fault list is invalid");
 for(const auto& v:*systems){auto o=std::get_if<Object>(&v.data);if(!o)return Result<EngineRuntimeSnapshot>::failure(ErrorCode::CorruptData,"Subsystem entry is not an object");SubsystemSnapshot x;std::uint64_t health{};auto state=field(*o,"state");if(!string_value(field(*o,"name"),x.name)||x.name.empty()||x.name.size()>128||!number(field(*o,"health"),health)||health>3||!state)return Result<EngineRuntimeSnapshot>::failure(ErrorCode::CorruptData,"Subsystem entry is incomplete");x.health=static_cast<SubsystemHealth>(health);x.state=*state;s.subsystems.push_back(std::move(x));}
 for(const auto& v:*faults){auto o=std::get_if<Object>(&v.data);if(!o)return Result<EngineRuntimeSnapshot>::failure(ErrorCode::CorruptData,"Fault entry is not an object");SubsystemFault f;std::uint64_t code{};if(!string_value(field(*o,"subsystem"),f.subsystem)||f.subsystem.size()>128||!number(field(*o,"code"),code)||code>static_cast<unsigned>(ErrorCode::Internal)||!string_value(field(*o,"message"),f.error.message)||f.error.message.size()>4096||!string_value(field(*o,"context"),f.error.context)||f.error.context.size()>4096||!number(field(*o,"tick"),f.tick))return Result<EngineRuntimeSnapshot>::failure(ErrorCode::CorruptData,"Fault entry is incomplete");f.error.code=static_cast<ErrorCode>(code);s.faults.push_back(std::move(f));}
 return Result<EngineRuntimeSnapshot>::success(std::move(s));
}
Result<void> EngineSnapshotStore::save(const std::filesystem::path& p,const EngineRuntimeSnapshot& s){auto b=EngineSnapshotCodec::encode(s);if(!b)return Result<void>::failure(b.error());CrashRecoveryOptions o;o.maximum_value_bytes=64u*1024u*1024u;o.maximum_record_bytes=64u*1024u*1024u+8192u;CrashRecoveryStore store(p,o);auto r=store.recover();if(!r)return Result<void>::failure(r.error());return store.put(SnapshotKey,b.value());}
Result<EngineRuntimeSnapshot> EngineSnapshotStore::load(const std::filesystem::path& p){CrashRecoveryOptions o;o.maximum_value_bytes=64u*1024u*1024u;o.maximum_record_bytes=64u*1024u*1024u+8192u;CrashRecoveryStore store(p,o);auto r=store.recover();if(!r)return Result<EngineRuntimeSnapshot>::failure(r.error());auto v=store.get(SnapshotKey);if(!v)return Result<EngineRuntimeSnapshot>::failure(v.error());if(!v.value())return Result<EngineRuntimeSnapshot>::failure(ErrorCode::NotFound,"No engine snapshot exists",p.string());return EngineSnapshotCodec::decode(*v.value());}
}
