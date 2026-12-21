#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <memory>
#include <span>
#include <string>
#include <vector>
namespace GPlatform::Events {
struct JournalStorageMetrics { std::uint64_t fileBytes=0; std::int64_t fileModifiedAtUnixMs=0; };
struct JournalRecord { std::uint64_t sequence=0; std::string type; std::vector<std::byte> payload; };
enum class JournalAppendStatus { Committed, NotCommitted, DurabilityUncertain };
struct JournalRecoveryReport {
 bool repaired=false;
 std::uint64_t originalBytes=0;
 std::uint64_t recoveredBytes=0;
 std::uint64_t lastValidSequence=0;
 std::filesystem::path backupPath;
 std::string detail;
};
enum class JournalFaultPoint { BeforeWrite, AfterWriteBeforeFlush };
class EventJournalProcessLock;
class EventJournal final {
public:
 ~EventJournal();
 static constexpr std::uint64_t MaxFileBytes=8ull*1024*1024*1024;
 static constexpr std::uint32_t MaxRecordPayloadBytes=64u*1024*1024;
 using FaultInjector=std::function<bool(JournalFaultPoint)>;
 explicit EventJournal(std::filesystem::path file,FaultInjector faultInjector={});
 bool Append(std::string type,std::span<const std::byte> payload,std::uint64_t* sequence=nullptr);
 JournalAppendStatus AppendDetailed(std::string type,std::span<const std::byte> payload,std::uint64_t* sequence=nullptr);
 JournalAppendStatus LastAppendStatus() const noexcept;
 JournalRecoveryReport LastRecoveryReport() const;
 bool Replay(const std::function<bool(const JournalRecord&)>& visitor,std::string& error) const;
 bool Rewrite(const std::vector<JournalRecord>& records,std::string& error);
 bool BackupTo(const std::filesystem::path& backupPath,std::string& error) const;
 bool RestoreFrom(const std::filesystem::path& backupPath,std::string& error);
 JournalStorageMetrics StorageMetrics() const noexcept;
 std::uint64_t LastSequence() const noexcept;
 // Peak parser-owned type+payload bytes retained for the most recent Replay.
 std::size_t LastReplayPeakBufferedBytes() const noexcept { return lastReplayPeakBufferedBytes_.load(std::memory_order_relaxed); }
 const std::filesystem::path& Path() const noexcept { return file_; }
private:
 JournalRecoveryReport RecoverIncompleteTail();
 std::filesystem::path file_;
 // Holds an exclusive OS lock on "<journal>.lock" for this object's lifetime.
 std::unique_ptr<EventJournalProcessLock> processLock_;
 mutable std::mutex mutex_;
 std::uint64_t lastSequence_=0;
 JournalAppendStatus lastAppendStatus_=JournalAppendStatus::Committed;
 JournalRecoveryReport recoveryReport_{};
 bool healthy_=true;
 mutable std::atomic<std::size_t> lastReplayPeakBufferedBytes_{0};
 FaultInjector faultInjector_;
};
} // namespace GPlatform::Events
