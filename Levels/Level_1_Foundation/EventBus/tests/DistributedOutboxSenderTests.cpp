#include <GPlatform/Events/Distributed/DistributedOutboxSender.hpp>
#include <cassert>
#include <memory>
using namespace GPlatform::Events;
class CapturingTransport final:public Distributed::Transport {
public:
 std::vector<std::byte> sent;
 bool Send(std::span<const std::byte>frame,std::string&)override{sent.assign(frame.begin(),frame.end());return true;}
 bool Receive(std::vector<std::byte>&,std::string&)override{return false;}
 void Close()noexcept override{}
};
class TestSecurity final:public Distributed::SecurityProvider {
public:
 bool Authenticate(std::string_view,std::span<const std::byte>)override{return true;}
 bool Authorize(std::string_view,std::string_view)override{return true;}
 bool ProtectFrame(std::string_view,std::string_view,std::span<const std::byte>,std::span<const std::byte>frame,std::vector<std::byte>&out,std::string&)override{out.assign(frame.begin(),frame.end());return true;}
};
int main(){
 auto transport=std::make_shared<CapturingTransport>();Distributed::Node node({},transport,std::make_shared<TestSecurity>());
 OutboxEvent event;event.id={101};event.sequence=9;event.schemaVersion=3;event.type="asset.imported";event.source="asset-pipeline";
 event.producerId="producer";event.tenantId="tenant";event.workspaceId="workspace";event.channel="assets";
 event.partitionKey="project-7";event.idempotencyKey="asset-7";event.destinationPeer="node-b";event.destinationTopic="events";
 event.payload={std::byte{0x11},std::byte{0x22}};
 std::string error;assert(Distributed::SendOutboxEvent(node,event,{},error));assert(!transport->sent.empty());
 Distributed::FrameHeader header;std::span<const std::byte>body;assert(Distributed::DecodeFrame(transport->sent,header,body,1024*1024));
 assert(header.flags==2&&header.sequence==event.sequence);
 Distributed::EventEnvelope decoded;assert(Distributed::DecodeEventEnvelope(body,decoded,1024*1024));
 assert(decoded.id==event.id&&decoded.type==event.type&&decoded.source==event.source);
 assert(decoded.tenantId==event.tenantId&&decoded.workspaceId==event.workspaceId&&decoded.partitionKey==event.partitionKey);
 assert(decoded.payload==event.payload);
}
