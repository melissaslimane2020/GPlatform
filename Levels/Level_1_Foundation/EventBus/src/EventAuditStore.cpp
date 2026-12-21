#include "GPlatform/Events/EventAuditStore.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <utility>

namespace GPlatform::Events {
namespace {
constexpr char AuditJournalType[] = "gplatform.event.audit.v1";
constexpr char AuditCursorType[] = "gplatform.event.audit.cursor.v1";
constexpr std::size_t MaxAuditStringBytes = 4096;

void PutU8(std::vector<std::byte>& out, std::uint8_t value) {
    out.push_back(static_cast<std::byte>(value));
}
void PutU32(std::vector<std::byte>& out, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        out.push_back(static_cast<std::byte>((value >> (i * 8)) & 0xff));
}
void PutU64(std::vector<std::byte>& out, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i)
        out.push_back(static_cast<std::byte>((value >> (i * 8)) & 0xff));
}
bool PutString(std::vector<std::byte>& out, const std::string& value) {
    if (value.size() > MaxAuditStringBytes ||
        value.size() > std::numeric_limits<std::uint32_t>::max()) return false;
    PutU32(out, static_cast<std::uint32_t>(value.size()));
    for (unsigned char c : value) out.push_back(static_cast<std::byte>(c));
    return true;
}
bool GetU8(std::span<const std::byte> data, std::size_t& offset, std::uint8_t& value) {
    if (offset >= data.size()) return false;
    value = std::to_integer<std::uint8_t>(data[offset++]);
    return true;
}
bool GetU32(std::span<const std::byte> data, std::size_t& offset, std::uint32_t& value) {
    if (data.size() - offset < 4) return false;
    value = 0;
    for (unsigned i = 0; i < 4; ++i)
        value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset++])) << (i * 8);
    return true;
}
bool GetU64(std::span<const std::byte> data, std::size_t& offset, std::uint64_t& value) {
    if (data.size() - offset < 8) return false;
    value = 0;
    for (unsigned i = 0; i < 8; ++i)
        value |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(data[offset++])) << (i * 8);
    return true;
}
bool GetString(std::span<const std::byte> data, std::size_t& offset, std::string& value) {
    std::uint32_t size = 0;
    if (!GetU32(data, offset, size) || size > MaxAuditStringBytes || data.size() - offset < size)
        return false;
    value.clear();
    value.reserve(size);
    for (std::uint32_t i = 0; i < size; ++i)
        value.push_back(static_cast<char>(std::to_integer<unsigned char>(data[offset++])));
    return true;
}
bool Matches(const EventAuditRecord& record, const EventAuditFilter& filter) {
    return (!filter.operation || record.operation == *filter.operation) &&
           (filter.eventType.empty() || record.eventType == filter.eventType) &&
           (filter.subject.empty() || record.subject == filter.subject) &&
           (filter.tenantId.empty() || record.tenantId == filter.tenantId) &&
           (filter.workspaceId.empty() || record.workspaceId == filter.workspaceId) &&
           (filter.channel.empty() || record.channel == filter.channel);
}
template<class Map>
const std::vector<std::uint64_t>* FindIndex(const Map& index, const std::string& key) {
    if (key.empty()) return nullptr;
    const auto it = index.find(key);
    return it == index.end() ? nullptr : &it->second;
}
} // namespace

EventAuditStore::EventAuditStore(EventAuditStoreOptions options)
    : options_(std::move(options)), journal_(options_.file) {
    if (options_.file.empty() || options_.retention.count() <= 0 ||
        options_.maxRecords == 0 || options_.maxQueryResults == 0)
        throw std::invalid_argument("EventAuditStore requires a path and positive retention/record limits");

    std::string error;
    bool decodeOk = true;
    const bool replayOk = journal_.Replay([this, &error, &decodeOk](const JournalRecord& journalRecord) {
            if (journalRecord.type == AuditCursorType) {
                std::uint64_t highWater = 0;
                std::size_t offset = 0;
                if (!GetU64(journalRecord.payload, offset, highWater) ||
                    offset != journalRecord.payload.size() ||
                    highWater + (highWater != std::numeric_limits<std::uint64_t>::max()) < nextCursor_) {
                    error = "Malformed or regressing audit cursor checkpoint";
                    decodeOk = false;
                    return false;
                }
                if (highWater == std::numeric_limits<std::uint64_t>::max()) {
                    error = "Audit cursor checkpoint exhausted the cursor space";
                    decodeOk = false;
                    return false;
                }
                nextCursor_ = std::max(nextCursor_, highWater + 1);
                return true;
            }
            std::uint64_t cursor = 0;
            EventAuditRecord record;
            if (!Decode(journalRecord, cursor, record, error)) { decodeOk = false; return false; }
            if (cursor == 0 || cursor < nextCursor_ ||
                (!entries_.empty() && cursor <= entries_.back().record.cursor)) {
                error = "Audit cursor is zero, duplicated, or out of order";
                decodeOk = false;
                return false;
            }
            record.cursor = cursor;
            entries_.push_back({journalRecord, std::move(record)});
            nextCursor_ = cursor + 1;
            return true;
        }, error);
    if (!replayOk || !decodeOk) {
        throw std::runtime_error("Cannot recover durable event audit store: " + error);
    }
    RebuildIndexesLocked();
    if (!ApplyRetentionLocked(std::chrono::system_clock::now(), error)) {
        healthy_ = false;
        lastError_ = std::move(error);
    }
}

EventAuditRecord EventAuditStore::Redact(EventAuditRecord record) {
    const auto classification = static_cast<unsigned>(record.classification);
    if (classification >= static_cast<unsigned>(DataClassification::Confidential)) {
        record.subject.clear();
        record.source.clear();
        record.reason = "redacted by event classification policy";
    }
    if (classification >= static_cast<unsigned>(DataClassification::Restricted)) {
        record.tenantId.clear();
        record.workspaceId.clear();
        record.channel.clear();
    }
    return record;
}

bool EventAuditStore::Encode(std::uint64_t cursor, const EventAuditRecord& record,
                             std::vector<std::byte>& payload, std::string& error) {
    if (cursor == 0 || static_cast<unsigned>(record.operation) >
                           static_cast<unsigned>(EventOperation::Manage) ||
        static_cast<unsigned>(record.classification) >
                           static_cast<unsigned>(DataClassification::Restricted)) {
        error = "Audit record contains an invalid cursor, operation, or classification";
        return false;
    }
    const auto at = std::chrono::duration_cast<std::chrono::milliseconds>(
        record.at.time_since_epoch()).count();
    payload.clear();
    payload.reserve(64 + record.eventType.size() + record.subject.size() +
                    record.source.size() + record.tenantId.size() +
                    record.workspaceId.size() + record.channel.size() +
                    record.outcome.size() + record.reason.size());
    PutU64(payload, cursor);
    PutU8(payload, static_cast<std::uint8_t>(record.operation));
    PutU64(payload, record.eventId.value);
    PutU64(payload, static_cast<std::uint64_t>(at));
    PutU8(payload, static_cast<std::uint8_t>(record.classification));
    if (!PutString(payload, record.eventType) || !PutString(payload, record.subject) ||
        !PutString(payload, record.source) || !PutString(payload, record.tenantId) ||
        !PutString(payload, record.workspaceId) || !PutString(payload, record.channel) ||
        !PutString(payload, record.outcome) || !PutString(payload, record.reason)) {
        error = "Audit record contains a string larger than the 4096-byte field limit";
        payload.clear();
        return false;
    }
    return true;
}

bool EventAuditStore::Decode(const JournalRecord& journal, std::uint64_t& cursor,
                             EventAuditRecord& record, std::string& error) {
    if (journal.type != AuditJournalType) {
        error = "Unexpected record type in event audit journal";
        return false;
    }
    const std::span<const std::byte> data(journal.payload);
    std::size_t offset = 0;
    std::uint8_t operation = 0, classification = 0;
    std::uint64_t eventId = 0, timestamp = 0;
    if (!GetU64(data, offset, cursor) || !GetU8(data, offset, operation) ||
        !GetU64(data, offset, eventId) || !GetU64(data, offset, timestamp) ||
        !GetU8(data, offset, classification) ||
        operation > static_cast<unsigned>(EventOperation::Manage) ||
        classification > static_cast<unsigned>(DataClassification::Restricted) ||
        !GetString(data, offset, record.eventType) ||
        !GetString(data, offset, record.subject) ||
        !GetString(data, offset, record.source) ||
        !GetString(data, offset, record.tenantId) ||
        !GetString(data, offset, record.workspaceId) ||
        !GetString(data, offset, record.channel) ||
        !GetString(data, offset, record.outcome) ||
        !GetString(data, offset, record.reason) || offset != data.size()) {
        error = "Malformed or unsupported event audit journal record";
        return false;
    }
    record.operation = static_cast<EventOperation>(operation);
    record.eventId = EventId{eventId};
    record.at = std::chrono::system_clock::time_point(
        std::chrono::milliseconds(static_cast<std::int64_t>(timestamp)));
    record.classification = static_cast<DataClassification>(classification);
    record.cursor = cursor;
    return cursor != 0;
}

void EventAuditStore::AddToIndexesLocked(const EventAuditRecord& record) {
    byCursor_[record.cursor] = entries_.size() - 1;
    byEventType_[record.eventType].push_back(record.cursor);
    bySubject_[record.subject].push_back(record.cursor);
    byTenant_[record.tenantId].push_back(record.cursor);
    byWorkspace_[record.workspaceId].push_back(record.cursor);
    byChannel_[record.channel].push_back(record.cursor);
    byOperation_[static_cast<unsigned>(record.operation)].push_back(record.cursor);
}

void EventAuditStore::RebuildIndexesLocked() {
    byCursor_.clear();
    byEventType_.clear();
    bySubject_.clear();
    byTenant_.clear();
    byWorkspace_.clear();
    byChannel_.clear();
    byOperation_.clear();
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        byCursor_[entries_[i].record.cursor] = i;
        const auto& record = entries_[i].record;
        byEventType_[record.eventType].push_back(record.cursor);
        bySubject_[record.subject].push_back(record.cursor);
        byTenant_[record.tenantId].push_back(record.cursor);
        byWorkspace_[record.workspaceId].push_back(record.cursor);
        byChannel_[record.channel].push_back(record.cursor);
        byOperation_[static_cast<unsigned>(record.operation)].push_back(record.cursor);
    }
}

bool EventAuditStore::ApplyRetentionLocked(std::chrono::system_clock::time_point now,
                                           std::string& error) {
    const auto cutoff = now - options_.retention;
    std::vector<std::size_t> keepIndices;
    keepIndices.reserve(std::min(entries_.size(), options_.maxRecords));
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].record.at >= cutoff) keepIndices.push_back(i);
    }
    if (keepIndices.size() > options_.maxRecords) {
        keepIndices.erase(keepIndices.begin(),
                          keepIndices.begin() + static_cast<std::ptrdiff_t>(keepIndices.size() - options_.maxRecords));
    }
    if (keepIndices.size() == entries_.size()) return true;

    std::vector<JournalRecord> retained;
    retained.reserve(keepIndices.size() + (nextCursor_ > 1 ? 1u : 0u));
    for (const auto index : keepIndices) retained.push_back(entries_[index].journal);
    if (nextCursor_ > 1) {
        std::vector<std::byte> checkpoint;
        PutU64(checkpoint, nextCursor_ - 1);
        retained.push_back(JournalRecord{0, AuditCursorType, std::move(checkpoint)});
    }
    if (!journal_.Rewrite(retained, error)) return false;

    std::vector<Entry> replacement;
    replacement.reserve(keepIndices.size());
    for (const auto index : keepIndices) replacement.push_back(std::move(entries_[index]));
    entries_ = std::move(replacement);
    RebuildIndexesLocked();
    return true;
}

void EventAuditStore::Record(const EventAuditRecord& incoming) noexcept {
    try {
        std::scoped_lock lock(mutex_);
        if (!healthy_ || nextCursor_ == std::numeric_limits<std::uint64_t>::max()) {
            lastError_ = "Event audit store is unhealthy or its cursor space is exhausted";
            return;
        }
        const auto record = Redact(incoming);
        std::vector<std::byte> payload;
        std::string error;
        const auto cursor = nextCursor_;
        if (!Encode(cursor, record, payload, error)) {
            lastError_ = std::move(error);
            return;
        }
        std::uint64_t physicalSequence = 0;
        const auto status = journal_.AppendDetailed(AuditJournalType, payload, &physicalSequence);
        if (status != JournalAppendStatus::Committed) {
            lastError_ = status == JournalAppendStatus::DurabilityUncertain
                ? "Audit append durability is uncertain; store is disabled until reopened"
                : "Audit record was not committed";
            if (status == JournalAppendStatus::DurabilityUncertain) healthy_ = false;
            return;
        }
        EventAuditRecord stored = record;
        stored.cursor = cursor;
        entries_.push_back({JournalRecord{physicalSequence, AuditJournalType, std::move(payload)},
                            std::move(stored)});
        ++nextCursor_;
        AddToIndexesLocked(entries_.back().record);
        if (!ApplyRetentionLocked(std::chrono::system_clock::now(), error))
            lastError_ = "Audit record committed, but retention compaction failed: " + error;
        else
            lastError_.clear();
    } catch (const std::exception& exception) {
        std::scoped_lock lock(mutex_);
        lastError_ = exception.what();
    } catch (...) {
        std::scoped_lock lock(mutex_);
        lastError_ = "Unknown failure while recording an audit event";
    }
}

bool EventAuditStore::Authorize(const EventPrincipal& principal,
                                const EventAccessController& accessController,
                                EventOperation operation,
                                const EventAuditRecord* record,
                                std::string& error) const {
    EventPrincipal authenticated = principal;
    if (!accessController.Authenticate(authenticated, error)) {
        if (error.empty()) error = "Audit principal authentication failed";
        return false;
    }
    EventAuthorizationRequest request;
    request.operation = operation;
    request.principal = std::move(authenticated);
    if (record) {
        request.eventType = record->eventType;
        request.channel = record->channel;
        request.context.id = record->eventId;
        request.context.eventType = record->eventType;
        request.context.source = record->source;
        request.context.tenantId = record->tenantId;
        request.context.workspaceId = record->workspaceId;
        request.context.channel = record->channel;
        request.context.classification = record->classification;
    }
    if (!accessController.Authorize(request, error)) {
        if (error.empty()) error = "Audit operation is not authorized";
        return false;
    }
    return true;
}

bool EventAuditStore::Query(EventPrincipal principal,
                            const EventAccessController& accessController,
                            const EventAuditFilter& filter,
                            EventAuditPage& page,
                            std::string& error) const {
    error.clear();
    page = {};
    EventPrincipal authenticated = principal;
    if (!accessController.Authenticate(authenticated, error)) {
        if (error.empty()) error = "Audit principal authentication failed";
        return false;
    }
    EventAuditFilter scopedFilter = filter;
    if (!authenticated.tenantId.empty()) {
        if (!scopedFilter.tenantId.empty() && scopedFilter.tenantId != authenticated.tenantId) {
            error = "Audit query tenant does not match the authenticated principal";
            return false;
        }
        scopedFilter.tenantId = authenticated.tenantId;
    }
    if (!authenticated.workspaceId.empty()) {
        if (!scopedFilter.workspaceId.empty() && scopedFilter.workspaceId != authenticated.workspaceId) {
            error = "Audit query workspace does not match the authenticated principal";
            return false;
        }
        scopedFilter.workspaceId = authenticated.workspaceId;
    }
    const auto limit = std::min(scopedFilter.limit, options_.maxQueryResults);
    std::scoped_lock lock(mutex_);

    const std::vector<std::uint64_t>* candidates = nullptr;
    const auto choose = [&candidates](const std::vector<std::uint64_t>* index) {
        if (index && (!candidates || index->size() < candidates->size())) candidates = index;
    };
    if (scopedFilter.operation) {
        const auto it = byOperation_.find(static_cast<unsigned>(*scopedFilter.operation));
        if (it != byOperation_.end()) choose(&it->second);
        else return true;
    }
    choose(FindIndex(byEventType_, scopedFilter.eventType));
    choose(FindIndex(bySubject_, scopedFilter.subject));
    choose(FindIndex(byTenant_, scopedFilter.tenantId));
    choose(FindIndex(byWorkspace_, scopedFilter.workspaceId));
    choose(FindIndex(byChannel_, scopedFilter.channel));

    const auto consider = [&](const Entry& entry) {
        const auto& record = entry.record;
        if (record.cursor <= scopedFilter.afterCursor || !Matches(record, scopedFilter)) return false;
        return true;
    };
    if (!candidates) {
        for (const auto& entry : entries_) {
            if (!consider(entry)) continue;
            if (!Authorize(authenticated, accessController, EventOperation::Replay, &entry.record, error)) {
                error.clear();
                continue;
            }
            if (page.records.size() == limit) { page.hasMore = true; break; }
            page.records.push_back(entry.record);
            page.nextCursor = entry.record.cursor;
        }
    } else {
        for (const auto cursor : *candidates) {
            const auto found = byCursor_.find(cursor);
            if (found == byCursor_.end()) continue;
            const auto& entry = entries_[found->second];
            if (!consider(entry)) continue;
            if (!Authorize(authenticated, accessController, EventOperation::Replay, &entry.record, error)) {
                error.clear();
                continue;
            }
            if (page.records.size() == limit) { page.hasMore = true; break; }
            page.records.push_back(entry.record);
            page.nextCursor = entry.record.cursor;
        }
    }
    return true;
}

bool EventAuditStore::PurgeExpired(EventPrincipal principal,
                                   const EventAccessController& accessController,
                                   std::chrono::system_clock::time_point now,
                                   std::string& error) {
    error.clear();
    EventPrincipal authenticated = principal;
    if (!accessController.Authenticate(authenticated, error)) {
        if (error.empty()) error = "Audit principal authentication failed";
        return false;
    }
    if (!authenticated.tenantId.empty() || !authenticated.workspaceId.empty()) {
        error = "Global audit retention deletion requires an unscoped administrator principal";
        return false;
    }
    EventAuthorizationRequest request;
    request.operation = EventOperation::Delete;
    request.principal = std::move(authenticated);
    if (!accessController.Authorize(request, error)) {
        if (error.empty()) error = "Audit retention deletion is not authorized";
        return false;
    }
    std::scoped_lock lock(mutex_);
    return ApplyRetentionLocked(now, error);
}

std::size_t EventAuditStore::Size() const noexcept {
    std::scoped_lock lock(mutex_);
    return entries_.size();
}
std::uint64_t EventAuditStore::LastCursor() const noexcept {
    std::scoped_lock lock(mutex_);
    return nextCursor_ - 1;
}
std::string EventAuditStore::LastError() const {
    std::scoped_lock lock(mutex_);
    return lastError_;
}

} // namespace GPlatform::Events
