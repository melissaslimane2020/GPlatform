#include <GPlatform/Events/Distributed/DistributedEventAcknowledgement.hpp>
#include <GPlatform/Events/Distributed/PeerStateStore.hpp>
#include <GPlatform/Events/Distributed/DistributedEventNode.hpp>
#include <GPlatform/Events/EventOutbox.hpp>
#include <GPlatform/Events/EventDeadLetterStore.hpp>
#include <cassert>
#include <filesystem>
#include <memory>
#include <vector>
#include <string>
using namespace GPlatform::Events;
class FailingTransport final:public Distributed::Transport{
public:bool Send(std::span<const std::byte>,std::string&e)override{e="simulated connection loss";return false;}
 bool Receive(std::vector<std::byte>&,std::string&e)override{e="simulated connection loss";return false;}
 void Close()noexcept override{}
};
class FrameTransport final:public Distributed::Transport{
public:explicit FrameTransport(std::vector<std::byte> f):frame(std::move(f)){}
 bool Send(std::span<const std::byte>,std::string&)override{return true;}
 bool Receive(std::vector<std::byte>&out,std::string&)override{out=frame;return true;}
 void Close()noexcept override{}
 std::vector<std::byte>frame;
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

 // Identity strings are bounded before lookup/copy to keep durable peer state resistant to oversized input.
 auto boundsPath=root/"gplatform-peer-state-bounds.journal";std::filesystem::remove(boundsPath);
 {
  Distributed::PeerStateStore bounded(boundsPath);
  const std::string oversized(Distributed::PeerStateStore::MaxIdentityBytes+1,'x');
  assert(bounded.Inspect(oversized,"partition","consumer",EventId{31},1)==Distributed::PeerEventDecision::Conflict);
  assert(bounded.Inspect("peer",oversized,"consumer",EventId{31},1)==Distributed::PeerEventDecision::Conflict);
  assert(bounded.Inspect("peer","partition",oversized,EventId{31},1)==Distributed::PeerEventDecision::Conflict);
  assert(bounded.LastSequence(oversized,"partition","consumer")==0);
  assert(bounded.LastSentSequence(oversized,"topic")==0);
  assert(bounded.LastReceivedSequence("peer",oversized)==0);
  assert(!bounded.ContainsPeer(oversized)&&!bounded.ForgetPeer(oversized));
  assert(!bounded.CommitProcessed(oversized,"partition","consumer",EventId{31},1));
  assert(!bounded.CommitProcessed("peer",oversized,"consumer",EventId{31},1));
  assert(!bounded.CommitProcessed("peer","partition",oversized,EventId{31},1));
  assert(!bounded.CommitSent(oversized,"topic",1)&&!bounded.CommitSent("peer",oversized,1));
  assert(!bounded.CommitReceived(oversized,"topic",1)&&!bounded.CommitReceived("peer",oversized,1));
  assert(!bounded.CommitProcessedAndReceived(oversized,"partition","consumer","topic",EventId{31},1));
  assert(!bounded.CommitProcessedAndReceived("peer","partition","consumer",oversized,EventId{31},1));
 }
 std::filesystem::remove(boundsPath);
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

 // Node outbound sequence reservation survives process restart and is made
 // before transport I/O. A retransmission with the same data-frame sequence
 // remains legal after restart.
 auto nodePath=root/"gplatform-node-sequence-test.journal";std::filesystem::remove(nodePath);
 std::vector<std::byte> nodeFrame;Distributed::FrameHeader nodeHeader;nodeHeader.sequence=7;nodeHeader.flags=2;
 assert(Distributed::EncodeFrame(nodeHeader,std::vector<std::byte>{std::byte{9}},nodeFrame,1024));
 {
  auto durable=std::make_shared<Distributed::PeerStateStore>(nodePath);
  Distributed::Node node(Distributed::Config{},std::make_shared<FailingTransport>(),std::make_shared<AllowSecurity>(),durable);
  std::string error;assert(!node.Send("peer-z","topic-z",{},nodeFrame,error));
  assert(durable->LastSentSequence("peer-z","topic-z")==7);
 }
 {
  auto durable=std::make_shared<Distributed::PeerStateStore>(nodePath);
  assert(durable->LastSentSequence("peer-z","topic-z")==7);
  Distributed::Node node(Distributed::Config{},std::make_shared<FailingTransport>(),std::make_shared<AllowSecurity>(),durable);
  std::string error;assert(!node.Send("peer-z","topic-z",{},nodeFrame,error));
 }

 // Peer and topic identifiers are bounded before transport or in-memory map access.
 {
  const std::string oversized(Distributed::PeerStateStore::MaxIdentityBytes+1,'x');
  Distributed::Node boundedNode(Distributed::Config{},std::make_shared<FailingTransport>(),std::make_shared<AllowSecurity>());
  std::string error;std::vector<std::byte>ignored;
  assert(!boundedNode.Send(oversized,"topic",{},nodeFrame,error)&&error=="Invalid distributed destination");
  assert(!boundedNode.Send("peer",oversized,{},nodeFrame,error)&&error=="Invalid distributed destination");
  assert(!boundedNode.Receive(oversized,"topic",{},ignored,error)&&error=="Invalid distributed source");
  assert(!boundedNode.CommitReceivedSequence("peer",oversized,1));
 }
 // A received frame is not committed as consumed until the caller commits
 // processing. This keeps a crash between Receive and business processing
 // from losing the event; a committed high-water mark survives restart.
 auto receivePath=root/"gplatform-node-receive-test.journal";std::filesystem::remove(receivePath);
 std::vector<std::byte> inbound;Distributed::FrameHeader inboundHeader;inboundHeader.sequence=11;inboundHeader.flags=2;
 assert(Distributed::EncodeFrame(inboundHeader,std::vector<std::byte>{std::byte{4}},inbound,1024));
 {
  auto durable=std::make_shared<Distributed::PeerStateStore>(receivePath);
  Distributed::Node node(Distributed::Config{},std::make_shared<FrameTransport>(inbound),std::make_shared<AllowSecurity>(),durable);
  std::vector<std::byte> payload;std::string error;Distributed::FrameHeader received;
  assert(node.Receive("peer-r","topic-r",{},payload,error,&received));
  assert(durable->LastReceivedSequence("peer-r","topic-r")==0);
  assert(node.CommitReceivedSequence("peer-r","topic-r",received.sequence));
 }
 {
  auto durable=std::make_shared<Distributed::PeerStateStore>(receivePath);
  assert(durable->LastReceivedSequence("peer-r","topic-r")==11);
  // Equal data sequence is redeliverable after a lost ACK; a lower sequence
  // remains rejected even though data frames carry the data flag.
  Distributed::Node duplicateNode(Distributed::Config{},std::make_shared<FrameTransport>(inbound),std::make_shared<AllowSecurity>(),durable);
  std::vector<std::byte> duplicatePayload;std::string duplicateError;
  assert(duplicateNode.Receive("peer-r","topic-r",{},duplicatePayload,duplicateError));
  // Re-encode rather than mutating the sequence without recomputing its header.
  std::vector<std::byte> staleEncoded;Distributed::FrameHeader staleHeader;staleHeader.sequence=10;staleHeader.flags=2;
  assert(Distributed::EncodeFrame(staleHeader,std::vector<std::byte>{std::byte{3}},staleEncoded,1024));
  Distributed::Node staleNode(Distributed::Config{},std::make_shared<FrameTransport>(staleEncoded),std::make_shared<AllowSecurity>(),durable);
  assert(!staleNode.Receive("peer-r","topic-r",{},duplicatePayload,duplicateError));
  assert(durable->ForgetPeer("peer-r"));
  assert(durable->LastReceivedSequence("peer-r","topic-r")==0);
 }
 {Distributed::PeerStateStore retired(receivePath);assert(retired.LastReceivedSequence("peer-r","topic-r")==0);}
 std::filesystem::remove(nodePath);std::filesystem::remove(receivePath);

}
