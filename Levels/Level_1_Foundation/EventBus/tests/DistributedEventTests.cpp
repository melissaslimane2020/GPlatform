#include <GPlatform/Events/Events.hpp>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <memory>
using namespace GPlatform::Events::Distributed;
using GPlatform::Events::EventId;
using GPlatform::Events::EventRouteRule;
class Memory final:public Transport{public:bool Send(std::span<const std::byte>b,std::string&)override{sent.assign(b.begin(),b.end());return true;}bool Receive(std::vector<std::byte>&b,std::string&)override{b=inbound;return !b.empty();}void Close()noexcept override{closed=true;}std::vector<std::byte>sent,inbound;bool closed=false;};
struct Message{int value=0;};
class MessageSerializer final:public GPlatform::Events::EventSerializer<Message>{public:bool Encode(const Message&m,std::vector<std::byte>&o,std::string&)const override{o.resize(4);for(unsigned i=0;i<4;++i)o[i]=static_cast<std::byte>((static_cast<unsigned>(m.value)>>(8*i))&255);return true;}bool Decode(std::span<const std::byte>b,Message&m,std::string&e)const override{if(b.size()!=4){e="bad message";return false;}unsigned x=0;for(unsigned i=0;i<4;++i)x|=static_cast<unsigned>(std::to_integer<unsigned char>(b[i]))<<(8*i);m.value=static_cast<int>(x);return true;}};
class Security final:public SecurityProvider{public:bool Authenticate(std::string_view,std::span<const std::byte>)override{return true;}bool Authorize(std::string_view,std::string_view)override{return true;}bool ProtectFrame(std::string_view,std::string_view,std::span<const std::byte>,std::span<const std::byte>f,std::vector<std::byte>&o,std::string&)override{o.assign(f.begin(),f.end());return true;}bool VerifyFrame(std::string_view,std::string_view,std::span<const std::byte>,std::span<const std::byte>,std::string&)override{return true;}};
int main(){
 EventEnvelope legacy;legacy.id={7};legacy.sequence=9;legacy.schemaVersion=1;legacy.type="legacy";legacy.projectId="stale-project";legacy.payload={std::byte{3}};
 std::vector<std::byte>legacyBytes;detail::Put(legacyBytes,0x31455647,4);detail::Put(legacyBytes,1,2);detail::Put(legacyBytes,7,8);detail::Put(legacyBytes,9,8);detail::Put(legacyBytes,1,4);detail::Put(legacyBytes,0,8);detail::Put(legacyBytes,0,8);detail::Put(legacyBytes,0,8);detail::Put(legacyBytes,0,8);detail::Put(legacyBytes,0,1);detail::Put(legacyBytes,0,1);detail::Put(legacyBytes,1,1);
 assert(detail::PutString(legacyBytes,legacy.type)&&detail::PutString(legacyBytes,"")&&detail::PutString(legacyBytes,"")&&detail::PutString(legacyBytes,"")&&detail::PutString(legacyBytes,"")&&detail::PutString(legacyBytes,"")&&detail::PutString(legacyBytes,"")&&detail::PutString(legacyBytes,"")&&detail::PutString(legacyBytes,"")&&detail::PutString(legacyBytes,"")&&detail::PutString(legacyBytes,""));
 detail::Put(legacyBytes,legacy.payload.size(),4);legacyBytes.insert(legacyBytes.end(),legacy.payload.begin(),legacy.payload.end());
 assert(DecodeEventEnvelope(legacyBytes,legacy,1024)&&legacy.projectId.empty());
 std::vector<std::byte>p{std::byte{1},std::byte{2}},frame;FrameHeader h;h.sequence=1;assert(EncodeFrame(h,p,frame,1024));FrameHeader d;std::span<const std::byte>v;assert(DecodeFrame(frame,d,v,1024)&&v.size()==2);auto bad=frame;bad.back()^=std::byte{1};assert(!DecodeFrame(bad,d,v,1024));auto t=std::make_shared<Memory>();Node n(Config{},t,std::make_shared<Security>());std::string e;assert(n.Send("peer","topic",{},frame,e));assert(!n.Send("peer","topic",{},frame,e));FrameHeader h2;h2.sequence=2;assert(EncodeFrame(h2,p,t->inbound,1024));std::vector<std::byte>got;assert(n.Receive("peer","topic",{},got,e)&&got==p);assert(!n.Receive("peer","topic",{},got,e));n.Stop();assert(t->closed);

 // One peer may use independent sequence ranges on separate topics.
 {
  const auto statePath=std::filesystem::temp_directory_path()/
   ("gplatform-peer-topic-sequences-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".journal");
  { auto state=std::make_shared<PeerStateStore>(statePath);
  auto topicTransport=std::make_shared<Memory>();
  Node topicNode(Config{},topicTransport,std::make_shared<Security>(),state);
  FrameHeader topicA;topicA.sequence=100;std::vector<std::byte>frameA;
  FrameHeader topicB;topicB.sequence=1;std::vector<std::byte>frameB;
  assert(EncodeFrame(topicA,p,frameA,1024)&&EncodeFrame(topicB,p,frameB,1024));
  std::string topicError;
  assert(topicNode.Send("shared-peer","topic-A",{},frameA,topicError));
  assert(topicNode.Send("shared-peer","topic-B",{},frameB,topicError));
  topicTransport->inbound=frameA;std::vector<std::byte>topicPayload;
  assert(topicNode.Receive("shared-peer","topic-A",{},topicPayload,topicError));
  assert(topicNode.CommitReceivedSequence("shared-peer","topic-A",100));
  topicTransport->inbound=frameB;
  assert(topicNode.Receive("shared-peer","topic-B",{},topicPayload,topicError));
  assert(topicNode.CommitReceivedSequence("shared-peer","topic-B",1));
  assert(state->LastSentSequence("shared-peer","topic-A")==100);
  assert(state->LastSentSequence("shared-peer","topic-B")==1);
  assert(state->LastReceivedSequence("shared-peer","topic-A")==100);
  assert(state->LastReceivedSequence("shared-peer","topic-B")==1);
  topicNode.Stop(); }
  auto peerBackup=statePath.string()+".backup";std::filesystem::remove(peerBackup);
 {auto state=std::make_shared<PeerStateStore>(statePath);assert(state->CommitProcessed("retained-peer","partition","consumer",EventId{10},10));assert(state->CommitProcessed("retained-peer","partition","consumer",EventId{20},20));assert(state->CommitProcessedAndReceived("retained-peer","partition","consumer","retained-topic",EventId{30},30));assert(state->CommitSent("retained-peer","topic",20));std::string maintenanceError;assert(state->Compact(peerBackup,maintenanceError));assert(std::filesystem::exists(peerBackup));{PeerStateStore compacted(statePath);assert(compacted.Inspect("retained-peer","partition","consumer",EventId{20},20)==PeerEventDecision::Duplicate);assert(compacted.Inspect("retained-peer","partition","consumer",EventId{30},30)==PeerEventDecision::Duplicate);assert(compacted.LastReceivedSequence("retained-peer","retained-topic")==30);assert(compacted.LastSentSequence("retained-peer","topic")==20);}assert(state->RestoreBackup(peerBackup,maintenanceError));assert(state->Inspect("retained-peer","partition","consumer",EventId{20},20)==PeerEventDecision::Duplicate);assert(state->LastSentSequence("retained-peer","topic")==20);assert(state->StorageMetrics().fileBytes==std::filesystem::file_size(statePath));}
 std::filesystem::remove(peerBackup);std::filesystem::remove(statePath);
 }

 // Per-peer quotas bound scope, topic and logical retained-byte growth. The
 // durable high-watermark remains after the 4,096-ID deduplication window rolls.
 {
  const auto quotaPath=std::filesystem::temp_directory_path()/("gplatform-peer-retention-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".journal");
  const auto compactBackup=quotaPath.string()+".backup";std::filesystem::remove(compactBackup);std::string quotaError;
  {
   PeerStateStore quota(quotaPath);
   for(std::uint64_t i=1;i<=PeerStateStore::MaxRememberedEventsPerScope+1;++i)assert(quota.CommitProcessed("bounded-peer","bounded-partition","bounded-consumer",EventId{i},i));
   assert(quota.Inspect("bounded-peer","bounded-partition","bounded-consumer",EventId{1},1)==PeerEventDecision::Stale);
   auto metrics=quota.RetentionMetrics("bounded-peer");assert(metrics.processedScopes==1&&metrics.eventIdentities==PeerStateStore::MaxRememberedEventsPerScope&&metrics.retainedBytes<=PeerStateStore::MaxRetainedBytesPerPeer);
   for(std::size_t i=0;i<PeerStateStore::MaxScopesPerPeer;++i)assert(quota.CommitProcessed("scope-peer","partition-"+std::to_string(i),"consumer",EventId{1},1));
   assert(!quota.CommitProcessed("scope-peer","partition-overflow","consumer",EventId{1},1));
   assert(quota.RetentionMetrics("scope-peer").processedScopes==PeerStateStore::MaxScopesPerPeer);
   for(std::size_t i=0;i<PeerStateStore::MaxTopicsPerPeer;++i)assert(quota.CommitSent("topic-peer","topic-"+std::to_string(i),i+1));
   assert(!quota.CommitSent("topic-peer","topic-overflow",9999));
   assert(quota.Compact(compactBackup,quotaError));
  }
  {
   PeerStateStore recovered(quotaPath);
   assert(recovered.Inspect("bounded-peer","bounded-partition","bounded-consumer",EventId{1},1)==PeerEventDecision::Stale);
   assert(recovered.Inspect("bounded-peer","bounded-partition","bounded-consumer",EventId{PeerStateStore::MaxRememberedEventsPerScope+1},PeerStateStore::MaxRememberedEventsPerScope+1)==PeerEventDecision::Duplicate);assert(recovered.LastSequence("bounded-peer","bounded-partition","bounded-consumer")==PeerStateStore::MaxRememberedEventsPerScope+1);
   assert(recovered.RetentionMetrics("scope-peer").processedScopes==PeerStateStore::MaxScopesPerPeer);
   assert(!recovered.CommitProcessed("scope-peer","partition-after-restart","consumer",EventId{1},2));
   assert(!recovered.CommitSent("topic-peer","topic-after-restart",9999));
  }
  std::filesystem::remove(compactBackup);std::filesystem::remove(quotaPath);
 }


 // Long peer/scope/topic identifiers exercise the per-peer byte budget independently
 // of the fixed scope and topic count ceilings.
 {
  const auto bytePath=std::filesystem::temp_directory_path()/("gplatform-peer-byte-quota-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".journal");
  std::string longPeer(4096,'p'),consumer(4096,'c');
  {
   PeerStateStore quota(bytePath);
   for(std::size_t i=0;i<PeerStateStore::MaxScopesPerPeer;++i){std::string partition(4096,'x');const auto suffix=std::to_string(i);partition.replace(4096-suffix.size(),suffix.size(),suffix);assert(quota.CommitProcessed(longPeer,partition,consumer,EventId{i+1},i+1));}
   bool rejected=false;
   for(std::size_t i=0;i<PeerStateStore::MaxTopicsPerPeer;++i){std::string topic(4096,'t');const auto suffix=std::to_string(i);topic.replace(4096-suffix.size(),suffix.size(),suffix);if(!quota.CommitSent(longPeer,topic,i+1)){rejected=true;break;}}
   const auto metrics=quota.RetentionMetrics(longPeer);assert(rejected);assert(metrics.processedScopes==PeerStateStore::MaxScopesPerPeer);assert(metrics.topics<PeerStateStore::MaxTopicsPerPeer);assert(metrics.retainedBytes<=PeerStateStore::MaxRetainedBytesPerPeer);
  }
  std::filesystem::remove(bytePath);
 }


 // Regression stress: sequence high-watermarks are scoped by both peer and topic.
 // Interleaving a high sequence on topic-A must never reject a lower sequence on
 // topic-B, and the independent cursors must survive journal recovery.
 {
  const auto sequencePath=std::filesystem::temp_directory_path()/
   ("gplatform-topic-sequence-stress-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".journal");
  {
   auto sequenceState=std::make_shared<PeerStateStore>(sequencePath);
   auto sequenceTransport=std::make_shared<Memory>();
   Node sequenceNode(Config{},sequenceTransport,std::make_shared<Security>(),sequenceState);
   std::string sequenceError;
   for(std::uint64_t iteration=1;iteration<=64;++iteration){
    FrameHeader high;high.sequence=1000+iteration;
    FrameHeader low;low.sequence=iteration;
    std::vector<std::byte> highFrame,lowFrame;
    assert(EncodeFrame(high,p,highFrame,1024)&&EncodeFrame(low,p,lowFrame,1024));
    assert(sequenceNode.Send("sequence-peer","topic-A",{},highFrame,sequenceError));
    assert(sequenceNode.Send("sequence-peer","topic-B",{},lowFrame,sequenceError));
    sequenceTransport->inbound=highFrame;
    std::vector<std::byte> decoded;
    assert(sequenceNode.Receive("sequence-peer","topic-A",{},decoded,sequenceError));
    assert(sequenceNode.CommitReceivedSequence("sequence-peer","topic-A",high.sequence));
    sequenceTransport->inbound=lowFrame;
    assert(sequenceNode.Receive("sequence-peer","topic-B",{},decoded,sequenceError));
    assert(sequenceNode.CommitReceivedSequence("sequence-peer","topic-B",low.sequence));
   }
   assert(sequenceState->LastSentSequence("sequence-peer","topic-A")==1064);
   assert(sequenceState->LastSentSequence("sequence-peer","topic-B")==64);
   assert(sequenceState->LastReceivedSequence("sequence-peer","topic-A")==1064);
   assert(sequenceState->LastReceivedSequence("sequence-peer","topic-B")==64);
   sequenceNode.Stop();
  }
  {
   PeerStateStore recovered(sequencePath);
   assert(recovered.LastSentSequence("sequence-peer","topic-A")==1064);
   assert(recovered.LastSentSequence("sequence-peer","topic-B")==64);
   assert(recovered.LastReceivedSequence("sequence-peer","topic-A")==1064);
   assert(recovered.LastReceivedSequence("sequence-peer","topic-B")==64);
  }
  std::filesystem::remove(sequencePath);
 }
 auto senderTransport=std::make_shared<Memory>(),receiverTransport=std::make_shared<Memory>();
 Node sender(Config{},senderTransport,std::make_shared<Security>()),receiver(Config{},receiverTransport,std::make_shared<Security>());
 GPlatform::Events::EventBus senderBus,receiverBus;MessageSerializer serializer;std::string error;
 assert(senderBus.Schemas().Register<Message>(GPlatform::Events::EventSchemaDescriptor{"runtime.message","tests",1}));
 assert(receiverBus.Schemas().Register<Message>(GPlatform::Events::EventSchemaDescriptor{"runtime.message","tests",1}));EventRouteRule senderRule;senderRule.version=1;senderRule.channel="runtime.messages";senderRule.tenantId="tenant-a";assert(senderBus.Router().AddRule(typeid(Message),senderRule));EventRouteRule receiverRule=senderRule;assert(receiverBus.Router().AddRule(typeid(Message),receiverRule));
 int delivered=0;auto subscription=receiverBus.Subscribe<Message>([&](const Message&m){delivered=m.value;});
 GPlatform::Events::EventContext context;context.eventType="runtime.message";context.source="distributed-test";context.sequence=1;context.channel="runtime.messages";context.tenantId="tenant-a";
 auto sent=senderBus.PublishDistributed(Message{73},context,sender,"receiver","events",{},serializer,error);
 assert(sent.status==GPlatform::Events::EventStatus::Accepted);
 receiverTransport->inbound=senderTransport->sent;
 auto received=receiverBus.ReceiveDistributed<Message>(receiver,"sender","events",{},serializer,error);
 assert(received.status==GPlatform::Events::EventStatus::Delivered&&delivered==73);
 sender.Stop();receiver.Stop();senderBus.Shutdown();receiverBus.Shutdown();
}