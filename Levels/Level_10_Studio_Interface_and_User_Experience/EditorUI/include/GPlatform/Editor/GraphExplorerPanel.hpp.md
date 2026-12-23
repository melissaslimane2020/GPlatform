# GraphExplorerPanel.hpp — Production Architecture and Behavioral Contract

**Status:** Normative target-state specification  
**Owning level:** Level 10 — Studio Interface and User Experience  
**Owning module:** `EditorUI`  
**Public header:** `include/GPlatform/Editor/GraphExplorerPanel.hpp`  
**Implementation boundary:** `src/GraphExplorerPanel.cpp`  
**Primary domain dependency:** Level 1 — `GPlatform::DependencyGraph`  
**Language / platform boundary:** C++20, Windows desktop host (Win32)  
**Document intent:** Define what this public header and the panel it declares must become. This is a product and architecture contract, not a claim that every requirement below is already implemented.

---

## 1. Executive purpose

`GraphExplorerPanel` is the Studio's read-oriented, explainable inspection surface for the canonical GPlatform DependencyGraph. It allows an authorized editor user to discover graph entities and relationships, inspect provenance and constraints, understand dependency paths and change impact, compare immutable graph snapshots, review conflicts, and investigate graph diagnostics.

The panel is not a second dependency-graph engine, graph database, project registry, audit authority, or execution engine. It is a Level 10 presentation and interaction adapter over the authoritative Level 1 DependencyGraph contracts.

The user must be able to answer, with evidence:

- What entity or relationship am I inspecting, and in which graph snapshot?
- Which system owns its source data, which source record produced it, and what is its trust and freshness state?
- Why does a relationship exist, what does its direction mean, and which constraints qualify it?
- Which entities are directly and transitively affected by a proposed change?
- What paths connect two entities, and which relationship types participate?
- What changed between two explicitly identified revisions?
- Which conflicts, stale/unverified/revoked sources, or audit-integrity problems require attention?
- Why did a query or analysis fail, time out, get cancelled, or hit a resource limit?

The panel must communicate the difference between **observed graph facts**, **derived analysis**, **policy decisions**, **diagnostics**, and **actions delegated to another owner**. It must never imply that displaying a dependency or a suggested plan has executed that plan.

## 2. Ownership and dependency direction

### 2.1 Level 10 owns presentation

The panel owns only its presentation and interaction concerns:

- Native window and child-control lifetime.
- Layout, focus, keyboard interaction, accessibility metadata, and DPI-aware presentation.
- User-entered filters, selected result, selected comparison pair, and transient view state.
- Dispatching read/query requests to the graph domain.
- Translating domain results and structured failures into localized, comprehensible UI.
- Cancelling work when the user changes context or the panel is closed.
- Presenting snapshot identity, revision, provenance, trust, audit and diagnostic evidence.

It does not own canonical nodes, edges, graph revisions, source trust decisions, graph policy, audit records, graph transactions, or domain algorithms.

### 2.2 Level 1 remains authoritative

The panel consumes public contracts from:

`Levels/Level_1_Foundation/DependencyGraph/Subsystems/include/GPlatform/DependencyGraph/`

The graph subsystem remains the sole owner of:

- Node, edge, context, constraint, source-reference and snapshot models.
- SnapshotStore and snapshot publication/read semantics.
- GraphPrincipal authorization and source-trust policy evaluation.
- GraphExplorerQuery and bounded graph analysis.
- Graph audit records and integrity verification.
- Domain error codes, explanations, cancellation and resource-limit semantics.

The UI must not copy domain structs into a parallel authoritative model. It may create short-lived presentation projections containing stable IDs and formatted display fields, provided each projection remains traceable to the exact immutable snapshot and never becomes a source of truth.

### 2.3 Dependency direction

```text
Level 10 Editor host / EditorUI
  └─ GraphExplorerPanel
       ├─ Win32 presentation and interaction
       ├─ localized view-model / formatting boundary
       └─ Level 1 DependencyGraph public contracts
            ├─ SnapshotStore / immutable Snapshot
            ├─ GraphPrincipal + SourceTrustPolicy
            ├─ GraphExplorerQuery + bounded analyzers
            ├─ GraphAuditTrail
            └─ domain diagnostics / explanations
```

No Level 1 component may depend on this panel, Win32 controls, EditorUI, or Level 10 window lifecycle. No Level 10 implementation may introduce a second graph algorithm or write directly into graph storage.

## 3. Product scope and explicit non-goals

### 3.1 In scope

1. Search and browse nodes and edges.
2. Filter by entity kind, source system, relationship type, context, and supported text fields.
3. Inspect complete, policy-permitted node and edge details.
4. Display incoming/outgoing relationships and navigate to related entities.
5. Run bounded impact, path, conflict, diagnostic, and snapshot-comparison queries.
6. Show provenance, source trust, freshness, constraints, audit evidence, and result limitations.
7. Provide deterministic pagination, refresh, stale-result protection, cancellation, and clear empty/error/loading states.
8. Support keyboard, screen-reader, localization, high-DPI, and window-resize workflows.
9. Expose read-only behavior by default and delegate any future mutation to an explicitly authorized domain command owned elsewhere.

### 3.2 Out of scope

The panel must not:

- Create, update, delete, merge, or repair graph nodes or edges.
- Change source trust, approve sources, or rewrite provenance.
- Execute dependency plans, builds, imports, installs, migrations, or runtime operations.
- Become the owner of project, asset, plugin, package, scene, command, or subsystem identity.
- Persist a second graph database or silently cache stale graph data as current.
- Bypass GraphPrincipal, SourceTrustPolicy, audit checks, or domain resource limits.
- Treat a UI filter as an authorization boundary.
- Invent missing graph facts, infer a relationship from visual proximity, or suppress a diagnostic because it is inconvenient.
- Make the Audio Mixer, Creator Studio, Timeline, or other Level 10 workspaces share panel state or visual ownership. This is an independent graph-inspection surface.

## 4. Public header contract

The header must remain a small, stable declaration of the panel's public lifecycle and integration boundary. It should not contain Win32 message handling, layout algorithms, graph traversal, formatting implementations, persistence code, or large inline business logic.

### 4.1 Class identity

The canonical type is:

`GPlatform::Editor::GraphExplorerPanel`

It should remain a non-copyable owner of one native panel window. Move semantics should remain disabled unless a deliberate, tested transfer protocol is introduced for HWND ownership, callbacks, cancellation and outstanding requests.

The class must have:

- An explicit, well-defined construction state.
- A single successful Create/Attach lifecycle per window instance, or a documented recreate contract.
- Idempotent Hide and Shutdown behavior.
- A destructor that performs safe, non-throwing teardown.
- A reliable IsCreated query based on actual native-window validity, not merely a stale non-null handle.
- Explicitly documented thread-affinity rules.

### 4.2 Public lifecycle API

The public surface should express these operations without leaking implementation detail:

| Operation | Required behavior |
|---|---|
| `Create(owner, instance)` | Create and initialize the native panel; report structured failure and leave the object safely destructible if any step fails. |
| `AttachStore(...)` | Bind a non-owning or lifetime-safe graph-store access contract plus the caller's principal and trust policy. Reset all snapshot-bound selections and pending work. |
| `Show()` | Reveal the panel, request a current authorized snapshot, restore valid view state, and focus predictably. |
| `Hide()` | Hide without destroying domain state; cancel or suspend work according to the documented visibility policy. |
| `Refresh()` | Request a new authorized snapshot and reconcile view state only when snapshot identity permits it. |
| `Shutdown()` | Cancel work, detach callbacks, release controls and native resources, invalidate handles and clear borrowed references. Safe to call repeatedly. |
| `IsCreated()` | Report whether the underlying native window is valid and owned by this instance. |

The exact return types may evolve, but failures must be explicit. A boolean is acceptable only for a narrow native creation result; domain operations should retain structured error codes, explanations, retryability, and diagnostic context.

### 4.3 Store lifetime and access

A raw pointer to SnapshotStore is not, by itself, a sufficient lifetime guarantee. The final contract must choose and document one of these safe models:

1. A host-owned store whose lifetime is guaranteed to exceed the panel, with an explicit detach-before-destroy rule enforced by the composition root; or
2. A lifetime-safe service handle/weak reference that can report service expiration without dereferencing freed memory.

The panel must never own or delete the store. It must not retain references, iterators, or pointers into mutable store internals beyond the lifetime guaranteed by the domain API.

A snapshot read must return an immutable snapshot handle. The panel keeps that handle for the duration of all view operations that refer to it. A refresh replaces the current snapshot atomically from the view's perspective; it must not mutate a snapshot already being inspected.

### 4.4 Principal and trust policy

Every read and analysis request must use the currently attached GraphPrincipal and SourceTrustPolicy. The panel must not silently fall back to LocalSystem or a permissive policy when an explicit principal is absent, expired, or rejected.

Changing principal, trust policy, project context, or store invalidates pending requests and snapshot-bound selections. Authorization failures must be shown as authorization failures, not as empty results.

The panel may display only fields and evidence returned by authorized domain operations. It must not reconstruct hidden data by issuing broader queries.

### 4.5 Header hygiene

The public header should:

- Include only the required domain declarations and standard-library types.
- Include `<optional>`, `<string>`, `<vector>`, `<memory>`, and other standard headers explicitly when their types are part of the declaration.
- Avoid relying on transitive includes for chrono, optional, size types, or smart pointers.
- Keep Win32 types behind a deliberate Windows-only public boundary. If the EditorUI target is Windows-only, state that platform contract clearly; otherwise isolate HWND/HINSTANCE in a private implementation or platform adapter.
- Use forward declarations where they materially reduce coupling and remain correct.
- Keep implementation-only controls, control IDs, window-class names, formatting helpers, query worker state, and message handlers private.
- Mark observational methods `[[nodiscard]]` where ignoring the result is a likely defect.
- Document ownership, nullability, thread affinity, and shutdown requirements adjacent to the relevant declarations.
- Avoid exposing STL containers that encode internal query implementation unless they are genuinely part of the stable API.

## 5. State model and lifecycle invariants

The panel must implement an explicit state machine. At minimum:

```text
Uncreated
  └─ Create success → Hidden / Ready
Hidden / Ready
  ├─ Show → Visible / Loading
  ├─ AttachStore → Ready or Error
  └─ Shutdown → Closed
Visible / Ready
  ├─ Search / Refresh / Analysis → Loading
  ├─ Hide → Hidden
  └─ Shutdown → Closed
Loading
  ├─ matching request succeeds → Ready
  ├─ matching request fails → Error
  ├─ request cancelled → Ready or Hidden
  ├─ superseded by newer request → discard old result
  └─ Hide / detach / Shutdown → cancel and invalidate
Error
  ├─ Retry / Refresh → Loading
  ├─ Hide → Hidden
  └─ Shutdown → Closed
```

Required invariants:

- A result is applied only if its request generation, store identity, principal/policy generation, query parameters, and snapshot identity still match the active view.
- A late result from an older search must never overwrite a newer result.
- A selected entity is valid only for the snapshot ID and revision from which it was selected.
- Refresh must clear or re-resolve a selection against the new snapshot; it must never silently reuse a stale pointer or assume an unchanged ID has unchanged content.
- A failed refresh must not label the old snapshot as current. The UI must clearly identify it as stale and show the refresh failure.
- A change of project, store, principal, trust policy, or context clears incompatible selections, comparison state and pending requests.
- Shutdown invalidates callbacks before destroying controls and must not allow a worker to call a destroyed HWND.
- No domain operation may run synchronously on the Win32 message thread if it can scan, traverse, compare, wait, or otherwise exceed a small bounded UI budget.

## 6. Snapshot consistency and revision semantics

Every displayed result set and detail view must be associated with an explicit snapshot ID and revision. The status area and detail view must make the source snapshot discoverable without requiring users to infer it from timing.

The panel must distinguish:

- Current snapshot: latest authorized snapshot successfully read from the attached store.
- Pinned snapshot: immutable snapshot deliberately retained for inspection or comparison.
- Previous snapshot: the immediately preceding successfully observed snapshot, only if its identity is known.
- Stale view: a snapshot that remains readable but is no longer the latest known revision.
- Unavailable snapshot: the store or authorization boundary cannot provide a readable snapshot.

Comparison must identify both endpoints by snapshot ID, revision and relevant context. Comparing a snapshot to itself is valid but must be labelled as such. If the previous snapshot is unavailable, the panel must not fabricate a comparison baseline.

Snapshot replacement must not invalidate an in-progress detail rendering operation that still holds a valid immutable snapshot handle. However, the UI must prevent a result from an obsolete request from being presented as the latest view.

## 7. Search, filtering, sorting and pagination

### 7.1 Search fields

Search semantics must be explicit and consistent with GraphExplorerQuery. Supported fields should include, where exposed by the domain contract:

- Stable node or edge ID.
- Node kind and display label.
- Source system and source record identity.
- Edge endpoints, relationship type and reason.
- Approved searchable property keys and values.
- Context identifiers and supported metadata.

The panel must not imply that a search scans fields the domain query does not search. Advanced filters should be discoverable and their active values visible.

### 7.2 Filter composition

Filters combine predictably using documented AND semantics unless a particular filter explicitly defines alternatives. An empty field means “no restriction,” not “unknown” or “all authorized data.” Edge type selection must map to the domain enum through an explicit mapping table, never an unchecked ordinal cast based on UI list position.

Invalid filter values must be rejected or normalized before dispatch, with a clear validation message. Unicode input and UTF-8 conversion must be validated; invalid text must not silently become a different query.

### 7.3 Stable ordering

Results must use a deterministic ordering defined by the domain query or an explicit stable presentation sort (for example, entity type followed by stable ID). The order must not depend on hash-table iteration order, memory address, insertion timing, or control behavior.

### 7.4 Pagination

Pagination must expose:

- Current page or cursor.
- Total matching node and edge counts when the domain can calculate them reliably.
- Whether more results exist.
- Disabled state for unavailable previous/next navigation.
- A clear “results limited” state when limits truncate or reject a query.

A page token/cursor must be tied to the snapshot identity and normalized filter set. If the current domain API uses numeric offsets, the UI must reset the offset when the snapshot or filters change and must not assume that offsets remain valid across revisions.

Node and edge results must remain distinguishable. The UI must not merge them into an ambiguous list where an ID collision or identical label could select the wrong entity.

### 7.5 Search responsiveness

Large scans must be cancellable and bounded by domain AnalysisOptions. The panel should debounce rapid text changes where live search is enabled, and otherwise dispatch only on explicit Search/Enter. It must not issue an unbounded query per keystroke.

## 8. Entity and relationship inspection

### 8.1 Node details

A node detail view should present, when authorized and available:

- Stable ID, kind, label and version.
- Owning domain/system and source record identity.
- Source trust and freshness/status, including revoked or stale state.
- Context and applicable version/platform constraints.
- Approved properties with safe formatting.
- Incoming and outgoing relationships, each with stable ID, direction, type, reason and source.
- Direct and transitive counts only when their definitions are explicit.
- Related diagnostics and audit evidence.
- The snapshot ID/revision used for the view.

Large property sets and high-degree nodes must be bounded and navigable. The UI must not block while rendering thousands of relationships. It should support paging or progressive expansion.

### 8.2 Edge details

A relationship detail view should present:

- Stable relationship ID.
- Source node and target node as navigable references.
- Direction and domain relationship type.
- Human-readable semantics of that type.
- Reason/explanation.
- Source provenance, trust and freshness.
- Constraints, context and properties.
- Diagnostics and audit references.
- Snapshot identity.

The UI must not reduce a typed relationship to an undirected visual line or treat `Contains`, `Uses`, `Requires`, `ConflictsWith`, and ordering relationships as interchangeable.

### 8.3 Navigation

Selecting a related entity should update the selection without losing the ability to return to the prior detail context. Navigation history must be snapshot-aware. If the destination does not exist in the active snapshot, show a precise not-found/stale-reference message.

## 9. Analysis workflows

Each analysis command is a read-only request against a specific immutable snapshot and must display its limits and scope.

### 9.1 Impact analysis

- Require a valid node selection.
- Explain whether results represent direct predecessors, direct dependents, ancestors, descendants, or another domain-defined meaning.
- Show the relationship-type filter and context used.
- Separate directly related entities from transitively affected entities.
- Provide counts, bounded result lists, and navigation to each result.
- Never describe a graph relationship as proof that a real-world operation will necessarily fail; present it as graph-derived impact evidence.

### 9.2 Dependency paths

- Require a valid source and target node.
- Allow relationship-type filters where supported.
- Show each path as an ordered sequence of nodes and relationships, not merely a string of labels.
- Preserve edge direction and relationship identity.
- Bound path count, traversal count and execution time.
- Distinguish “no path exists” from “search was cancelled,” “timed out,” “not authorized,” or “resource limit exceeded.”
- Clearly label truncated path results.

### 9.3 Conflicts

- Present each conflict with both endpoints, the originating relationship or constraint, its reason, context and provenance.
- Distinguish explicit `ConflictsWith` relationships from conflicts inferred by constraints or policy.
- Do not automatically resolve, delete, or suppress a conflict.
- Provide navigation to both entities and the source evidence.

### 9.4 Diagnostics and audit

Diagnostics must be shown with stable diagnostic ID/code, severity, subject, evidence, explanation and recommended next step. The UI must preserve domain severity and must not downgrade critical conditions through color or wording.

Audit-chain integrity failure is a high-severity trust condition. When detected, the panel must visibly distinguish it from ordinary source warnings and must not suggest approval, export, or trust promotion. The panel may display audit entries only through an authorized audit-read operation.

An empty diagnostics result means only that the requested diagnostic operation returned no findings for that snapshot and policy. It is not proof that the entire project or all external sources are safe.

### 9.5 Snapshot comparison

The comparison view must show:

- Before and after snapshot IDs/revisions.
- Added, removed and changed nodes.
- Added, removed and changed edges.
- Context changes.
- Any unavailable or incomplete comparison dimensions.
- Limits, cancellation and failure details.

A changed node/edge must be inspectable on both sides when both versions exist. The comparison must not collapse a removal followed by a re-addition into “unchanged” unless the domain's identity semantics explicitly say so.

## 10. Security, trust and privacy

- GraphPrincipal is supplied by the host's authenticated/editor authorization context.
- SourceTrustPolicy is supplied by the owning policy/configuration service.
- The panel never elevates privileges to complete a query.
- UI visibility, hidden controls, disabled buttons and client-side filters are not security controls.
- All sensitive reads are authorized by the domain service.
- Untrusted source strings and property values are treated as data, not executable markup, format strings, paths, commands, or URLs.
- The UI must safely render long strings, control characters, invalid UTF-8, bidirectional text and malformed metadata.
- Do not log secrets or unrestricted property payloads to diagnostic output.
- Clipboard/export operations, if later added, require explicit user action and must respect the same field-level authorization and redaction policy as on-screen display.
- The panel must not expose hidden audit data, revoked-source details, or private properties through tooltips, accessibility text, logs, or copy operations.

## 11. Threading, asynchronous work and cancellation

The native window and all HWND operations are confined to the owning UI thread.

Any potentially expensive graph query should execute through a bounded worker/executor owned by an appropriate host service or a narrowly scoped panel task coordinator. The panel must not create an unmanaged thread per click or hold a graph-store lock while formatting UI text.

Required rules:

1. Capture an immutable snapshot handle and request parameters before dispatch.
2. Give each request a monotonically increasing generation/token.
3. Carry a cancellation token into domain analysis options.
4. Cancel superseded search, detail, impact, path, conflict, diagnostics and comparison requests.
5. Marshal completed results back to the UI thread through a lifetime-safe dispatcher.
6. Verify generation, panel lifetime, store identity, principal/policy generation and snapshot identity before applying a result.
7. Never capture a raw `this` or HWND in a callback without a lifetime gate that prevents use after destruction.
8. Do not block the UI thread waiting for a worker during Hide or Shutdown.
9. Bound concurrency and queued requests; coalesce repeated refresh/search requests.
10. Report cancellation as cancellation, not as an empty success or generic failure.

Worker exceptions must be translated into structured UI failures at the boundary. No exception may escape a Win32 window procedure.

## 12. Native window, layout and accessibility

### 12.1 Layout

The panel must adapt to small, normal and large window sizes. Layout must use measured client dimensions and DPI-scaled metrics rather than fixed assumptions about a 980×640 window. Controls must not overlap or become unreachable when the window is narrow.

The primary layout should provide:

- Search/filter region.
- Results list/tree with explicit node/edge identity.
- Detail/analysis region.
- Contextual analysis commands.
- Status/progress/error region.
- Pagination or progressive result navigation.

The design may evolve to a virtualized list/tree and dedicated tabs or panes, but the public header must remain independent of the chosen visual arrangement.

### 12.2 Keyboard and focus

All interactive controls must be reachable by keyboard. Enter should submit search where appropriate; Escape should close transient UI or cancel a query according to standard host behavior; arrow keys should navigate results; focus must remain visible and predictable after refresh and selection changes.

### 12.3 Accessibility

Controls require meaningful accessible names, roles, states and descriptions. Status changes, progress, query failures and critical diagnostics must be announced through supported accessibility mechanisms. Color must never be the only signal for trust or severity.

### 12.4 DPI and localization

- Handle per-monitor DPI changes without clipped controls or unreadable text.
- Use the platform's localization service for labels, status, errors, severity and relationship names.
- Keep domain identifiers and raw source values distinct from localized display labels.
- Support Unicode end-to-end; do not assume ASCII identifiers or English-only text.
- Use locale-independent formatting for stable IDs, timestamps and machine-readable values.

## 13. Error model and user feedback

The panel must preserve domain failure categories, including at least:

- Invalid argument / invalid filter.
- Not found / stale selection.
- Unauthorized / policy denied.
- Store unavailable / service expired.
- Snapshot unavailable / inconsistent context.
- Cancelled / superseded.
- Timeout.
- Resource limit exceeded.
- Audit-integrity failure.
- Internal failure.

Every failure presentation should answer:

1. What operation failed?
2. Which snapshot/context was involved?
3. What is known about the cause?
4. Is retry safe or useful?
5. What can the user do next?

Do not show raw implementation details, stack traces, memory addresses or untrusted strings as trusted UI. Preserve diagnostic IDs and technical codes in an expandable details area for support and debugging.

## 14. Resource and performance budgets

The panel must remain responsive for large project graphs. Budgets are explicit configuration, not magic constants scattered across click handlers.

- Search page size, total result count and visited-node count are bounded.
- Detail relationship expansion is bounded.
- Impact traversal and path enumeration are bounded.
- Conflict and diagnostic scans are bounded.
- Snapshot comparison is bounded by graph size and time.
- String formatting and control insertion are incremental/virtualized for large results.
- Repeated refreshes are coalesced.
- Snapshot handles and result projections are released when no longer referenced.
- No unbounded history, result cache, audit copy, or path collection is retained by the panel.

Performance telemetry should record operation category, duration, result count, cancellation/timeout/resource-limit outcome and snapshot revision. It must not record secrets or full sensitive property values.

## 15. Failure recovery and teardown

Creation is transactional: if registration, native window creation, control creation, layout initialization, or dispatcher setup fails, all completed native resources are released and the object remains safely destructible.

Teardown order:

1. Mark the panel as shutting down and reject new work.
2. Invalidate request generations and cancel outstanding operations.
3. Detach store notifications and callbacks.
4. Prevent queued completions from accessing the panel or HWND.
5. Destroy child controls and the native window on the UI thread.
6. Release snapshots, result projections and task handles.
7. Clear store/service references and native handles.

Repeated Shutdown, Hide, detach, failed Create, owner-window destruction and application shutdown must be safe. A destroyed owner window must not leave orphaned panel windows or callbacks.

## 16. Integration with EditorUI and application composition

The panel is created and owned by the Level 10 editor host or an explicit panel/workspace owner. ApplicationComposition is responsible for composing the required services and enforcing startup/shutdown order; the panel must not become a service locator or create its own graph store.

Integration requirements:

- The host supplies the authorized graph store/service, principal and trust policy.
- The host guarantees or safely represents service lifetime.
- The panel registers and unregisters with the host's window/workspace lifecycle.
- The panel uses the shared localization, theme and accessibility infrastructure rather than introducing a parallel theme or localization engine.
- Theme changes affect presentation only and never mutate graph state.
- The panel's selection, filters and history remain isolated from Creator Studio, Audio Editor, Timeline and other workspaces.
- Graph-domain dependencies are linked through the owning CMake target; no duplicate headers or shadow include roots are introduced.
- Level 10 owns the UI integration; Level 1 owns graph semantics and tests.

## 17. Verification and acceptance matrix

The presence of a declaration, source file, test file or README is not proof that the behavior is implemented. Each acceptance item must be backed by an executable test or a clearly identified manual platform verification.

### 17.1 Unit tests

- Default construction and destruction.
- Create failure at each native initialization stage.
- Repeated Create/Shutdown behavior according to the chosen lifecycle contract.
- Attach/detach store and principal/policy changes.
- Filter normalization and edge-type mapping.
- UTF-8/UTF-16 conversion, invalid sequences and long strings.
- Stable selection identity and snapshot binding.
- Empty results, duplicate display labels and node/edge ID collisions.
- Pagination boundaries and snapshot/filter cursor invalidation.
- Error-to-message mapping and severity preservation.

### 17.2 Integration tests

- Attach to a real SnapshotStore and read an authorized immutable snapshot.
- Principal denial and trust-policy restriction.
- Node and edge details with provenance and constraints.
- Incoming/outgoing navigation.
- Impact, path, conflict, diagnostic and comparison workflows.
- Audit integrity failure presentation.
- Refresh while a previous snapshot remains selected.
- Store expiration/detach while a request is pending.
- Editor host create/show/hide/destroy integration.

### 17.3 Concurrency and lifetime tests

- Rapid search supersession.
- Refresh during search/detail/analysis.
- Hide and Shutdown during every asynchronous operation.
- Owner-window destruction during pending completion.
- Store detach and policy replacement during pending completion.
- Completion delivered after panel destruction.
- Bounded queue behavior under repeated requests.
- No worker access to HWND or UI-owned state off the UI thread.

### 17.4 Failure-recovery tests

- Snapshot read failure.
- Authorization revoked between requests.
- Query timeout and resource-limit exhaustion.
- Cancellation and supersession.
- Worker exception.
- Native control creation failure.
- Dispatcher shutdown and application exit.
- Audit read failure and audit-chain integrity failure.

### 17.5 Accessibility and platform verification

- Keyboard-only operation.
- Screen-reader names, roles and announcements.
- Per-monitor DPI transitions.
- Window resize at minimum supported dimensions.
- Unicode and right-to-left display.
- High-contrast and theme changes.
- Windows owner-window close and application shutdown.

### 17.6 Build and test integration

The EditorUI CMake target must compile the panel implementation and link the required Windows common-controls/system libraries and the canonical DependencyGraph target transitively or explicitly. Tests must be registered under stable CTest names and meaningful labels (editor, dependency-graph, integration, concurrency, accessibility where supported).

The build must verify:

- C++20 and the project's warning policy.
- Header self-containment.
- No accidental dependency on private DependencyGraph implementation headers.
- No duplicate GraphExplorerPanel definition or alternate public header.
- No forbidden dependency from Level 1 back to Level 10.
- Correct Windows-only compilation boundaries.

Do not claim a test passed unless it was actually built and executed. Static inspection, test registration and successful compilation are separate evidence levels.

## 18. Suggested responsibility split

| Concern | Owner |
|---|---|
| HWND, controls, layout, focus and accessibility | GraphExplorerPanel / EditorUI |
| Public lifecycle declaration | GraphExplorerPanel.hpp |
| Win32 message routing and rendering | GraphExplorerPanel.cpp |
| Graph identity, schema, snapshots and transactions | Level 1 DependencyGraph |
| Query semantics, impact, paths, conflicts and comparison | Level 1 GraphExplorerQuery / analyzers |
| Principal and source-trust decisions | Level 1 DependencyGraph policy boundary / host-supplied identity |
| Audit records and integrity verification | Level 1 GraphAudit |
| Localization and theme services | Shared Level 10 infrastructure |
| Application startup/shutdown composition | Level 10 ApplicationComposition |
| Project/asset/scene/runtime execution | Their canonical owning levels |

## 19. Evolution and compatibility

Public API changes must preserve the ownership boundary and remain source-compatible where practical. If a breaking change is necessary, update the EditorUI host, CMake target, tests and all direct consumers in the same change.

Do not add UI-facing methods that expose internal graph containers or mutable storage. Prefer domain query operations returning immutable, bounded result values. Do not add a second “editor graph” type system to work around missing domain capabilities; request the capability from Level 1 and keep the dependency direction intact.

Any future graph visualization (canvas, node-link diagram, minimap, filtering overlays) is a presentation feature. Layout coordinates, selection highlights and viewport transforms are UI state; they must not be written into the authoritative dependency graph unless a separately owned domain explicitly defines them as graph data.

## 20. Definition of done

The header and panel are production-ready only when all of the following are true:

1. The public API is small, documented, self-contained and has a clear Windows/thread/lifetime contract.
2. The panel consumes only canonical Level 1 graph contracts and does not duplicate domain state or algorithms.
3. Every displayed result is traceable to an authorized immutable snapshot and revision.
4. Principal and source-trust policy are enforced for every request.
5. Search, inspection, analysis, diagnostics and comparison are bounded, cancellable and deterministic.
6. Stale and superseded results cannot overwrite the current view.
7. Store, snapshot, callback, HWND and worker lifetimes are safe under detach, hide, close and application shutdown.
8. Errors, provenance, trust, audit integrity and resource limits are explicit to the user.
9. Keyboard, accessibility, localization, Unicode, DPI and resizing requirements are satisfied.
10. Unit, integration, concurrency and failure-recovery tests prove the contract; platform-specific manual checks are separately recorded.
11. CMake integration follows the repository's canonical ownership and dependency rules.
12. Documentation describes the intended behavior without claiming unverified implementation status.

---

## 21. Architectural reference points

The implementation and future reviews must be checked against the canonical owners and contracts, including:

- `Levels/Level_1_Foundation/DependencyGraph/README.md`
- `Levels/Level_1_Foundation/DependencyGraph/FBI.md`
- `Levels/Level_1_Foundation/DependencyGraph/Subsystems/include/GPlatform/DependencyGraph/GraphExplorer.hpp`
- `Levels/Level_1_Foundation/DependencyGraph/Subsystems/include/GPlatform/DependencyGraph/GraphAudit.hpp`
- `Levels/Level_1_Foundation/DependencyGraph/Subsystems/tests/GraphExplorerTests.cpp`
- `Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/README.md`
- `Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/CMakeLists.txt`
- `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md`

These references define domain and integration boundaries. This document defines the target contract for the Level 10 panel declaration and its presentation behavior; it does not supersede the Level 1 graph-domain specification.
