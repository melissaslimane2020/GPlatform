#include "Engine/Serialization/UniversalSerializer.hpp"
#include <bit>
#include <cmath>
#include <limits>
#include <new>
#include <stdexcept>
namespace Engine::Serialization {
namespace {
enum : std::uint8_t { Null=0, False=1, True=2, Signed=3, Unsigned=4, Float=5, String=6, Bytes=7, Array=8, Object=9 };
struct Writer {
    std::vector<std::byte> out;
    const Limits& limits;
    std::size_t values{0}, string_bytes{0};
    bool append(std::byte b) { if(out.size()>=limits.max_total_bytes)return false; out.push_back(b); return true; }
    bool raw(const std::byte* p,std::size_t n) {
        if(n==0)return true;
        if(out.size()>limits.max_total_bytes||n>limits.max_total_bytes-out.size())return false;
        out.insert(out.end(),p,p+n); return true;
    }
    bool u64(std::uint64_t v) { for(unsigned i=0;i<8;++i)if(!append(static_cast<std::byte>((v>>(i*8))&0xff)))return false;return true; }
    bool length(std::size_t n) { return u64(static_cast<std::uint64_t>(n)); }
    bool account_string(std::size_t n) {
        if(n>limits.max_string_bytes||string_bytes>limits.max_total_string_bytes||n>limits.max_total_string_bytes-string_bytes)return false;
        string_bytes+=n;return true;
    }
    Result<void> value(const Value& v,std::size_t depth) {
        if(depth>limits.max_depth)return Result<void>::failure(ErrorCode::InvalidArgument,"Serialization nesting limit exceeded");
        if(values>=limits.max_total_values)return Result<void>::failure(ErrorCode::InvalidArgument,"Serialization value-count limit exceeded");
        ++values;
        auto tag=[&](std::uint8_t t){return append(static_cast<std::byte>(t));};
        auto fail=[](){return Result<void>::failure(ErrorCode::InvalidArgument,"Serialized value exceeds configured limits or contains an unsupported number");};
        if(std::holds_alternative<std::monostate>(v.data))return tag(Null)?Result<void>::success():fail();
        if(auto p=std::get_if<bool>(&v.data))return tag(*p?True:False)?Result<void>::success():fail();
        if(auto p=std::get_if<std::int64_t>(&v.data))return tag(Signed)&&u64(std::bit_cast<std::uint64_t>(*p))?Result<void>::success():fail();
        if(auto p=std::get_if<std::uint64_t>(&v.data))return tag(Unsigned)&&u64(*p)?Result<void>::success():fail();
        if(auto p=std::get_if<double>(&v.data)){if(!std::isfinite(*p))return fail();return tag(Float)&&u64(std::bit_cast<std::uint64_t>(*p))?Result<void>::success():fail();}
        if(auto p=std::get_if<std::string>(&v.data)){
            if(!account_string(p->size()))return fail();
            return tag(String)&&length(p->size())&&raw(reinterpret_cast<const std::byte*>(p->data()),p->size())?Result<void>::success():fail();
        }
        if(auto p=std::get_if<Value::Bytes>(&v.data)){
            if(p->size()>limits.max_string_bytes)return fail();
            return tag(Bytes)&&length(p->size())&&raw(p->data(),p->size())?Result<void>::success():fail();
        }
        if(auto p=std::get_if<Value::Array>(&v.data)){
            if(p->size()>limits.max_container_items||!tag(Array)||!length(p->size()))return fail();
            for(const auto& item:*p){auto r=value(item,depth+1);if(!r)return r;}return Result<void>::success();
        }
        const auto& object=std::get<Value::Object>(v.data);
        if(object.size()>limits.max_container_items||!tag(Object)||!length(object.size()))return fail();
        for(const auto& [key,item]:object){
            if(!account_string(key.size())||!tag(String)||!length(key.size())||!raw(reinterpret_cast<const std::byte*>(key.data()),key.size()))return fail();
            auto r=value(item,depth+1);if(!r)return r;
        }
        return Result<void>::success();
    }
};
struct Reader {
    std::span<const std::byte> in;std::size_t pos{0};const Limits& limits;
    std::size_t values{0},string_bytes{0};
    bool u8(std::uint8_t& v){if(pos>=in.size())return false;v=std::to_integer<std::uint8_t>(in[pos++]);return true;}
    bool u64(std::uint64_t& v){if(in.size()-pos<8)return false;v=0;for(unsigned i=0;i<8;++i)v|=std::uint64_t(std::to_integer<std::uint8_t>(in[pos++]))<<(i*8);return true;}
    bool take(std::size_t n,std::span<const std::byte>& s){if(n>in.size()-pos)return false;s=in.subspan(pos,n);pos+=n;return true;}
    bool account_string(std::uint64_t n){
        if(n>limits.max_string_bytes||n>std::numeric_limits<std::size_t>::max()||string_bytes>limits.max_total_string_bytes||static_cast<std::size_t>(n)>limits.max_total_string_bytes-string_bytes)return false;
        string_bytes+=static_cast<std::size_t>(n);return true;
    }
    Result<Value> value(std::size_t depth){
        if(depth>limits.max_depth)return Result<Value>::failure(ErrorCode::CorruptData,"Archive nesting limit exceeded");
        if(values>=limits.max_total_values)return Result<Value>::failure(ErrorCode::CorruptData,"Archive value-count limit exceeded");
        ++values;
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
            if(!u64(n)||n>limits.max_total_bytes||n>std::numeric_limits<std::size_t>::max())break;
            if(t==String&&!account_string(n))return Result<Value>::failure(ErrorCode::CorruptData,"Aggregate string-byte limit exceeded");
            if(t==Bytes&&n>limits.max_string_bytes)break;
            if(!take(static_cast<std::size_t>(n),bytes))break;
            if(t==String){std::string s;if(!bytes.empty())s.assign(reinterpret_cast<const char*>(bytes.data()),bytes.size());return Result<Value>::success(Value{std::move(s)});}
            return Result<Value>::success(Value{Value::Bytes(bytes.begin(),bytes.end())});
        case Array:{
            if(!u64(n)||n>limits.max_container_items||n>limits.max_total_values-values)return Result<Value>::failure(ErrorCode::CorruptData,"Invalid or excessive array length");
            Value::Array a;a.reserve(static_cast<std::size_t>(n));
            for(std::uint64_t i=0;i<n;++i){auto x=value(depth+1);if(!x)return x;a.push_back(std::move(x.value()));}
            return Result<Value>::success(Value{std::move(a)});
        }
        case Object:{
            if(!u64(n)||n>limits.max_container_items||n>limits.max_total_values-values)return Result<Value>::failure(ErrorCode::CorruptData,"Invalid or excessive object length");
            Value::Object o;std::string previous;bool first=true;
            for(std::uint64_t i=0;i<n;++i){
                std::uint8_t kt{};std::uint64_t len{};std::span<const std::byte> kb;
                if(!u8(kt)||kt!=String||!u64(len)||!account_string(len)||!take(static_cast<std::size_t>(len),kb))
                    return Result<Value>::failure(ErrorCode::CorruptData,"Invalid object key or aggregate string-byte limit exceeded");
                std::string key;if(!kb.empty())key.assign(reinterpret_cast<const char*>(kb.data()),kb.size());
                if(!first&&!(previous<key))return Result<Value>::failure(ErrorCode::CorruptData,"Object keys are not in strict canonical order");
                first=false;previous=key;
                auto x=value(depth+1);if(!x)return x;
                if(!o.emplace(std::move(key),std::move(x.value())).second)return Result<Value>::failure(ErrorCode::CorruptData,"Duplicate object key");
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
    try{Writer w{{},limits};auto r=w.value(value,0);if(!r)return Result<std::vector<std::byte>>::failure(r.error());return Result<std::vector<std::byte>>::success(std::move(w.out));}
    catch(const std::bad_alloc&){return Result<std::vector<std::byte>>::failure(ErrorCode::Internal,"Insufficient memory while encoding value");}
    catch(const std::length_error&){return Result<std::vector<std::byte>>::failure(ErrorCode::InvalidArgument,"Encoding allocation exceeds container limits");}
}
Result<Value> UniversalSerializer::decode(std::span<const std::byte> bytes,const Limits& limits){
    if(bytes.size()>limits.max_total_bytes)return Result<Value>::failure(ErrorCode::CorruptData,"Archive exceeds configured byte limit");
    try{Reader r{bytes,0,limits};auto v=r.value(0);if(!v)return v;if(r.pos!=bytes.size())return Result<Value>::failure(ErrorCode::CorruptData,"Trailing bytes after serialized value");return v;}
    catch(const std::bad_alloc&){return Result<Value>::failure(ErrorCode::Internal,"Insufficient memory while decoding archive");}
    catch(const std::length_error&){return Result<Value>::failure(ErrorCode::CorruptData,"Decoded allocation exceeds container limits");}
}
} // namespace Engine::Serialization
