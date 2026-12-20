#pragma once
#include "DistributedEventProtocol.hpp"
#include "../EventId.hpp"
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>
namespace GPlatform::Events::Distributed {
struct EventEnvelope {
 EventId id{};std::uint64_t sequence=0,correlationId=0,causationId=0;
 std::uint32_t schemaVersion=1;std::int64_t createdAtUnixMs=0,publishedAtUnixMs=0;
 std::uint8_t traceFlags=0,priority=0,classification=1;
 std::string type,source,producerId,tenantId,workspaceId,channel,partitionKey,idempotencyKey,traceIdHex,spanId,parentSpanId;
 std::vector<std::byte> payload;std::string projectId;
};
namespace detail {
inline void Put(std::vector<std::byte>&out,std::uint64_t v,unsigned n){for(unsigned i=0;i<n;++i)out.push_back(static_cast<std::byte>((v>>(8*i))&255));}
inline bool Get(std::span<const std::byte>in,std::size_t&pos,std::uint64_t&v,unsigned n){if(pos+n>in.size())return false;v=0;for(unsigned i=0;i<n;++i)v|=static_cast<std::uint64_t>(std::to_integer<unsigned char>(in[pos++]))<<(8*i);return true;}
inline bool PutString(std::vector<std::byte>&out,const std::string&s){if(s.size()>4096)return false;Put(out,s.size(),2);for(unsigned char c:s)out.push_back(static_cast<std::byte>(c));return true;}
inline bool GetString(std::span<const std::byte>in,std::size_t&pos,std::string&s){std::uint64_t n;if(!Get(in,pos,n,2)||n>4096||n>in.size()-pos)return false;s.clear();for(std::uint64_t i=0;i<n;++i)s.push_back(static_cast<char>(std::to_integer<unsigned char>(in[pos++])));return true;}
}
inline bool EncodeEventEnvelope(const EventEnvelope&e,std::vector<std::byte>&out,std::size_t maxBytes){
 if(!e.id||!e.sequence||!e.schemaVersion||e.type.empty()||e.payload.size()>maxBytes)return false;
 out.clear();detail::Put(out,0x31455647,4);detail::Put(out,2,2);detail::Put(out,e.id.value,8);
 detail::Put(out,e.sequence,8);detail::Put(out,e.schemaVersion,4);detail::Put(out,e.correlationId,8);
 detail::Put(out,e.causationId,8);detail::Put(out,static_cast<std::uint64_t>(e.createdAtUnixMs),8);
 detail::Put(out,static_cast<std::uint64_t>(e.publishedAtUnixMs),8);detail::Put(out,e.traceFlags,1);
 detail::Put(out,e.priority,1);detail::Put(out,e.classification,1);
 if(!detail::PutString(out,e.type)||!detail::PutString(out,e.source)||!detail::PutString(out,e.producerId)||
    !detail::PutString(out,e.tenantId)||!detail::PutString(out,e.workspaceId)||!detail::PutString(out,e.projectId)||!detail::PutString(out,e.channel)||
    !detail::PutString(out,e.partitionKey)||!detail::PutString(out,e.idempotencyKey)||
    !detail::PutString(out,e.traceIdHex)||!detail::PutString(out,e.spanId)||!detail::PutString(out,e.parentSpanId))return false;
 if(e.payload.size()>0xffffffffu||out.size()+4+e.payload.size()>maxBytes)return false;
 detail::Put(out,e.payload.size(),4);out.insert(out.end(),e.payload.begin(),e.payload.end());return true;
}
inline bool DecodeEventEnvelope(std::span<const std::byte>in,EventEnvelope&e,std::size_t maxBytes){
 if(in.size()>maxBytes)return false;std::size_t p=0;std::uint64_t magic,version,id,sequence,schema,correlation,causation,created,published,flags,priority,classification,payload;
 if(!detail::Get(in,p,magic,4)||magic!=0x31455647||!detail::Get(in,p,version,2)||(version!=1&&version!=2)||
    !detail::Get(in,p,id,8)||!detail::Get(in,p,sequence,8)||!detail::Get(in,p,schema,4)||
    !detail::Get(in,p,correlation,8)||!detail::Get(in,p,causation,8)||!detail::Get(in,p,created,8)||
    !detail::Get(in,p,published,8)||!detail::Get(in,p,flags,1)||!detail::Get(in,p,priority,1)||
    !detail::Get(in,p,classification,1))return false;
 e.id={id};e.sequence=sequence;e.schemaVersion=static_cast<std::uint32_t>(schema);e.correlationId=correlation;
 e.causationId=causation;e.createdAtUnixMs=static_cast<std::int64_t>(created);e.publishedAtUnixMs=static_cast<std::int64_t>(published);
 if(version==1)e.projectId.clear();e.traceFlags=static_cast<std::uint8_t>(flags);e.priority=static_cast<std::uint8_t>(priority);e.classification=static_cast<std::uint8_t>(classification);
 if(!detail::GetString(in,p,e.type)||e.type.empty()||!detail::GetString(in,p,e.source)||
    !detail::GetString(in,p,e.producerId)||!detail::GetString(in,p,e.tenantId)||!detail::GetString(in,p,e.workspaceId)||
    (version>=2&&!detail::GetString(in,p,e.projectId))||!detail::GetString(in,p,e.channel)||!detail::GetString(in,p,e.partitionKey)||!detail::GetString(in,p,e.idempotencyKey)||
    !detail::GetString(in,p,e.traceIdHex)||!detail::GetString(in,p,e.spanId)||!detail::GetString(in,p,e.parentSpanId)||
    !detail::Get(in,p,payload,4)||payload>maxBytes||payload!=in.size()-p||!e.id||!e.sequence||!e.schemaVersion||
    e.priority>4||e.classification>3)return false;
 e.payload.assign(in.begin()+static_cast<std::ptrdiff_t>(p),in.end());return true;
}
} // namespace GPlatform::Events::Distributed
