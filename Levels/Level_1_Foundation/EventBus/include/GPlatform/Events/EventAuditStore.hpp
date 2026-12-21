#pragma once
#include "EventJournal.hpp"
#include "EventSecurity.hpp"
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace GPlatform::Events {

struct EventAuditStoreOptions {
    std::filesystem::path file;
    std::chrono::hours retention{24 * 90};
    std::size_t maxRecords = 100000;
    std::size_t maxQueryResults = 1000;
};

struct EventAuditFilter {
    std::optional<EventOperation> operation;
    std::string eventType;
    std::string subject;
    std::string tenantId;
    std::string workspaceId;
    std::string channel;
    std::uint64_t afterCursor = 0;
    std::size_t limit = 100;
};

struct EventAuditPage {
    std::vector<EventAuditRecord> records;
    std::uint64_t nextCursor = 0;
    bool hasMore = false;
};

// Durable, append-only audit sink. EventHistory remains a bounded in-memory
// diagnostic view; this store is the independent persistence path for audit
// metadata. Payloads are intentionally not persisted by this component.
class EventAuditStore final : public EventAuditSink {
public:
    explicit EventAuditStore(EventAuditStoreOptions options);

    void Record(const EventAuditRecord& record) noexcept override;

    bool Query(EventPrincipal principal,
               const EventAccessController& accessController,
               const EventAuditFilter& filter,
               EventAuditPage& page,
               std::string& error) const;

    bool PurgeExpired(EventPrincipal principal,
                      const EventAccessController& accessController,
                      std::chrono::system_clock::time_point now,
                      std::string& error);

    std::size_t Size() const noexcept;
    std::uint64_t LastCursor() const noexcept;
    std::string LastError() const;

private:
    struct Entry {
        JournalRecord journal;
        EventAuditRecord record;
    };

    static bool Encode(std::uint64_t cursor, const EventAuditRecord& record,
                       std::vector<std::byte>& payload, std::string& error);
    static bool Decode(const JournalRecord& journal, std::uint64_t& cursor,
                       EventAuditRecord& record, std::string& error);
    static EventAuditRecord Redact(EventAuditRecord record);
    bool ApplyRetentionLocked(std::chrono::system_clock::time_point now,
                              std::string& error);
    void RebuildIndexesLocked();
    void AddToIndexesLocked(const EventAuditRecord& record);
    bool Authorize(const EventPrincipal& principal,
                   const EventAccessController& accessController,
                   EventOperation operation,
                   const EventAuditRecord* record,
                   std::string& error) const;

    EventAuditStoreOptions options_;
    mutable std::mutex mutex_;
    EventJournal journal_;
    std::vector<Entry> entries_;
    std::unordered_map<std::uint64_t, std::size_t> byCursor_;
    std::unordered_map<std::string, std::vector<std::uint64_t>> byEventType_;
    std::unordered_map<std::string, std::vector<std::uint64_t>> bySubject_;
    std::unordered_map<std::string, std::vector<std::uint64_t>> byTenant_;
    std::unordered_map<std::string, std::vector<std::uint64_t>> byWorkspace_;
    std::unordered_map<std::string, std::vector<std::uint64_t>> byChannel_;
    std::unordered_map<unsigned, std::vector<std::uint64_t>> byOperation_;
    std::uint64_t nextCursor_ = 1;
    std::string lastError_;
    bool healthy_ = true;
};

} // namespace GPlatform::Events
