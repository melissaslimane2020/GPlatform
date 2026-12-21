# EventAuditStore: durable audit storage contract

## Purpose and ownership

`EventHistory` is a bounded, in-memory diagnostic view. Its capacity limit and oldest-record eviction are not an audit-retention policy and must not be used as evidence that an event was durably recorded.

For persistent audit metadata, use `EventAuditStore` as an `EventAuditSink` and pass the shared instance through `EventBusConfig::auditSink`. The store writes versioned records to `EventJournal`; it does not persist arbitrary event payloads. The journal is reopened and replayed at construction, so committed audit metadata survives process restarts.

## Persistence and cursor semantics

- Each audit record has a stable, monotonically increasing cursor stored inside the record.
- The cursor is independent of the physical journal sequence, so compaction does not invalidate clients' `afterCursor` values.
- Retention compaction writes a high-water cursor checkpoint. This preserves the cursor even when all retained records are deleted and the journal is reopened.
- A durability-uncertain append disables further writes until the store is reopened and recovered.
- The sink interface is `noexcept` and cannot return append status to the publisher. Applications must monitor `LastError()` or wrap the store in a health monitor. A normal `EventBus::Publish` success is not proof that an independently configured audit sink committed.

## Configuration and retention

`EventAuditStoreOptions` requires a storage path and defines:
- a positive time-based retention window;
- a maximum number of retained records;
- a maximum query page size.

Retention is applied at startup and after appends. Compaction rewrites only retained records through the journal's durable rewrite path. If compaction fails, the committed audit record remains present and `LastError()` exposes the failure; the store does not silently claim that retention completed.

## Indexing and querying

Queries support filters for operation, event type, subject, tenant, workspace, and channel, plus `afterCursor` pagination. The store rebuilds in-memory indexes from the durable journal at startup and updates them on append and compaction. The indexes cover event type, subject, tenant, workspace, channel, operation, and cursor.

Every query authenticates the supplied principal and authorizes replay against each matching record through `EventAccessController`. If the authenticated principal carries tenant or workspace scope, the query is automatically constrained to that scope; an explicit conflicting filter is rejected. Explicit retention deletion requires `EventOperation::Delete` authorization and an authenticated administrator principal without tenant or workspace scope, because compaction is global.

## Privacy and operational security

Classification-based redaction is applied again at the persistence boundary:

- Confidential records omit subject and source and replace the reason with a redaction marker.
- Restricted records additionally omit tenant, workspace, and channel.

This is metadata redaction, not encryption. The journal file must still be placed in an application-private directory with operating-system access controls and protected backups. Credentials and event payloads are never written by this audit store.

## Integration

`EventAuditStore` implements `EventAuditSink`. Configure it as a shared object before constructing the bus:

```cpp
#include <GPlatform/Events/Events.hpp>

GPlatform::Events::EventAuditStoreOptions auditOptions;
auditOptions.file = applicationDataDirectory / "audit" / "events.journal";
auditOptions.retention = std::chrono::hours(24 * 90);
auditOptions.maxRecords = 100000;

auto auditStore = std::make_shared<GPlatform::Events::EventAuditStore>(auditOptions);

GPlatform::Events::EventBusConfig busConfig;
busConfig.auditSink = auditStore;
GPlatform::Events::EventBus bus(busConfig);
```

Keep the shared store alive for the full bus lifetime. Ensure the parent directory exists and is private before constructing it. For audit reads, call `Query` with an authenticated principal and the application's access controller. For explicit retention cleanup, call `PurgeExpired` with a principal authorized for `EventOperation::Delete`.

## Verification scope

The EventAuditStore tests cover restart recovery, stable cursors across record-count compaction and full purge, indexed filtering, tenant/workspace scope enforcement, Confidential and Restricted redaction, replay authorization, and deletion authorization. These tests must be run locally with the EventBus CMake test suite; adding the tests to CTest does not itself prove that they have passed.
