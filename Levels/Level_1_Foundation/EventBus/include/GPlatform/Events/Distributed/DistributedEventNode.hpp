#pragma once
#include "DistributedEventConfig.hpp"
#include "DistributedEventProtocol.hpp"
#include "DistributedEventSecurity.hpp"
#include "DistributedEventTransport.hpp"
#include "PeerStateStore.hpp"
#include <algorithm>
#include <chrono>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <stop_token>
#include <utility>
#include <vector>
namespace GPlatform::Events::Distributed {class Node final{public:Node(Config c,std::shared_ptr<Transport>t,std::shared_ptr<SecurityProvider>s,std::shared_ptr<PeerStateStore> state={}):config_(c),transport_(std::move(t)),security_(std::move(s)),peerState_(std::move(state)){}bool Valid()const noexcept{return config_.Valid()&&transport_&&(!config_.requireAuthentication||security_);}
bool Send(std::string_view peer,std::string_view topic,std::span<const std::byte>proof,std::span<const std::byte>frame,std::string&error){
 return Send(peer,topic,proof,frame,error,std::stop_token{},std::chrono::steady_clock::time_point::max());
}
bool Send(std::string_view peer,std::string_view topic,std::span<const std::byte>proof,std::span<const std::byte>frame,std::string&error,std::stop_token stop,std::chrono::steady_clock::time_point deadline){
 if(!Valid()||peer.empty()||topic.empty()||peer.size()>PeerStateStore::MaxIdentityBytes||topic.size()>PeerStateStore::MaxIdentityBytes){error="Invalid distributed destination";return false;}
 std::unique_lock<std::timed_mutex> serial(sendMutex_,std::defer_lock);
 while(!serial.try_lock_for(std::chrono::milliseconds(2))){if(stop.stop_requested()||std::chrono::steady_clock::now()>=deadline){error="Distributed send cancelled while waiting for the send gate";return false;}}
 if(stop.stop_requested()||std::chrono::steady_clock::now()>=deadline){error="Distributed send cancelled before transport";return false;}
 if(security_&&(!security_->AuthenticateOutbound(peer,proof)||!security_->Authorize(peer,topic))){error="Peer authentication or authorization failed";return false;}
 FrameHeader h;std::span<const std::byte>payload;if(!DecodeFrame(frame,h,payload,config_.maxFrameBytes)){error="Outbound frame is invalid";return false;}
 {std::scoped_lock l(mutex_);auto i=sent_.find({std::string(peer),std::string(topic)});if(h.flags>2){error="Unknown distributed frame flags";return false;}const auto durableLast=peerState_?peerState_->LastSentSequence(std::string(peer),std::string(topic)):0;const auto last=std::max(i==sent_.end()?std::uint64_t{0}:i->second,durableLast);if(h.sequence<last||(h.sequence==last&&(h.flags&2u)==0)){error="Outbound sequence is stale or is a non-retry duplicate";return false;}std::set<std::string> peers;for(const auto&entry:sent_)peers.insert(entry.first.first);for(const auto&entry:received_)peers.insert(entry.first.first);const bool knownPeer=peers.contains(std::string(peer))||(peerState_&&peerState_->ContainsPeer(std::string(peer)));const auto peerCount=std::max(peers.size(),peerState_?peerState_->PeerCount():std::size_t{0});const bool newPeer=!knownPeer;if(newPeer&&peerCount>=config_.maxPeerStates){error="Peer sequence-state limit reached";return false;}}
 if(stop.stop_requested()||std::chrono::steady_clock::now()>=deadline){error="Distributed send cancelled before frame protection";return false;}
 std::vector<std::byte>protectedFrame;if(security_){if(!security_->ProtectFrame(peer,topic,proof,frame,protectedFrame,error))return false;}else protectedFrame.assign(frame.begin(),frame.end());
 if(stop.stop_requested()||std::chrono::steady_clock::now()>=deadline){error="Distributed send cancelled before transport write";return false;}
 if(protectedFrame.size()>config_.maxFrameBytes){error="Protected frame exceeds bounds";return false;}
 if(peerState_&&!peerState_->CommitSent(std::string(peer),std::string(topic),h.sequence)){error="Could not durably reserve outbound sequence";return false;}
 if(!transport_->Send(protectedFrame,error,stop,deadline))return false;
 {std::scoped_lock l(mutex_);auto&last=sent_[{std::string(peer),std::string(topic)}];if(h.sequence>last)last=h.sequence;}
 return true;
}
bool Receive(std::string_view peer,std::string_view topic,std::span<const std::byte>proof,std::vector<std::byte>&payload,std::string&error,FrameHeader*receivedHeader=nullptr){if(!Valid()||peer.empty()||topic.empty()||peer.size()>PeerStateStore::MaxIdentityBytes||topic.size()>PeerStateStore::MaxIdentityBytes){error="Invalid distributed source";return false;}std::scoped_lock serial(receiveMutex_);std::vector<std::byte>frame;if(!transport_->Receive(frame,error))return false;if(frame.size()>config_.maxFrameBytes){error="Inbound frame exceeds bounds";return false;}if(config_.requireAuthentication&&!security_->ProvidesEmbeddedAuthentication()&&!security_->Authenticate(peer,proof)){error="Peer authentication failed";return false;}std::vector<std::byte>authenticatedFrame;if(security_){if(!security_->Authorize(peer,topic)||!security_->UnprotectFrame(peer,topic,proof,frame,authenticatedFrame,error)){if(error.empty())error="Inbound frame is unauthorized or failed authenticated decryption";return false;}}else authenticatedFrame=std::move(frame);if(authenticatedFrame.size()>config_.maxFrameBytes){error="Decrypted inbound frame exceeds bounds";return false;}FrameHeader h;std::span<const std::byte>view;if(!DecodeFrame(authenticatedFrame,h,view,config_.maxFrameBytes)){error="Inbound frame integrity check failed";return false;}{std::scoped_lock l(mutex_);auto i=received_.find({std::string(peer),std::string(topic)});if(h.flags>2){error="Unknown distributed frame flags";return false;}const auto durableLast=peerState_?peerState_->LastReceivedSequence(std::string(peer),std::string(topic)):0;const auto last=std::max(i==received_.end()?std::uint64_t{0}:i->second,durableLast);if(h.sequence<last||(h.sequence==last&&(h.flags&2u)==0)){error="Replay or out-of-order frame rejected";return false;}std::set<std::string> peers;for(const auto&entry:sent_)peers.insert(entry.first.first);for(const auto&entry:received_)peers.insert(entry.first.first);const bool knownPeer=peers.contains(std::string(peer))||(peerState_&&peerState_->ContainsPeer(std::string(peer)));const auto peerCount=std::max(peers.size(),peerState_?peerState_->PeerCount():std::size_t{0});const bool newPeer=!knownPeer;if(newPeer&&peerCount>=config_.maxPeerStates){error="Peer replay-state limit reached";return false;}auto&memoryLast=received_[{std::string(peer),std::string(topic)}];if(h.sequence>memoryLast)memoryLast=h.sequence;}if(receivedHeader)*receivedHeader=h;payload.assign(view.begin(),view.end());return true;}
bool ForgetPeerState(std::string_view peer){if(peer.empty()||peer.size()>PeerStateStore::MaxIdentityBytes)return false;std::scoped_lock serial(sendMutex_,receiveMutex_);if(!peerState_||!peerState_->ForgetPeer(std::string(peer)))return false;std::scoped_lock l(mutex_);for(auto i=sent_.begin();i!=sent_.end();)if(i->first.first==peer)i=sent_.erase(i);else ++i;for(auto i=received_.begin();i!=received_.end();)if(i->first.first==peer)i=received_.erase(i);else ++i;return true;}
// Atomically persist the processed event identity and transport receive sequence.
bool CommitProcessedFrame(std::string_view peer,std::string_view topic,std::string_view partition,std::string_view consumer,EventId id,std::uint64_t sequence){if(!peerState_||peer.empty()||topic.empty()||consumer.empty()||peer.size()>PeerStateStore::MaxIdentityBytes||topic.size()>PeerStateStore::MaxIdentityBytes||partition.size()>PeerStateStore::MaxIdentityBytes||consumer.size()>PeerStateStore::MaxIdentityBytes)return false;std::scoped_lock serial(receiveMutex_);{std::scoped_lock l(mutex_);auto observed=received_.find({std::string(peer),std::string(topic)});if(observed==received_.end()||sequence>observed->second)return false;}return peerState_->CommitProcessedAndReceived(std::string(peer),std::string(partition),std::string(consumer),std::string(topic),id,sequence);}
// Call only after the application has durably committed processing. Until
// then a restart may safely redeliver the frame (at-least-once semantics).
bool CommitReceivedSequence(std::string_view peer,std::string_view topic,std::uint64_t sequence){if(!peerState_||peer.empty()||topic.empty()||peer.size()>PeerStateStore::MaxIdentityBytes||topic.size()>PeerStateStore::MaxIdentityBytes)return false;std::scoped_lock serial(receiveMutex_);{std::scoped_lock l(mutex_);auto observed=received_.find({std::string(peer),std::string(topic)});if(observed==received_.end()||sequence>observed->second)return false;}return peerState_->CommitReceived(std::string(peer),std::string(topic),sequence);}
void Stop()noexcept{if(transport_)transport_->Close();}
private:Config config_;std::shared_ptr<Transport>transport_;std::shared_ptr<SecurityProvider>security_;std::shared_ptr<PeerStateStore>peerState_;std::mutex mutex_,receiveMutex_;std::timed_mutex sendMutex_;std::map<std::pair<std::string,std::string>,std::uint64_t>sent_,received_;};}