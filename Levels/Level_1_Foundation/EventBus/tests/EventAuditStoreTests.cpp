#include <GPlatform/Events/EventAuditStore.hpp>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-audit-store-tests-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};
}

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "EventAuditStoreTests failed at line " << __LINE__ \
                  << ": " #condition << std::endl; \
        return __LINE__; \
    } \
} while (false)

using namespace GPlatform::Events;

class AllowAudit final : public EventAccessController {
public:
    bool Authenticate(EventPrincipal& principal, std::string& reason) const override {
        if (principal.subject.empty()) { reason = "missing subject"; return false; }
        principal.authenticated = true;
        return true;
    }
    bool Authorize(const EventAuthorizationRequest& request, std::string& reason) const override {
        if (!request.principal.authenticated) { reason = "not authenticated"; return false; }
        if (denyReplay && request.operation == EventOperation::Replay) {
            reason = "replay denied";
            return false;
        }
        if (denyDelete && request.operation == EventOperation::Delete) {
            reason = "delete denied";
            return false;
        }
        return true;
    }
    bool denyReplay = false;
    bool denyDelete = false;
};

int main() {
    TemporaryDirectory temporary;
    const auto path = temporary.path / "event-audit-store.bin";
    std::error_code ec;
    std::filesystem::remove(path, ec);
    EventAuditStoreOptions options;
    options.file = path;
    options.retention = std::chrono::hours(24 * 365);
    options.maxRecords = 3;
    options.maxQueryResults = 10;
    AllowAudit access;
    EventPrincipal principal;
    principal.subject = "audit-reader";
    principal.tenantId = "tenant-a";
    principal.workspaceId = "workspace-a";
    {
        EventAuditStore store(options);
        EventAuditRecord first;
        first.operation = EventOperation::Publish;
        first.eventId = EventId{101};
        first.eventType = "scene.saved";
        first.subject = "editor";
        first.source = "studio";
        first.tenantId = "tenant-a";
        first.workspaceId = "workspace-a";
        first.channel = "project";
        first.outcome = "delivered";
        first.reason = "saved";
        first.classification = DataClassification::Internal;
        store.Record(first);
        CHECK(store.Size() == 1 && store.LastCursor() == 1);

        EventAuditRecord confidential = first;
        confidential.eventId = EventId{102};
        confidential.eventType = "credential.updated";
        confidential.subject = "sensitive-user";
        confidential.source = "auth-provider";
        confidential.classification = DataClassification::Confidential;
        store.Record(confidential);
        CHECK(store.Size() == 2 && store.LastCursor() == 2);

        EventAuditRecord third = first;
        third.eventId = EventId{103};
        third.eventType = "scene.exported";
        store.Record(third);
        EventAuditRecord restricted = first;
        restricted.eventId = EventId{104};
        restricted.eventType = "restricted.audit";
        restricted.classification = DataClassification::Restricted;
        store.Record(restricted);
        CHECK(store.Size() == 3 && store.LastCursor() == 4);
    }

    {
        EventAuditStore reopened(options);
        CHECK(reopened.Size() == 3);
        CHECK(reopened.LastCursor() == 4);
        EventAuditFilter filter;
        filter.afterCursor = 1;
        EventAuditPage page;
        std::string error;
        CHECK(reopened.Query(principal, access, filter, page, error));
        CHECK(page.records.size() == 2);
        CHECK(page.records[0].cursor == 2);
        CHECK(page.records[0].subject.empty());
        CHECK(page.records[0].source.empty());
        CHECK(page.records[0].reason == "redacted by event classification policy");
        CHECK(page.records[1].cursor == 3);
        CHECK(page.nextCursor == 3);

        EventPrincipal globalPrincipal;
        globalPrincipal.subject = "audit-admin";
        EventAuditFilter restrictedFilter;
        restrictedFilter.eventType = "restricted.audit";
        CHECK(reopened.Query(globalPrincipal, access, restrictedFilter, page, error));
        CHECK(page.records.size() == 1 && page.records.front().cursor == 4);
        CHECK(page.records.front().tenantId.empty());
        CHECK(page.records.front().workspaceId.empty());
        CHECK(page.records.front().channel.empty());

        EventAuditFilter crossTenant;
        crossTenant.tenantId = "tenant-b";
        CHECK(!reopened.Query(principal, access, crossTenant, page, error));

        filter = {};
        filter.eventType = "scene.exported";
        CHECK(reopened.Query(principal, access, filter, page, error));
        CHECK(page.records.size() == 1 && page.records.front().eventId == EventId{103});

        access.denyReplay = true;
        CHECK(reopened.Query(principal, access, {}, page, error));
        CHECK(page.records.empty());
        access.denyReplay = false;

        access.denyDelete = true;
        CHECK(!reopened.PurgeExpired(globalPrincipal, access,
            std::chrono::system_clock::now() + std::chrono::hours(24 * 500), error));
        access.denyDelete = false;
        CHECK(!reopened.PurgeExpired(principal, access,
            std::chrono::system_clock::now() + std::chrono::hours(24 * 500), error));
        CHECK(reopened.PurgeExpired(globalPrincipal, access,
            std::chrono::system_clock::now() + std::chrono::hours(24 * 500), error));
        CHECK(reopened.Size() == 0);
        CHECK(reopened.LastCursor() == 4);
    }
    {
        EventAuditStore reopened(options);
        CHECK(reopened.Size() == 0);
        CHECK(reopened.LastCursor() == 4);
        EventAuditRecord next;
        next.eventType = "after.retention";
        next.operation = EventOperation::Manage;
        next.at = std::chrono::system_clock::now();
        reopened.Record(next);
        CHECK(reopened.LastCursor() == 5);
    }

    const auto retentionPath = temporary.path / "event-audit-retention.bin";
    std::filesystem::remove(retentionPath, ec);
    EventAuditStoreOptions retentionOptions;
    retentionOptions.file = retentionPath;
    retentionOptions.retention = std::chrono::hours(1);
    retentionOptions.maxRecords = 10;
    {
        EventAuditStore store(retentionOptions);
        const auto now = std::chrono::system_clock::now();
        EventAuditRecord recent;
        recent.eventType = "retention.recent";
        recent.at = now;
        store.Record(recent);
        EventAuditRecord stale = recent;
        stale.eventType = "retention.stale";
        stale.at = now - std::chrono::hours(24);
        store.Record(stale);
        EventAuditRecord newest = recent;
        newest.eventType = "retention.newest";
        newest.at = now;
        store.Record(newest);
        CHECK(store.Size() == 2 && store.LastCursor() == 3);
    }
    {
        EventAuditStore reopened(retentionOptions);
        EventPrincipal reader;
        reader.subject = "retention-reader";
        EventAuditPage page;
        std::string error;
        CHECK(reopened.Query(reader, access, {}, page, error));
        CHECK(page.records.size() == 2);
        CHECK(page.records[0].cursor == 1);
        CHECK(page.records[1].cursor == 3);
        CHECK(reopened.LastCursor() == 3);
    }
}
