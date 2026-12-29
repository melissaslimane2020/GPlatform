#pragma once
#include "DistributedEventEnvelope.hpp"
#include "DistributedEventNode.hpp"
#include "../EventOutbox.hpp"
#include <chrono>
#include <cstddef>
#include <span>
#include <stop_token>
#include <string>
#include <vector>
namespace GPlatform::Events::Distributed {
inline bool SendOutboxEvent(Node&node,const OutboxEvent&event,std::span<const std::byte>proof,std::string&error,std::stop_token stop,std::chrono::steady_clock::time_point deadline,std::size_t maxFrameBytes);
inline bool SendOutboxEvent(Node&node,const OutboxEvent&event,std::span<const std::byte>proof,std::string&error,std::size_t maxFrameBytes=1024u*1024u){
 return SendOutboxEvent(node,event,proof,error,std::stop_token{},std::chrono::steady_clock::time_point::max(),maxFrameBytes);
}
inline bool SendOutboxEvent(Node&node,const OutboxEvent&event,std::span<const std::byte>proof,std::string&error,
                            std::stop_token stop,std::chrono::steady_clock::time_point deadline,
                            std::size_t maxFrameBytes=1024u*1024u){
 if(stop.stop_requested()||std::chrono::steady_clock::now()>=deadline){error="Outbox send cancelled or deadline expired";return false;}
 if(!node.Valid()||event.destinationPeer.empty()||event.destinationTopic.empty()||!event.id||!event.sequence){error="Outbox event has no valid distributed destination or identity";return false;}
 EventEnvelope envelope;envelope.id=event.id;envelope.sequence=event.sequence;envelope.schemaVersion=event.schemaVersion;
 envelope.correlationId=event.correlationId;envelope.causationId=event.causationId;envelope.createdAtUnixMs=event.createdAtUnixMs;envelope.publishedAtUnixMs=event.publishedAtUnixMs;
 envelope.traceFlags=event.traceFlags;envelope.priority=event.priority;envelope.classification=event.classification;
 envelope.type=event.type;envelope.source=event.source;envelope.producerId=event.producerId;envelope.tenantId=event.tenantId;envelope.workspaceId=event.workspaceId;envelope.projectId=event.projectId;
 envelope.channel=event.channel;envelope.partitionKey=event.partitionKey;envelope.idempotencyKey=event.idempotencyKey;
 envelope.traceIdHex=event.traceIdHex;envelope.spanId=event.spanId;envelope.parentSpanId=event.parentSpanId;envelope.payload=event.payload;
 std::vector<std::byte>body,frame;if(!EncodeEventEnvelope(envelope,body,maxFrameBytes)){error="Outbox event could not be encoded as a distributed envelope";return false;}
 if(stop.stop_requested()||std::chrono::steady_clock::now()>=deadline){error="Outbox send cancelled during frame encoding";return false;}
 FrameHeader header;header.sequence=event.sequence;header.flags=2;
 if(!EncodeFrame(header,body,frame,maxFrameBytes)){error="Outbox event could not be encoded as a reliable distributed frame";return false;}
 return node.Send(event.destinationPeer,event.destinationTopic,proof,frame,error,stop,deadline);
}
}
