# LogViewerWindow.cpp — Engineering Contract and Design Specification

> **Document type:** Normative file-level README / intended design contract  
> **Owning level:** Level 1 — Foundation  
> **Owning system:** LoggingDiagnostics  
> **Integration boundary:** Windows editor diagnostics UI  
> **Implementation file:** `integrations/editor/LogViewerWindow.cpp`  
> **Public declaration:** `integrations/include/GPlatform/Editor/LogViewerWindow.hpp`  
> **Language baseline:** C++20  
> **Platform boundary:** Windows desktop (Win32 common controls)

---

## 1. Purpose

`LogViewerWindow.cpp` should implement the native Windows log-viewer window that lets an authorized user inspect the application's live diagnostic log stream while the application continues to run.

It is a presentation and interaction adapter over the platform's canonical logging facility. Its job is to make already-produced log records discoverable, readable, filterable, and exportable. It is not a logger, a second diagnostics service, a persistence engine, a crash reporter, or the owner of application/runtime state.

The window should provide a dependable operational view of log activity without changing the behavior of the application being observed. In particular, a closed, paused, slow, or failed viewer must never block log producers, stop the canonical logger, or compromise application work.

This document specifies the intended responsibilities and guarantees of the file. It is not a claim that every behavior described here is already implemented or verified in the current source.

## 2. Architectural position and ownership

The file belongs to the Windows editor integration edge of Level 1 LoggingDiagnostics:

- **Canonical logging subsystem:** owns record creation, severity, timestamps, structured context, filtering policy, redaction, queueing, sink dispatch, statistics, and logger lifecycle.
- **Viewer sink / subscription adapter:** receives records from the canonical logging pipeline and transfers them into a bounded viewer-owned buffer.
- **Window controller:** owns the viewer's window lifetime, controls, presentation state, filters, refresh scheduling, and user commands.
- **Win32 view:** renders a snapshot of records and forwards user interaction to the controller.
- **Export boundary:** serializes a stable snapshot to a user-selected destination, using a documented encoding and explicit error reporting.

The viewer must not become an alternate source of truth. It must not reimplement severity filtering, secret redaction, file rotation, retention, crash handling, metrics aggregation, tracing, or diagnostics service lifecycle.

### 2.1 Dependency direction

The allowed direction is:

```text
Application / editor host
        |
        v
Canonical logging API and record contract
        |
        v
Viewer subscription or ILogSink adapter
        |
        v
Bounded viewer buffer
        |
        v
LogViewerWindow controller
        |
        v
Win32 controls and presentation
```

The UI may query read-only logger statistics through a stable diagnostics-facing API. It must not reach into logger internals, own the logger worker, or mutate global logging configuration merely to display records.

The editor integration is optional and platform-specific. The portable diagnostics library must remain usable without Win32 headers, common controls, dialogs, or editor UI dependencies. The Windows UI target should consume the public logging contract rather than forcing the core diagnostics target to depend on the editor.

### 2.2 One canonical record stream

GPlatform must have one authoritative logging stream for the application context observed by this window. If the application-facing `GPlatform::Core::Logger` facade and the Level 1 `GPlatform::Diagnostics::Logger` implementation are separate layers, their relationship must be explicit: either the facade forwards into the canonical diagnostics pipeline, or a deliberate bridge adapts one stream to the viewer. The viewer must not silently subscribe to a different logger and imply that it shows all application logs.

Severity conversion, timestamp preservation, source metadata, structured fields, and sink registration semantics must be defined at that boundary. Do not infer equivalence from similarly named `Logger`, `LogLevel`, or `LogRecord` types.

## 3. Responsibilities

The implementation should provide these capabilities:

1. Create and display the log-viewer window for the supplied owner and application instance.
2. Reuse or focus the existing viewer when the product's UX policy is single-instance.
3. Subscribe to the canonical log stream using a lifetime-safe sink or subscription.
4. Receive records without blocking producer threads on UI work.
5. Retain a bounded, thread-safe recent-record history for the lifetime of the viewer.
6. Present a stable snapshot on the UI thread.
7. Filter records by severity and case-insensitive text across useful record metadata.
8. Pause visual refresh without stopping collection or losing newly received records.
9. Clear viewer-owned history without clearing the canonical logger, files, archives, or other sinks.
10. Export a consistent snapshot, with clear scope and explicit I/O/encoding failures.
11. Display useful viewer and logger status, including dropped or queued counts when the logger exposes them.
12. Detach safely during close, failed creation, host shutdown, and repeated calls.

Anything outside these responsibilities belongs in the canonical logger, a separate diagnostics service, or a higher-level editor component.

## 4. Public entry points and externally visible behavior

The public header should remain small and self-contained. The expected public operations are:

- `ShowLogViewerWindow(HWND owner, HINSTANCE instance)`: request that the viewer be shown. Return success only when the window is already usable or has been created and initialized successfully.
- `CloseLogViewerWindow() noexcept`: request orderly closure and release of viewer-owned resources. It must be safe to call repeatedly and during host shutdown.

The implementation must define the behavior for null or invalid owner/instance handles, class-registration failure, common-control initialization failure, control-creation failure, sink-registration failure, and window-creation failure. Each failed initialization path must roll back everything acquired earlier.

A failed show request must not leave a registered sink, dangling window handle, partially initialized controller, active timer, or stale singleton state. The public API must not report success merely because a window handle was allocated; the controls and logging subscription must be ready.

The single-instance policy, if selected, must be explicit. A second show request should bring the existing window to the foreground without creating a second sink or duplicating records. If multi-instance support is ever required, each instance must have independent buffer, filter, pause, selection, and subscription ownership.

## 5. Record contract

The viewer should consume the canonical structured log record without destroying information that downstream features may need.

The logical record may contain:

- timestamp with a defined clock and timezone interpretation;
- severity;
- message;
- category and subsystem/component;
- source file, function, and line where available;
- thread or execution-context identifier where available;
- sequence/event identifier where available;
- trace/span/session correlation identifiers where available;
- structured fields with typed values;
- preformatted text only as a compatibility/display aid, never as the sole authoritative representation.

Missing optional metadata must render as an empty or clearly unavailable value. The viewer must not invent timestamps, source names, identifiers, or severity. It must preserve the original record for export rather than exporting only the columns currently visible.

Severity mapping must be exhaustive and explicit. The viewer should handle every severity defined by the canonical API, including an unknown/future value safely. It must not assume that enum ordinal values are permanently identical across independent logging APIs. A mapping table or adapter should convert named semantic levels, not rely on unchecked integer arithmetic.

Timestamp display should be human-readable and consistently ordered. The underlying timestamp should retain its original precision and time basis. If local time is displayed, the UI should make that presentation convention clear; export should use an unambiguous representation (preferably ISO-8601 with UTC offset or UTC).

## 6. Collection, buffering, and concurrency

### 6.1 Producer-thread contract

A sink callback may execute on a logger worker thread or another non-UI thread. It must therefore:

- perform no Win32 control operations;
- never call `SendMessage` against viewer controls;
- never show dialogs or invoke modal UI;
- never perform user-selected file I/O;
- avoid unbounded allocation and expensive formatting;
- avoid waiting for the UI thread;
- avoid calling back into the logger in a way that can re-enter sink dispatch or deadlock.

The callback should copy or move the required record data into a bounded buffer under a short, well-defined synchronization section, then return. Formatting, filtering, sorting, row creation, and rendering belong on the UI side or in a separately controlled worker.

### 6.2 Bounded retention

Viewer memory use must be bounded by a documented record-count and, preferably, byte-size policy. The policy should be configurable within safe limits and should define which records are evicted when capacity is reached. A recent-history ring/deque is appropriate when newest-record inspection is the primary use case.

The UI must expose that the viewer is showing a bounded in-memory window, not the complete durable log history. Eviction must not be reported as a logger write failure. Viewer-buffer overflow and canonical logger queue drops are different metrics and must never be conflated.

A snapshot operation must return an internally consistent sequence of records. The UI should work on that snapshot after the buffer lock is released. Never hold the buffer mutex while inserting list-view rows, formatting strings, displaying dialogs, or writing an export file.

### 6.3 Locking and lifetime

The implementation should use instance-owned state and RAII for synchronization and subscription lifetime. Avoid mutable process-wide HWND variables and a process-wide sink pointer unless a strictly enforced single-instance controller owns them as one coherent object.

The sink must remain alive for every in-flight callback. Closing the viewer must first prevent new callbacks, then wait for or otherwise safely account for callbacks already in progress, and only then release the buffer/controller. The logger's sink-removal contract must state whether removal is synchronous with in-flight writes. If it is not, the viewer needs an explicit shared-ownership or quiescence mechanism.

No callback may retain a raw pointer to a window/controller after its lifetime ends. No lock may be held while calling an external logger API if that API can invoke sink callbacks synchronously.

## 7. UI behavior

The window should offer a compact, readable log-inspection workflow:

- a text search field;
- a severity selector with an explicit “all levels” choice;
- a pause/resume control;
- a clear-viewer-history command;
- an export command;
- a status area;
- a tabular record view.

Useful columns include timestamp, severity, thread/context, subsystem/category, source, and message. The layout must remain usable when resized and must not assume a fixed desktop width. Long messages and source paths should remain inspectable through selection, tooltips, a details pane, or copy support rather than being irretrievably truncated.

The UI should use native common controls consistently with the host application. Controls must have stable identifiers, keyboard navigation, visible focus, meaningful labels, sensible tab order, and appropriate accessibility metadata. Destructive-looking actions must be clearly scoped: “Clear viewer history” is preferable to an ambiguous “Clear” if the operation does not clear persistent logs.

### 7.1 Refresh and responsiveness

Refresh should be scheduled on the UI thread at a bounded cadence or triggered through a safe notification mechanism. The cadence must be configurable or centralized rather than scattered as magic constants. A refresh must not rebuild an arbitrarily large UI list on every timer tick.

For large histories, use list-view virtualization/owner-data or incremental updates. Avoid repeated full deletion and reinsertion when only a small number of records have arrived. Debounce text search where necessary. Preserve selection and scroll position across refreshes; follow the newest record only when the user was already at the bottom.

### 7.2 Pause semantics

Pause is a presentation control, not a logging control. While paused:

- collection continues;
- the bounded buffer continues to enforce its capacity;
- the canonical logger and other sinks continue normally;
- the current visible rows remain stable;
- resuming refreshes from a fresh snapshot and makes any intervening eviction/record gap apparent where possible.

The viewer must never pause the global logger or block producers.

### 7.3 Clear semantics

Clear removes records from this viewer's private buffer only. It must not call a global logger reset, clear another sink, truncate log files, delete archives, or alter retention policy. The UI should update its visible list and viewer-buffer status immediately.

## 8. Search and filtering

Filtering should be deterministic and non-destructive. It should operate on a snapshot and must not mutate the underlying buffer.

Severity selection must use the canonical severity mapping. Text search should be case-insensitive according to a documented Unicode strategy and should inspect the relevant searchable fields, such as message, category, subsystem, source, function, and structured field text where safe.

An empty query means no text restriction. “All levels” must be distinguishable from a real severity value. Invalid control selections must fall back safely to the unfiltered state rather than accidentally excluding every record.

The viewer should clearly distinguish:

- total records retained in its buffer;
- records matching the current filter;
- records accepted/written/dropped by the canonical logger, if those statistics are available;
- records evicted by the viewer's own retention limit, if tracked.

Filtering must not be mistaken for deletion or data loss.

## 9. Export contract

Export should operate on a stable snapshot captured at the moment the user confirms the export. The UI must state whether the export includes all retained viewer records or only records matching the current filter. The default should be explicit and predictable; a filtered export is useful, but it must not silently masquerade as a complete log archive.

The export format should be documented. At minimum, a plain-text export should:

- use UTF-8 encoding;
- preserve Unicode messages;
- write a deterministic record order;
- include timestamp, severity, and enough context to identify the source;
- preserve line boundaries safely;
- include structured metadata where practical;
- avoid relying solely on a preformatted message that may omit fields;
- report open, conversion, write, flush, and close failures.

A future structured JSON/JSONL export may be added through a serializer owned by the diagnostics layer. The window should not implement a second JSON schema independently.

File selection must use the platform save dialog with correct owner and extension/filter configuration. The chosen path must be treated as user input. Use filesystem APIs with explicit error handling, avoid unsafe path concatenation, and never overwrite without the platform dialog's explicit confirmation. Export failure must be visible and must not crash the viewer.

If Unicode conversion fails, the exporter must report the failure or use a well-defined replacement policy. It must not silently convert a non-empty message to an empty string and claim a successful export.

Export must not run while holding the buffer lock or a logger lock. For large snapshots, perform serialization and disk I/O off the UI thread with progress/cancellation semantics, while keeping all dialog and control operations on the UI thread.

## 10. Status and failure reporting

The status area should communicate meaningful operational facts without becoming a second diagnostics console. Depending on the APIs available, it may show:

- number of visible matching records;
- number of records currently retained by the viewer;
- viewer capacity/eviction indication;
- logger accepted, written, dropped, and queued counts;
- whether collection is connected, paused for presentation, or unavailable.

A missing statistics API must be represented as unavailable, not as zero. A viewer-buffer eviction count must be labelled separately from logger drops.

Errors should be reported through a user-appropriate UI message and, where safe, the canonical diagnostics channel. Avoid recursive logging loops: a viewer sink failure must not generate an endless stream of new records into the same failing sink. Failure reporting should have a fallback path that does not depend on the viewer itself.

## 11. Lifecycle and cleanup

The controller should follow a clear lifecycle:

1. **Uninitialized:** no window, timer, controls, or sink subscription.
2. **Preparing:** common controls and window class are prepared; resources are acquired in a known order.
3. **Active:** controls are valid, the sink is registered, and refresh is scheduled.
4. **Closing:** new collection is detached or disabled; pending callbacks and UI notifications are made safe.
5. **Closed:** timer stopped, subscription removed, callbacks quiesced, controls/window destroyed, and owned state released.

Initialization must be transactional. Each acquisition has a corresponding rollback path. Shutdown must be idempotent and safe after partial initialization.

The implementation must account for Win32 message ordering, including `WM_CREATE`, `WM_SIZE`, `WM_TIMER`, `WM_COMMAND`, `WM_CLOSE`, and `WM_DESTROY`. A control-creation failure during `WM_CREATE` must not leave later cleanup code dereferencing null handles. Timer creation failure must be handled explicitly. Child controls must be destroyed by the window system, while non-window resources are released by their owning controller.

There must be one authoritative place that unregisters the sink. Avoid double-removal races between an explicit close function and `WM_DESTROY`. Clear handles only after the corresponding resource has actually been destroyed or detached.

## 12. Security and privacy

Log content is untrusted diagnostic data. The viewer must render it as text, never as markup, executable content, a shell command, or a filesystem path to be opened automatically.

The viewer must rely on redaction performed before the record reaches sinks. It must not weaken or bypass canonical redaction. It should avoid copying secrets into additional caches or exports, and any copy/export capability must follow the application's authorization and privacy policy.

Do not display or export credentials, access tokens, passwords, private keys, or other sensitive values merely because they appear in a malformed or legacy record. If the canonical record carries field sensitivity metadata, honor it. The viewer is not an authorization system; access control belongs to the editor/application boundary.

The export dialog must not reveal unrelated paths or environment details. Error messages shown to ordinary users should be actionable without exposing internal implementation details.

## 13. Performance and resource limits

The viewer must have explicit limits for:

- retained record count and retained bytes;
- maximum displayed rows;
- maximum message/field presentation length (without corrupting the retained record);
- refresh frequency and per-refresh work;
- export snapshot size and cancellation behavior.

The UI must remain responsive under sustained logging and large messages. A slow viewer must degrade by coalescing refreshes, virtualizing rows, or dropping only viewer-history entries according to its declared bounded policy. It must never apply backpressure to the canonical logger unless a separately reviewed product requirement explicitly changes that contract.

Measure and test the cost of sink callback copying, snapshot creation, filtering, rendering, and export independently. Do not claim performance targets without benchmark evidence.

## 14. Build and platform integration

The implementation belongs in a Windows-only editor integration target, not in the portable diagnostics core target. The target should:

- compile this source only on supported Windows desktop configurations;
- consume the public viewer declaration and canonical logging interfaces;
- link the required Win32 common-controls and common-dialog system libraries explicitly where required by the toolchain;
- inherit the repository's C++20, warning, and Windows macro policies;
- avoid exporting Win32 types through portable diagnostics headers;
- remain excluded from non-Windows builds without requiring fake Win32 stubs.

The owning CMake target must register the source explicitly and be reachable from the intended editor composition path. A source file existing in the repository is not proof that it is compiled, linked, or reachable at runtime. The editor host should call the public show/close functions at deliberate lifecycle points and must not let Level 1 take ownership of the editor's overall window or application lifecycle.

## 15. Required verification

A complete implementation should be covered by tests at the correct boundary.

### 15.1 Buffer and sink tests

- concurrent producers can submit records while snapshots and clear operations occur;
- buffer capacity is always respected;
- record order follows the documented sequence/order contract;
- sink callbacks do not access Win32 controls;
- a slow or closed UI does not block canonical logging;
- callback lifetime is safe during sink removal and viewer destruction;
- sink exceptions/failures do not escape into producer threads.

### 15.2 Filter and presentation tests

- every canonical severity maps correctly;
- unknown severity values are handled safely;
- empty and non-empty search terms behave correctly;
- search covers the documented fields;
- filtering does not mutate the retained history;
- pause preserves visible content while collection continues;
- resume reflects the current bounded snapshot;
- clear affects only viewer-owned history;
- refresh preserves scroll/selection behavior.

### 15.3 Export tests

- UTF-8 round-trips non-ASCII text;
- timestamps and severity are present and unambiguous;
- structured fields and source metadata are preserved according to the format contract;
- filtered/all-record scope is correct;
- invalid paths, access denial, disk-full, conversion failure, and write/flush/close failure are reported;
- export snapshot remains consistent while producers continue logging;
- cancellation does not leave partial output presented as a successful export.

### 15.4 Lifecycle and platform tests

- repeated show requests do not duplicate windows or sink registrations under single-instance policy;
- repeated close calls are safe;
- every partial initialization failure rolls back;
- close during active logging is race-safe;
- timer and controls are released on every close path;
- Windows build/link succeeds with the required system libraries;
- non-Windows configurations do not compile or include this Win32 integration;
- the real editor composition path can open and close the viewer.

Tests must be registered with the owning target and executed in the supported environment. Source inspection or a successful compile alone does not prove runtime integration, concurrency safety, or export correctness.

## 16. Design invariants

The following invariants are mandatory:

1. The canonical logger remains the sole authority for log production and global logging policy.
2. The viewer is observational; it does not change application execution or logger lifecycle.
3. Sink callbacks never manipulate UI controls.
4. Viewer memory is bounded.
5. Pause affects presentation only.
6. Clear affects viewer history only.
7. Export uses a stable snapshot and reports every relevant failure.
8. All record text is treated as untrusted data.
9. Redaction is never bypassed.
10. Subscription, callback, window, and controller lifetimes are race-safe.
11. Win32 dependencies remain outside the portable diagnostics core.
12. The documented editor entry points are connected to a real host lifecycle.
13. Every advertised behavior has an appropriate test and evidence state.

## 17. Completion criteria

This file should be considered correctly implemented only when its behavior satisfies the responsibilities, lifecycle, threading, privacy, export, and verification contracts above; the editor build actually compiles and links it on supported Windows configurations; the host invokes it through the documented interface; and the relevant tests pass.

A feature that is merely present in the source, a sink that is merely registered, or a window that merely appears is not sufficient evidence of a complete log viewer.

---

**Core principle:** the log viewer must make the canonical diagnostic stream easier to understand without becoming another logging system, another source of truth, or another source of application failure.
