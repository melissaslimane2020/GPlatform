#include <GPlatform/Events/Distributed/DistributedEventAcknowledgement.hpp>
#include <GPlatform/Events/Distributed/PeerStateStore.hpp>
#include <GPlatform/Events/Distributed/DistributedEventNode.hpp>
#include <GPlatform/Events/EventOutbox.hpp>
#include <GPlatform/Events/EventDeadLetterStore.hpp>
#include <cassert>
#include <filesystem>
#include <memory>
#include <vector>
using namespace GPlatform::Events;
class FailingTransport final:public Distributed::Transport{
public:bool Send(std::span<const std::byte>,std::string&e)override{e="simulated connection loss";return false;}
 bool Receive(std::vector<std::byte>&,std::string&e)override{e="simulated connection loss";return false;}
 void Close()noexcept override{}
};
class AllowSecurity final:public Distributed::SecurityProvider{
public:bool Authenticate(std::string_view,std::span<const std::byte>)override{return true;}
 bool Authorize(std::string_view,std::string_view)override{return true;}
 bool ProtectFrame(std::string_view,std::string_view,std::span<const std::byte>,std::span<const std::byte>f,std::vector<std::byte>&o,std::string&)override{o.assign(f.begin(),f.end());return true;}
 bool VerifyFrame(std::string_view,std::string_view,std::span<const std::byte>,std::span<const std::byte>,std::string&)override{return true;}
};
int main(){
 auto root=std::filesystem::temp_directory_path();
 auto peerPath=root/"gplatform-peer-state-test.journal",outboxPath=root/"gplatform-reliable-outbox-test.journal",dlqPath=root/"gplatform-reliable-dlq-test.journal";
 std::filesystem::remove(peerPath);std::filesystem::remove(outboxPath);std::filesystem::remove(dlqPath);
 // Receiver commits before ACK. Restarting it must classify a retransmission as duplicate.
 {
  Distributed::PeerStateStore store(peerPath);
  assert(store.Inspect("node-a","partition-1","consumer-x",EventId{11},1)==Distributed::PeerEventDecision::New);
  assert(store.CommitProcessed("node-a","partition-1","consumer-x",EventId{11},1));
  assert(store.Inspect("node-a","partition-1","consumer-x",EventId{11},1)==Distributed::PeerEventDecision::Duplicate);
  assert(store.Inspect("node-a","partition-1","consumer-x",EventId{12},1)==Distributed::PeerEventDecision::Stale);
  assert(store.Inspect("node-a","partition-1","consumer-x",EventId{11},2)==Distributed::PeerEventDecision::Conflict);
 }
 {
  Distributed::PeerStateStore recovered(peerPath);
  assert(recovered.LastSequence("node-a","partition-1","consumer-x")==1);
  assert(recovered.Inspect("node-a","partition-1","consumer-x",EventId{11},1)==Distributed::PeerEventDecision::Duplicate);
  assert(recovered.CommitProcessed("node-a","partition-1","consumer-x",EventId{12},2));
 }
 // The ACK may be lost: a duplicate ACK is valid and carries the same event identity.
 Distributed::ProcessingAcknowledgement ack{EventId{11},1,"node-b","partition-1","consumer-x",Distributed::AcknowledgementKind::Duplicate};
 std::vector<std::byte>ackBytes;assert(Distributed::EncodeAcknowledgement(ack,ackBytes));
 Distributed::ProcessingAcknowledgement decoded;assert(Distributed::DecodeAcknowledgement(ackBytes,decoded));
 assert(decoded.eventId==ack.eventId&&decoded.sequence==1&&decoded.peerId=="node-b"&&decoded.kind==Distributed::AcknowledgementKind::Duplicate);
 auto truncated=ackBytes;truncated.pop_back();assert(!Distributed::DecodeAcknowledgement(truncated,decoded));
 // Persist before transport. A connection failure must leave the event recoverable.
 {
  EventOutbox outbox(outboxPath);OutboxEvent e;e.id={21};e.type="reliable.message";e.sequence=3;e.partitionKey="partition-1";
  e.destinationPeer="node-b";e.destinationTopic="events";e.payload={std::byte{7}};
  assert(outbox.Append(e));
  auto transport=std::make_shared<FailingTransport>();Distributed::Node node(Distributed::Config{},transport,std::make_shared<AllowSecurity>());
  std::vector<std::byte>frame;Distributed::FrameHeader header;header.sequence=3;header.flags=2;
  assert(Distributed::EncodeFrame(header,e.payload,frame,1024));std::string error;
  assert(!node.Send("node-b","events",{},frame,error));assert(outbox.Size()==1);
 }
 {
  EventOutbox recovered(outboxPath);assert(recovered.Size()==1);
  auto pending=recovered.Pending();assert(pending.front().destinationPeer=="node-b"&&pending.front().destinationTopic=="events");
  EventDeadLetterStore dlq(dlqPath);DeadLetter letter;letter.id={21};letter.type="reliable.message";letter.reason="retry budget exhausted";letter.payload=pending.front().payload;
  assert(dlq.Put(letter));assert(recovered.Acknowledge(EventId{21}));assert(recovered.Size()==0);
 }
 {
  EventDeadLetterStore recoveredDlq(dlqPath);assert(recoveredDlq.Size()==1);
  assert(recoveredDlq.Snapshot().front().id==EventId{21});
 }
 std::filesystem::remove(peerPath);std::filesystem::remove(outboxPath);std::filesystem::remove(dlqPath);
}
