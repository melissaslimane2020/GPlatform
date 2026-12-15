#include "Engine/Serialization/UniversalSerializer.hpp"
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <type_traits>

namespace Engine::Serialization {
namespace {
enum : std::uint8_t { Null=0, False=1, True=2, Signed=3, Unsigned=4, Float=5, String=6, Bytes=7, Array=8, Object=9 };
struct Writer {
    std::vector<std::byte> out;
    const Limits& limits;
    bool append(std::byte b) { if(out.size()>=limits.max_total_bytes)return false; out.push_back(b); return true; }
    bool raw(const std::byte* p,std::size_t n) {
        if(n==0)return true;
        if(n>limits.max_total_bytes-out.size())return false;
        out.insert(out.end(),p,p+n); return true;
    }
    bool u64(std::uint64_t v) {
        for(unsigned i=0;i<8;++i) if(!append(static_cast<std::byte>((v>>(i*8))&0xff)))return false;
        return true;
    }
    bool length(std::size_t n) { return u64(static_cast<std::uint64_t>(n)); }
    Result<void> value(const Value& v,std::size_t depth) {
        if(depth>limits.max_depth)return Result<void>::failure(ErrorCode::InvalidArgument,"Serialization nesting limit exceeded");
        auto tag=[&](std::uint8_t t){return append(static_cast<std::byte>(t));};
        auto fail=[](){return Result<void>::failure(ErrorCode::InvalidArgument,"Serialized value exceeds configured limits or contains an unsupported number");};
        if(std::holds_alternative<std::monostate>(v.data)) return tag(Null)?Result<void>::success():fail();
        if(auto p=std::get_if<bool>(&v.data)) return tag(*p?True:False)?Result<void>::success():fail();
        if(auto p=std::get_if<std::int64_t>(&v.data)) return tag(Signed)&&u64(std::bit_cast<std::uint64_t>(*p))?Result<void>::success():fail();
        if(auto p=std::get_if<std::uint64_t>(&v.data)) return tag(Unsigned)&&u64(*p)?Result<void>::success():fail();
        if(auto p=std::get_if<double>(&v.data)) {
            if(!std::isfinite(*p))return fail();
            return tag(Float)&&u64(std::bit_cast<std::uint64_t>(*p))?Result<void>::success():fail();
        }
        if(auto p=std::get_if<std::string>(&v.data)) {
            if(p->size()>limits.max_string_bytes)return fail();
            return tag(String)&&length(p->size())&&raw(reinterpret_cast<const std::byte*>(p->data()),p->size())?Result<void>::success():fail();
        }
        if(auto p=std::get_if<Value::Bytes>(&v.data)) {
            if(p->size()>limits.max_total_bytes)return fail();
            return tag(Bytes)&&length(p->size())&&raw(p->data(),p->size())?Result<void>::success():fail();
        }
        if(auto p=std::get_if<Value::Array>(&v.data)) {
            if(p->size()>limits.max_container_items||!tag(Array)||!length(p->size()))return fail();
            for(const auto& item:*p){auto r=value(item,depth+1);if(!r)return r;} return Result<void>::success();
        }
        const auto& object=std::get<Value::Object>(v.data);
        if(object.size()>limits.max_container_items||!tag(Object)||!length(object.size()))return fail();
        for(const auto& [key,item]:object) {
            if(key.size()>limits.max_string_bytes)return fail();
            if(!tag(String)||!length(key.size())||!raw(reinterpret_cast<const std::byte*>(key.data()),key.size()))return fail();
            auto r=value(item,depth+1);if(!r)return r;
        }
        return Result<void>::success();
    }
};
struct Reader {
    std::span<const std::byte> in; std::size_t pos{0}; const Limits& limits;
    bool u8(std::uint8_t& v){if(pos>=in.size())return false;v=std::to_integer<std::uint8_t>(in[pos++]);return true;}
    bool u64(std::uint64_t& v){if(in.size()-pos<8)return false;v=0;for(unsigned i=0;i<8;++i)v|=std::uint64_t(std::to_integer<std::uint8_t>(in[pos++]))<<(i*8);return true;}
    bool take(std::size_t n,std::span<const std::byte>& s){if(n>in.size()-pos)return false;s=in.subspan(pos,n);pos+=n;return true;}
    Result<Value> value(std::size_t depth){
        if(depth>limits.max_depth)return Result<Value>::failure(ErrorCode::CorruptData,"Archive nesting limit exceeded");
        std::uint8_t t{};if(!u8(t))return Result<Value>::failure(ErrorCode::CorruptData,"Truncated value tag");
        std::uint64_t n{};std::span<const std::byte> bytes;
        switch(t){
        case Null:return Result<Value>::success(Value{});
        case False:return Result<Value>::success(Value{false});
        case True:return Result<Value>::success(Value{true});
        case Signed:if(!u64(n))break;return Result<Value>::success(Value{std::bit_cast<std::int64_t>(n)});
        case Unsigned:if(!u64(n))break;return Result<Value>::success(Value{n});
        case Float:if(!u64(n))break;{double d=std::bit_cast<double>(n);if(!std::isfinite(d))return Result<Value>::failure(ErrorCode::CorruptData,"Non-finite floating point value");return Result<Value>::success(Value{d});}
        case String:case Bytes:
            if(!u64(n)||n>limits.max_string_bytes||n>limits.max_total_bytes||!take(static_cast<std::size_t>(n),bytes))break;
            if(t==String)return Result<Value>::success(Value{bytes.empty()?std::string{}:std::string(reinterpret_cast<const char*>(bytes.data()),bytes.size())});
            return Result<Value>::success(Value{Value::Bytes(bytes.begin(),bytes.end())});
        case Array:{
            if(!u64(n)||n>limits.max_container_items)return Result<Value>::failure(ErrorCode::CorruptData,"Invalid array length");
            Value::Array a; a.reserve(static_cast<std::size_t>(n));
            for(std::uint64_t i=0;i<n;++i){auto x=value(depth+1);if(!x)return x;a.push_back(std::move(x.value()));}
            return Result<Value>::success(Value{std::move(a)});
        }
        case Object:{
            if(!u64(n)||n>limits.max_container_items)return Result<Value>::failure(ErrorCode::CorruptData,"Invalid object length");
            Value::Object o;
            for(std::uint64_t i=0;i<n;++i){
                std::uint8_t kt{};std::uint64_t len{};std::span<const std::byte> kb;
                if(!u8(kt)||kt!=String||!u64(len)||len>limits.max_string_bytes||!take(static_cast<std::size_t>(len),kb))
                    return Result<Value>::failure(ErrorCode::CorruptData,"Invalid object key");
                std::string key(reinterpret_cast<const char*>(kb.data()),kb.size());
                auto x=value(depth+1);if(!x)return x;
                if(!o.emplace(std::move(key),std::move(x.value())).second)
                    return Result<Value>::failure(ErrorCode::CorruptData,"Duplicate object key");
            }
            return Result<Value>::success(Value{std::move(o)});
        }
        default:return Result<Value>::failure(ErrorCode::CorruptData,"Unknown serialized value tag");
        }
        return Result<Value>::failure(ErrorCode::CorruptData,"Truncated or invalid serialized value");
    }
};
}
Result<std::vector<std::byte>> UniversalSerializer::encode(const Value& value,const Limits& limits){
    Writer w{{},limits};auto r=w.value(value,0);if(!r)return Result<std::vector<std::byte>>::failure(r.error());
    return Result<std::vector<std::byte>>::success(std::move(w.out));
}
Result<Value> UniversalSerializer::decode(std::span<const std::byte> bytes,const Limits& limits){
    if(bytes.size()>limits.max_total_bytes)return Result<Value>::failure(ErrorCode::CorruptData,"Archive exceeds configured byte limit");
    Reader r{bytes,0,limits};auto v=r.value(0);if(!v)return v;
    if(r.pos!=bytes.size())return Result<Value>::failure(ErrorCode::CorruptData,"Trailing bytes after serialized value");
    return v;
}
} // namespace Engine::Serialization
