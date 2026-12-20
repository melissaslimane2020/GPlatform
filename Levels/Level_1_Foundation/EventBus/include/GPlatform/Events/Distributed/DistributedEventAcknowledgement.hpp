#pragma once
#include "../EventId.hpp"
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>
namespace GPlatform::Events::Distributed {
enum class AcknowledgementKind:std::uint8_t{Processed=1,Duplicate=2};
struct ProcessingAcknowledgement{EventId eventId{};std::uint64_t sequence=0;std::string peerId,partitionKey,consumerId;AcknowledgementKind kind=AcknowledgementKind::Processed;};
inline bool EncodeAcknowledgement(const ProcessingAcknowledgement&a,std::vector<std::byte>&o,std::size_t max=65536){if(!a.eventId||!a.sequence||a.peerId.empty()||a.consumerId.empty()||a.peerId.size()>4096||a.partitionKey.size()>4096||a.consumerId.size()>4096||(a.kind!=AcknowledgementKind::Processed&&a.kind!=AcknowledgementKind::Duplicate))return false;o.clear();auto put=[&](std::uint64_t v,unsigned n){for(unsigned i=0;i<n;++i)o.push_back(static_cast<std::byte>((v>>(8*i))&255));};auto str=[&](const std::string&s){put(s.size(),2);for(unsigned char c:s)o.push_back(static_cast<std::byte>(c));};put(0x314B4341,4);put(1,2);put(a.eventId.value,8);put(a.sequence,8);put(static_cast<std::uint8_t>(a.kind),1);str(a.peerId);str(a.partitionKey);str(a.consumerId);return o.size()<=max;}
inline bool DecodeAcknowledgement(std::span<const std::byte>in,ProcessingAcknowledgement&a,std::size_t max=65536){if(in.size()>max)return false;std::size_t p=0;auto get=[&](std::uint64_t&v,unsigned n){if(p+n>in.size())return false;v=0;for(unsigned i=0;i<n;++i)v|=static_cast<std::uint64_t>(std::to_integer<unsigned char>(in[p++]))<<(8*i);return true;};auto str=[&](std::string&s){std::uint64_t n;if(!get(n,2)||n>4096||n>in.size()-p)return false;s.assign(reinterpret_cast<const char*>(in.data()+p),static_cast<std::size_t>(n));p+=static_cast<std::size_t>(n);return true;};std::uint64_t magic,version,id,seq,kind;if(!get(magic,4)||magic!=0x314B4341||!get(version,2)||version!=1||!get(id,8)||!get(seq,8)||!get(kind,1))return false;a.eventId={id};a.sequence=seq;a.kind=static_cast<AcknowledgementKind>(kind);return str(a.peerId)&&str(a.partitionKey)&&str(a.consumerId)&&p==in.size()&&a.eventId&&a.sequence&&!a.peerId.empty()&&!a.consumerId.empty()&&(a.kind==AcknowledgementKind::Processed||a.kind==AcknowledgementKind::Duplicate);}
} // namespace GPlatform::Events::Distributed
