#pragma once
#include "../EventJournal.hpp"
#include "../EventId.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <utility>
namespace GPlatform::Events::Distributed {
enum class PeerEventDecision { New, Duplicate, Stale, Conflict };
struct PeerStateRetentionMetrics{std::size_t processedScopes=0,topics=0,eventIdentities=0,retainedBytes=0;};
class PeerStateStore final {
public:
 explicit PeerStateStore(std::filesystem::path);
 PeerStateStore(const PeerStateStore&)=delete;PeerStateStore&operator=(const PeerStateStore&)=delete;
 PeerEventDecision Inspect(const std::string&,const std::string&,const std::string&,EventId,std::uint64_t)const;
 bool CommitProcessed(const std::string&,const std::string&,const std::string&,EventId,std::uint64_t);
 bool CommitProcessedAndReceived(const std::string&,const std::string&,const std::string&,const std::string&,EventId,std::uint64_t);
 std::uint64_t LastSequence(const std::string&,const std::string&,const std::string&)const;
 // Durable transport high-water marks. A received sequence is committed only
 // after the application has durably processed the corresponding event.
 std::uint64_t LastSentSequence(const std::string&,const std::string&)const;
 bool CommitSent(const std::string&,const std::string&,std::uint64_t);
 std::uint64_t LastReceivedSequence(const std::string&,const std::string&)const;
 bool CommitReceived(const std::string&,const std::string&,std::uint64_t);
 // Administrative removal is safe only after revoking the peer credential/session.
 bool ForgetPeer(const std::string&);
 bool ContainsPeer(const std::string&)const;
 std::size_t PeerCount()const;
 // Keep the newest event-id deduplication window per peer/partition/consumer scope.
 // The sequence high-watermark remains durable when old event identities expire.
 static constexpr std::size_t MaxIdentityBytes=4096;
 static constexpr std::size_t MaxRememberedEventsPerScope=4096;
 static constexpr std::size_t MaxScopesPerPeer=256;
 static constexpr std::size_t MaxTopicsPerPeer=256;
 static constexpr std::size_t MaxRetainedBytesPerPeer=4u*1024u*1024u;
 static constexpr std::size_t MaxPeers=1024;
 bool Compact(const std::filesystem::path& backupPath,std::string& error);
 bool RestoreBackup(const std::filesystem::path& backupPath,std::string& error);
 PeerStateRetentionMetrics RetentionMetrics(const std::string&peer)const;
 JournalStorageMetrics StorageMetrics()const noexcept;
private:
 struct Scope{std::string peer,partition,consumer;bool operator<(const Scope&o)const noexcept{return peer<o.peer||(peer==o.peer&&(partition<o.partition||(partition==o.partition&&consumer<o.consumer)));}};
 std::size_t RetainedBytesForPeerLocked(const std::string&)const;
 bool CanAddScopeLocked(const Scope&,EventId)const;
 bool CanAddTopicLocked(const std::string&,const std::string&,bool sent)const;
 struct Entry{std::uint64_t sequence=0;};bool Load();mutable std::mutex mutex_;EventJournal journal_;std::map<Scope,std::uint64_t>last_;std::map<Scope,std::map<std::uint64_t,Entry>>processed_;std::map<std::pair<std::string,std::string>,std::uint64_t>sent_,received_;
};
} // namespace GPlatform::Events::Distributed
