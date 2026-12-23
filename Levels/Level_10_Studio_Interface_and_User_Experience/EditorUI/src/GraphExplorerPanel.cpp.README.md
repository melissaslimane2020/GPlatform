# GraphExplorerPanel.cpp — Production Architecture and Implementation Contract

**Status:** Normative target-state specification  
**Owning level:** Level 10 — Studio Interface and User Experience  
**Owning module:** EditorUI  
**Implementation file:** src/GraphExplorerPanel.cpp  
**Public declaration:** include/GPlatform/Editor/GraphExplorerPanel.hpp  
**Related header contract:** include/GPlatform/Editor/GraphExplorerPanel.hpp.md  
**Primary domain owner:** Level 1 — GPlatform::DependencyGraph  
**Language / host:** C++20, Windows desktop, Win32  
**Intent:** Define the production behavior this implementation must provide. This document describes the required destination architecture, not a claim that every requirement is already implemented.

---

## 1. Executive purpose

GraphExplorerPanel.cpp implements the native presentation and interaction adapter through which an authorized Studio user inspects the platform's canonical DependencyGraph. Its responsibility is to turn authoritative graph snapshots and bounded domain-analysis results into a responsive, navigable, explainable and accessible user experience.

The panel must let a user answer, with traceable evidence:

- Which node or relationship is being inspected?
- Which immutable snapshot ID, revision and graph context does the result belong to?
- Which source system and source record produced the fact?
- What is the source's trust and freshness status, and what policy allowed it to be shown?
- Why does a relationship exist, what is its direction and type, and which constraints qualify it?
- Which nodes are directly or transitively affected by a change?
- Which paths connect two nodes, and which relationship types participate?
- What changed between two explicitly identified snapshots?
- Which conflicts, source-trust problems or audit-integrity failures require investigation?
- Why did an operation fail, time out, get cancelled or reach a resource limit?

The panel is an inspection surface, not a graph database, graph authority, project registry, dependency solver, execution engine or approval workflow. It must distinguish observed facts, derived analysis, policy outcomes, diagnostics and operations delegated to another owner. Showing a dependency or a proposed plan must never imply that a build, import, installation, migration or other operation has been executed.

## 2. Ownership and dependency direction

### 2.1 Level 10 owns the presentation boundary

This implementation owns:

- Native window creation, child controls, layout and message routing.
- View state: filters, selected item, current page, comparison selection and transient analysis output.
- Keyboard/focus behavior, accessibility, DPI adaptation and localized presentation.
- Dispatching authorized read/query requests to the graph domain.
- Translating domain values and structured errors into understandable UI.
- Cancelling or invalidating requests when the view context changes or the panel shuts down.
- Presenting snapshot identity, provenance, trust, constraints, audit evidence and analysis limitations.

It does not own canonical graph nodes, edges, contexts, constraints, revisions, audit records, trust decisions, graph algorithms, source registration or graph mutation.

### 2.2 Level 1 remains authoritative

The domain dependency is the public DependencyGraph contract under:

Levels/Level_1_Foundation/DependencyGraph/Subsystems/include/GPlatform/DependencyGraph/

The domain owns the node/edge/snapshot models, SnapshotStore, GraphPrincipal, SourceTrustPolicy, GraphExplorerQuery, bounded analyzers, audit trail, error taxonomy and policy evaluation. The panel must consume these contracts rather than copy them into a competing implementation.

The intended dependency direction is:

    Level 10 Editor host / EditorUI
      └─ GraphExplorerPanel
           ├─ Win32 window and controls
           ├─ presentation model / formatting / localization
           ├─ request coordinator and cancellation
           └─ Level 1 DependencyGraph public API
                ├─ SnapshotStore and immutable Snapshot
                ├─ GraphPrincipal + SourceTrustPolicy
                ├─ GraphExplorerQuery + bounded analysis
                └─ authorized audit and diagnostics

Level 1 must not depend on Win32 or EditorUI. Level 10 must not introduce duplicate graph traversal, authorization, audit verification or persistence logic.

### 2.3 Read-only by default

All operations exposed by this panel are observational. A future graph mutation or approval action must be delegated to a separate, explicitly authorized domain command with its own confirmation, audit, transaction and recovery contract. UI controls must not mutate snapshots or write directly to graph storage.

## 3. Product scope

### 3.1 Required workflows

1. Attach to the active project's graph store using the caller's principal and trust policy.
2. Search and browse nodes and relationships.
3. Filter by supported query text, node kind, source system, relationship type and graph context.
4. Inspect complete policy-permitted node and edge details.
5. Navigate between a node and its incoming/outgoing relationships.
6. Run impact, path, conflict and diagnostic analysis.
7. Compare two known immutable snapshots.
8. Refresh while preserving only state that remains valid for the new snapshot.
9. Explain loading, empty, stale, denied, failed, cancelled, timed-out and resource-limited states.
10. Shut down without dangling callbacks, stale HWND use, borrowed-store dereferences or worker-thread use-after-free.

### 3.2 Explicit non-goals

The implementation must not:

- Create, edit, delete, merge, approve or repair graph records.
- Change source trust or rewrite provenance.
- Execute dependency plans or trigger external build/import/package workflows.
- Treat UI filtering as authorization.
- Display data that the attached principal is not permitted to read.
- Persist a second authoritative graph or silently present stale cached results as current.
- Infer missing edges from visual proximity or labels.
- Hide a warning because a result is inconvenient.
- Couple this panel's mutable state to Creator Studio, Audio Mixer, Timeline or unrelated editor workspaces.

## 4. Implementation architecture

The .cpp file should remain the platform-specific composition of a few focused responsibilities. Large message handlers and formatting functions must not become an unstructured second application.

### 4.1 Recommended internal components

| Responsibility | Required behavior |
|---|---|
| Window adapter | Owns HWND registration, creation, message routing and destruction. |
| Control factory | Creates controls, validates every HWND and reports partial initialization failure. |
| Layout engine | Computes responsive layout from client size, DPI and minimum-size constraints. |
| View state | Owns normalized filters, current snapshot identity, selection, pagination and analysis selection. |
| Request coordinator | Dispatches bounded domain work, tracks generations and cancellation, and rejects stale completions. |
| Graph gateway | Performs authorized SnapshotStore reads and invokes only public DependencyGraph queries. |
| Presentation mapper | Converts domain results into stable display rows and detail sections without changing their meaning. |
| Error presenter | Maps structured domain errors to localized, actionable messages while preserving diagnostic identity. |

These may be private classes or well-separated private functions. They must not create new public domain APIs solely for UI convenience.

### 4.2 Message handling

The window procedure must:

- Establish and clear the instance association safely during WM_NCCREATE and WM_NCDESTROY.
- Route messages only while the associated object and native window are valid.
- Handle creation failure, resize, command, notification, close, DPI and destruction messages explicitly.
- Use the correct default window procedure for unhandled messages.
- Never dereference a destroyed object from a queued callback.
- Keep message handlers short; expensive graph operations must not execute on the UI thread.
- Avoid re-entrant control updates that accidentally dispatch duplicate searches or selections.

Control IDs must be unique within the panel and centrally declared. Notifications must be checked for both control identity and notification code; a command from an unrelated control must not be interpreted as a graph operation.

### 4.3 Control creation is transactional

Creation must either produce a complete usable panel or clean up every control and native resource created so far. Every CreateWindowExW, common-control initialization, class registration and required setup operation must be checked.

A partially initialized panel must never report success. Failure details should identify the failed operation and relevant Win32 error. Repeated Create/Shutdown/recreate cycles must not leak class registrations, handles, fonts, image lists, callbacks or worker state.

A control factory must apply common styles consistently and avoid silently continuing with null HWNDs. Optional controls must be explicitly identified as optional and the UI must degrade in a documented way.

## 5. Snapshot, context and selection invariants

Every visible result must be traceable to the exact snapshot from which it was produced.

The view state must record at least:

- Store/service identity.
- Snapshot ID and revision.
- Project/context identity where provided by the snapshot.
- Principal and trust-policy generation.
- Normalized filter identity.
- Request generation.
- Selected entity kind and stable ID.
- Page/cursor state.
- Snapshot identities for both sides of a comparison.

Required invariants:

1. A node or edge selection is valid only for the snapshot ID and revision from which it was selected.
2. A refresh replaces the current snapshot as one logical view transition.
3. A failed refresh must not relabel the old snapshot as current. If retained, it must be marked stale and the refresh failure shown.
4. A new store, project, principal or trust policy invalidates pending requests and incompatible selections.
5. A result from an older request generation must never overwrite a newer search or analysis result.
6. A comparison must identify both snapshots; no baseline may be invented.
7. A snapshot handle retained for inspection must remain immutable and valid for the duration guaranteed by the domain API.
8. A result whose snapshot identity does not match the active view must be discarded or explicitly shown as a pinned historical result.

The UI must distinguish current, pinned, previous, stale and unavailable snapshots. A revision number alone is not a globally unique snapshot identity.

## 6. Store lifetime, authorization and trust

### 6.1 Store lifetime

A raw SnapshotStore pointer is a borrowed reference, not ownership. The integration contract must guarantee that the store outlives the panel and that the composition root detaches the panel before destroying the store, or replace the raw pointer with a lifetime-safe service handle/weak reference.

The panel must never delete the store. It must not retain references or iterators into mutable store internals. Shutdown must detach the store before releasing callbacks or view state.

### 6.2 Principal and policy

Every snapshot read, audit read and analysis request must be associated with the currently attached GraphPrincipal and SourceTrustPolicy as required by the domain contract.

The implementation must not silently substitute LocalSystem(), an empty principal or a permissive trust policy after an explicit identity fails. A missing, expired or rejected principal must produce an authorization state, not an empty graph.

A policy change invalidates all work started under the previous policy. The panel must not attempt to reconstruct hidden fields by issuing broader queries.

### 6.3 Audit access

Audit data must be obtained through the authorized audit-read contract for the current principal. A convenience accessor that exposes an audit object without applying the caller's authorization must not be used to disclose actor, action or history details.

Audit integrity must be described accurately. The graph audit implementation documents its FNV-1a chain checksum as corruption detection, not a cryptographic signature. The UI must not label it cryptographic proof or tamper-proof evidence. A failed verification is a critical diagnostic requiring investigation; a successful checksum verification is not proof of signer identity or external authenticity.

### 6.4 Source trust and freshness

Node and edge details must show the source system, source record ID, source version where available, trust state and freshness/status state. Trust labels must come from a single exhaustive mapping of the domain enum. Unknown future enum values must display as unknown, never as trusted.

Unverified, stale and revoked sources must remain visible as such. A revoked source must not be visually normalized into an ordinary verified item. The UI must distinguish “not present in the result” from “not authorized to view.”

## 7. Search, filters and pagination

### 7.1 Search contract

The panel may expose only fields actually supported by the domain query. The current GraphExplorer query contract searches node ID, kind, label, properties, and edge ID, endpoints and reason; kind and source-system filters are explicit, while edge type and context are optional filters.

The UI must not claim that the query searches arbitrary metadata, audit history, source versions or every property unless the domain contract is extended and tested to do so.

### 7.2 Filter mapping

Filter controls must map to domain values through explicit tables. A combo-box row index must never be cast directly to EdgeType unless the mapping is a compile-time verified contract that cannot drift when labels are inserted or reordered.

The “all relationship types” option maps to no edge-type restriction. Every named option maps to one known enum value. Unknown values must be rejected or shown as unsupported.

Filter semantics must be documented. Empty input means no restriction. Invalid UTF-8 or invalid Unicode conversion must not silently become a different search string. Normalize and validate user input before dispatch.

### 7.3 Pagination

Pagination must be deterministic and tied to snapshot identity and normalized filters. The UI must expose:

- Current page/cursor or offset.
- Total node and edge counts, with precise definitions.
- Whether more results exist.
- Previous/next enabled state.
- Result-limit and scan-limit feedback.
- The snapshot revision to which the page belongs.

The current domain API returns separate node and edge ID vectors and a single next_offset. The UI and domain must agree on whether page size and offset apply to a combined sequence or independently to node and edge collections. The implementation must not imply a combined page-size guarantee unless the domain contract actually provides it. This behavior requires explicit tests for node-heavy, edge-heavy and mixed graphs.

Changing filters or snapshot resets pagination. A page token from one snapshot must never be reused against another.

### 7.4 Stable ordering and selection

Rows must be stable and unambiguous. Nodes and edges must be visually distinguishable and selection must carry both the item kind and stable ID. Display labels are not identity. Duplicate labels and coincident node/edge IDs must not select the wrong object.

The selected row must be preserved only if it can be revalidated against the new snapshot and active query. Otherwise clear it with a clear status message.

## 8. Node and relationship inspection

### 8.1 Node detail view

A node detail view must present, where authorized and available:

- Stable node ID, kind, label and version.
- Source identity, source version, trust and freshness.
- Snapshot ID, revision and context.
- Constraints with type, target, explanation and severity.
- Properties in a deterministic order.
- Incoming and outgoing relationships with direction and type.
- Related diagnostics and audit references.
- Links to the owning subsystem or project object when a real navigation contract exists.

A detail request must be bounded. High-degree nodes must not cause unbounded string construction or UI stalls. Relationship lists should be paged or summarized with an explicit “more” affordance.

### 8.2 Edge detail view

An edge detail view must present:

- Stable relationship ID.
- Source and destination node IDs, with navigation when available.
- Human-readable relationship type.
- Direction semantics.
- Reason/description.
- Source provenance, trust and freshness.
- Constraints and properties.
- Snapshot identity.

Do not display an enum's numeric ordinal as the primary user-facing relationship type. The mapping must be exhaustive and forward-compatible.

### 8.3 Safe formatting

UTF-8/UTF-16 conversion must validate input and preserve valid text. Invalid sequences should produce a clear placeholder and diagnostic context, not undefined behavior or a misleading empty string.

Formatting must handle empty, very long and adversarial property values safely. Text must be escaped for the control that displays it; graph values are data, never markup or commands. The implementation must avoid unbounded concatenation and apply explicit output-size limits.

## 9. Analysis workflows

All analyses must use the Level 1 public query contracts and their bounded AnalysisOptions. The panel must display the selected subject, snapshot, parameters, result limits and whether the result is complete.

### 9.1 Impact analysis

Show the subject node, directly related nodes and transitively affected nodes as distinct concepts. Explain the direction and edge-type set used. Do not call every related node “affected” unless that is the domain report's precise meaning.

The UI must display truncation/resource-limit failures rather than silently showing a partial list as complete. Provide navigation from each result to its detail view.

### 9.2 Dependency paths

Require a valid source node and target node. Show each path as an ordered sequence of nodes and relationships, not only a string of IDs. Display the path limit and distinguish “no path exists” from timeout, cancellation, missing node or resource exhaustion.

Path results must be deterministic where the domain guarantees deterministic ordering. If multiple valid paths are omitted by a limit, state that the list is limited.

### 9.3 Conflicts

Display both conflicting subjects, the relation/constraint ID, reason and evidence. Distinguish explicit ConflictsWith edges from node constraints that declare a conflict. Do not imply that the panel resolves conflicts.

### 9.4 Diagnostics and audit

Display stable diagnostic code/ID, severity, subject, source evidence, recommended action and snapshot. Critical audit-integrity findings must be visually prominent and must not be buried among informational rows.

The empty state must say exactly what was checked and under which limits. “No diagnostics found” must not imply that every possible policy, source or external system was checked.

### 9.5 Snapshot comparison

Comparison must identify before/after snapshot IDs, revisions and contexts. Present added, removed and changed nodes and edges separately, plus context changes where the domain reports them.

Do not infer a baseline from an unverified “previous” pointer. If the previous snapshot is unknown or unavailable, require the user to select a valid comparison snapshot or explain why comparison is unavailable.

## 10. Asynchronous execution and cancellation

No operation that can scan nodes/edges, traverse paths, compare snapshots, read large audit histories or format a large result may run synchronously on the Win32 message thread.

Required model:

1. Capture an immutable snapshot handle and a value-copy of normalized request parameters.
2. Assign a monotonically increasing request generation and cancellation source.
3. Dispatch work through an approved execution service (for example, the platform JobSystem) without making the UI depend on a new private thread pool.
4. Perform domain queries using explicit time, visited-node and result limits.
5. Return an owned result value; never return pointers to worker-local state or mutable UI controls.
6. Marshal completion to the UI thread through a lifetime-safe dispatcher.
7. Apply the result only if window lifetime, request generation, store identity, principal/policy generation and snapshot identity still match.
8. Release request resources and cancellation state deterministically.

Search changes supersede older searches. A refresh cancels or invalidates analyses tied to the previous snapshot. Hide may cancel work according to a documented policy. Shutdown must cancel all work and prevent any completion from touching a destroyed HWND.

Cancellation must be cooperative and must be passed into domain operations. A timeout is not the same as cancellation; an authorization failure is not the same as an empty result.

## 11. Responsive layout, DPI and accessibility

### 11.1 Layout

Layout must be computed from the current client rectangle and DPI-scaled metrics. Hard-coded absolute positions that assume a wide fixed-size window are not acceptable as the final layout strategy.

The UI must support:

- Minimum and small window sizes without controls overlapping or disappearing.
- Resizing with sensible proportional allocation.
- High-DPI scaling and font metrics.
- Long localized labels and translated strings.
- Keyboard navigation and visible focus.
- A clear separation between filters, result list, details, analysis actions and status.
- Scrollable detail sections and large result sets.

### 11.2 Keyboard and focus

Provide predictable tab order, Enter-to-search where appropriate, Escape behavior, selection navigation and keyboard access to all actions. Focus must not jump unexpectedly after refresh or asynchronous completion.

### 11.3 Accessibility

Use meaningful control labels, accessible names, state announcements and list semantics. Do not rely only on color to convey trust, severity, node/edge identity or stale state. High-contrast mode and screen-reader navigation must remain usable.

### 11.4 Localization

All user-visible strings must be resource/localization-backed. Do not hard-code English labels, errors or status messages in the implementation. IDs and raw technical values may remain exact, but their labels and explanations must be localized.

## 12. Error model and user feedback

The UI must preserve domain error distinctions, including at least:

- Invalid argument/filter.
- Not found.
- Access denied or principal invalid.
- Store unavailable or expired.
- Cancelled.
- Timeout.
- Visited-node/resource limit exceeded.
- Snapshot mismatch/stale result.
- Internal/unexpected failure.

Each failure presentation should include a concise explanation, safe retry guidance where appropriate, and a diagnostic/correlation identifier when available. Raw internal exceptions, secrets, filesystem paths or untrusted data must not be exposed indiscriminately.

A failed query must not leave the previous result looking like the result of the new query. Keep old data only when it is clearly marked as previous/stale and the active request state is visible.

## 13. Performance and resource budgets

The panel must remain responsive for large graphs. Budgets must be explicit, configurable where appropriate and aligned with domain AnalysisOptions.

Required controls include:

- Bounded scan, result, path and detail sizes.
- Cancellation and timeouts for every expensive operation.
- Debouncing or explicit submission for text search.
- No repeated full graph scan for every keystroke.
- Virtualized or incrementally populated result controls for large pages.
- Bounded text formatting and audit presentation.
- No unbounded retention of snapshots or analysis results.
- Stable memory release when changing projects, stores or policies.
- UI frame/message responsiveness under slow graph operations.

The current query API caps explorer page size at 1,000 and supports timeout, cancellation, visited-node and result limits. The panel must surface those constraints and must not bypass them by issuing many unbounded queries.

## 14. Failure recovery and teardown

Shutdown and failure paths are first-class behavior.

- DestroyWindow must be called only on the owning UI thread.
- The window procedure must clear the instance pointer during destruction.
- Outstanding callbacks must be detached or made harmless before controls are destroyed.
- Store references must be detached before their owner is destroyed.
- Cancellation must be requested before worker state is released.
- Partial control creation must unwind in reverse ownership order.
- Repeated Shutdown must be safe.
- Create failure followed by retry must not leave stale class/window state.
- A failed refresh must preserve clear stale/current semantics.
- A failed analysis must not corrupt selection, pagination or snapshot identity.

The destructor must be non-throwing. Destruction must not wait indefinitely for unbounded work on the UI thread.

## 15. Integration with EditorUI and application composition

The EditorUI composition root is responsible for supplying the correct project-scoped graph service, principal and trust policy, and for enforcing the store lifetime contract.

Integration requirements:

- The panel is created and destroyed through the owning editor lifecycle.
- The panel is attached to the active project's canonical graph store, not a local duplicate.
- Project switching detaches the old store and invalidates its requests before attaching the new one.
- The panel does not own graph persistence or domain state.
- The panel remains an independent inspection surface; it does not merge state or UI with Creator Studio or Audio Mixer.
- Any navigation into another editor tool uses a stable owner-provided navigation contract and never assumes that a graph ID is an asset ID, scene ID or command ID.
- The panel must not block editor shutdown waiting for a graph service that has already expired.

## 16. Build and source integration

The owning build file is:

Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/CMakeLists.txt

The source must remain registered in the GPlatformEditorUI target, use C++20 and respect the Windows desktop platform boundary. Win32/common-control dependencies must remain private unless a public header intentionally exposes those types.

Any new source or test file must be registered in the owning CMake target. A test source existing in the repository is not proof that it is compiled or run. Do not add a second graph implementation or duplicate Level 1 domain tests to the EditorUI target.

Build validation must cover supported MSVC configurations, warnings, correct target linkage and test registration. If the environment cannot run Windows/MSVC/CMake, report those checks as NOT RUN or BLOCKED and provide reproducible commands; do not infer a successful build from static inspection.

## 17. Verification and acceptance matrix

The implementation is not production-ready until the following behaviors have executable tests. Tests should use a real test SnapshotStore and deterministic fixtures, with no fabricated domain responses.

### 17.1 Unit tests

- Window/control initialization success and every partial-failure point.
- Explicit mapping for every EdgeType and SourceTrust value, including unknown/future values.
- UTF-8/UTF-16 valid, invalid, empty and large input handling.
- Filter normalization and query parameter mapping.
- Node and edge identity collision and duplicate-label selection.
- Stable result ordering and node/edge distinction.
- Details formatting for empty and high-degree entities.
- Error-to-UI-state mapping.
- Pagination for node-only, edge-only, mixed, empty and boundary pages.
- Snapshot and request-generation validation.

### 17.2 Integration tests

- Attach to the canonical graph store using an explicit principal and policy.
- Authorized and denied snapshot reads.
- Authorized audit reads; prove that unauthorized audit information is not displayed.
- Search by every supported field and filter.
- Node/edge details and navigation.
- Impact, paths, conflicts, diagnostics and snapshot comparison.
- Refresh after graph revision change.
- Project/store/principal switch while a query is in progress.
- Verify no UI mutation reaches graph storage.

### 17.3 Concurrency and lifetime tests

- Slow search followed by a newer search; only the newest result is applied.
- Refresh while details or analysis are running.
- Hide and close while work is running.
- Shutdown while completion is queued.
- Store destruction after required detach; no borrowed-reference use-after-free.
- Repeated create/show/hide/shutdown cycles.
- Window destruction before worker completion.
- Cancellation and timeout under load.

### 17.4 Failure-recovery tests

- Store unavailable, expired or detached.
- Invalid principal and policy rejection.
- Snapshot read failure.
- Invalid filters and invalid Unicode.
- Query timeout, cancellation and resource-limit exhaustion.
- Missing node/edge after refresh.
- Audit read failure and invalid audit chain.
- Control creation failure and window registration failure.
- Failure to marshal completion to the UI thread.
- Partial initialization followed by retry.

### 17.5 Platform, usability and performance tests

- Supported Windows versions and MSVC toolchain.
- DPI changes while visible and while resized.
- Small, large and ultra-wide window sizes.
- Keyboard-only operation and screen-reader inspection.
- High-contrast and localization.
- Large graph search, high-degree detail, path explosion and audit-heavy workloads.
- UI responsiveness while domain queries are deliberately delayed.
- Memory/handle stability across repeated project switching and panel recreation.

### 17.6 Test evidence rules

Report each test category separately as PASS, FAIL, NOT RUN or BLOCKED. A passing Level 1 GraphExplorer domain test does not prove the Level 10 panel works. Static inspection does not prove compilation. A CMake target declaration does not prove that a test ran.

## 18. Current implementation observations and required engineering response

This section records concrete integration risks visible at the inspected implementation boundary. It is not the acceptance contract; the preceding sections define the required destination.

| Observed implementation characteristic | Required response |
|---|---|
| Graph queries and analysis are invoked directly from message-driven handlers. | Move expensive reads, search, details, impact, paths, conflicts, diagnostics and comparison to cancellable background work. |
| The panel stores a borrowed raw SnapshotStore pointer. | Enforce detach-before-destroy in the composition root or adopt a lifetime-safe service handle. |
| Relationship type selection is derived from combo-box position. | Replace ordinal casting with an explicit enum-to-control mapping. |
| Control creation results are not comprehensively validated. | Make creation transactional and handle every failed HWND. |
| Layout uses fixed offsets and widths. | Introduce DPI-aware responsive layout with minimum-size and overflow handling. |
| Status presentation can obtain audit information through a convenience accessor. | Use only the principal-authorized audit-read path for user-visible audit details. |
| Detail and analysis output is assembled as large text blocks. | Introduce bounded structured presentation models, deterministic ordering and paged detail sections. |
| Search/refresh clears the current selection and reconstructs the list synchronously. | Preserve only revalidated selection and populate results asynchronously with stale-result protection. |
| The EditorUI CMake test block contains no dedicated GraphExplorerPanel test target. | Add panel-specific tests and register them in the owning build/test graph. Existing Level 1 GraphExplorer tests validate domain queries, not this HWND/UI adapter. |
| Several visible labels and status messages are literal strings. | Route user-visible text through the localization/resource contract. |
| No explicit request generation or completion lifetime protocol is declared in the panel interface. | Add a request coordinator and a UI-thread completion mechanism with cancellation and shutdown guarantees. |

These observations must be revalidated after implementation changes. Do not interpret this table as proof of uninspected behavior outside the referenced files.

## 19. Recommended implementation sequence

### P0 — Correctness, authorization and lifetime

1. Define and enforce the SnapshotStore lifetime/detach contract.
2. Ensure every graph and audit read uses the attached principal and trust policy.
3. Remove any unscoped audit-data presentation path.
4. Introduce explicit request generations, cancellation and stale-result rejection.
5. Move expensive graph work off the UI thread.
6. Make native creation and teardown transactional and safe.
7. Replace ordinal enum mapping with explicit mappings.
8. Define snapshot identity and selection invalidation rules.

### P1 — Complete explorer workflows

1. Add structured node and edge detail models.
2. Add related-item navigation and stable result ordering.
3. Define combined node/edge pagination semantics with domain tests.
4. Improve impact/path/conflict/diagnostic/compare presentation.
5. Add localized, actionable error states and explicit stale/loading/empty states.
6. Add bounded detail rendering and large-result handling.

### P2 — Professional Studio usability

1. Implement responsive DPI-aware layout.
2. Add keyboard, screen-reader and high-contrast support.
3. Add resource-backed localization.
4. Add virtualized result presentation and performance telemetry.
5. Add accessible provenance, trust and audit evidence views.
6. Add optional graph visualization only through a dedicated presentation component that consumes domain projections and never becomes a graph authority.

Each phase must be implemented with real connected code and tests. Do not create empty adapters, placeholder controls, fake analysis output or tests that only assert constants.

## 20. Definition of done

This implementation is complete only when all of the following are true:

- [ ] It remains a Level 10 presentation adapter over the Level 1 canonical DependencyGraph.
- [ ] The store lifetime and detach contract is explicit and enforced.
- [ ] Every read respects the active principal and trust policy.
- [ ] Audit details are read through an authorized API.
- [ ] Snapshot identity and revision are visible and selection-safe.
- [ ] Search, filters, sorting and pagination have deterministic tested semantics.
- [ ] Node and edge inspection is complete, bounded and unambiguous.
- [ ] Impact, paths, conflicts, diagnostics and comparison show their limits and evidence.
- [ ] No expensive query runs on the UI thread.
- [ ] Cancellation, request generations and stale-result protection are implemented.
- [ ] Creation, partial failure, shutdown and repeated lifecycle are safe.
- [ ] Layout, DPI, keyboard, accessibility and localization are production quality.
- [ ] Panel-specific tests are registered and executed in a supported environment.
- [ ] CMake linkage and platform boundaries are validated.
- [ ] Documentation and implementation agree; unverified capabilities are not claimed.

## 21. Architectural reference points

- GraphExplorerPanel.hpp and GraphExplorerPanel.hpp.md: public declaration and panel lifecycle/API contract.
- EditorUI/README.md: Level 10 product, workspace, presentation, accessibility and build ownership.
- EditorUI/CMakeLists.txt: source ownership and test registration.
- Level_1_Foundation/DependencyGraph/README.md: canonical domain responsibility and integration contracts.
- GraphExplorer.hpp: query filters, page results, node details, impact, paths, conflicts, diagnostics and snapshot comparison.
- GraphAudit.hpp: audit entry and integrity contract.
- GraphExplorerTests.cpp: domain-level query coverage; it is not a substitute for panel/UI tests.
- Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md: cross-level ownership and dependency direction.

**Final rule:** this file defines what GraphExplorerPanel.cpp must become. It must not be used as evidence that the implementation already satisfies the contract. Every completion claim must be backed by the corresponding source integration, registered test and actual verification result.
