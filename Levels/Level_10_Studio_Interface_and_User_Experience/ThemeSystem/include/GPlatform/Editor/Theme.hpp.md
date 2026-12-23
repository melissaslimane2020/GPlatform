# Theme.hpp — Public Theme Contract and Architectural Specification

> **Document type:** normative, forward-looking specification for the public header  
> **Owned file:** `include/GPlatform/Editor/Theme.hpp`  
> **Owning system:** `Levels/Level_10_Studio_Interface_and_User_Experience/ThemeSystem`  
> **Language/API baseline:** C++20  
> **Current platform adapter:** Win32  
> **Status vocabulary:** MUST / MUST NOT / SHOULD / MAY are normative requirements.

---

## 1. Purpose and authority

`Theme.hpp` is the public C++ contract for the editor's theme domain: the typed visual values that define an appearance, the stable identity of a theme revision, and the operations by which a validated theme state is queried, prepared, committed, persisted, and observed.

The header is not a rendering implementation, a widget painter, a window manager, a theme-file repository, or a designer UI. It defines the boundary between theme data and the systems that consume or manage that data.

The intended outcome is one coherent theme state for the application, with explicit versioning and deterministic semantics. Every consumer must observe the same committed revision. A consumer must never need to parse a theme file, invent a token name, or maintain a second palette.

This specification describes the required end state. It is not a claim that every behavior described here is already implemented or tested.

## 2. Ownership boundaries

The public contract MUST preserve these ownership rules:

| Concern | Owner | Theme.hpp relationship |
|---|---|---|
| Theme values, typed token access, validation, resolved immutable state | ThemeSystem / theme domain | Defines or exposes the domain-facing contract |
| Widget-specific style rules and visual-state resolution | WidgetStylingEngine | Uses theme values; remains the sole widget-style engine |
| Native HWND painting, brushes, fonts, subclassing, custom draw and invalidation | Win32WidgetStylingAdapter | Platform adapter consumes theme snapshots |
| Theme authoring, live design controls and preview UI | ThemeDesigner | Produces candidate theme data; does not own the active state |
| Theme profile identity, files, metadata, import/export, backup and retention | ThemeProfilesRepository | Persists and supplies serialized profile data through an explicit contract |
| Theme change notifications and UI-thread delivery | ThemeChangeDispatcher | Publishes committed revisions/change sets; does not own theme values |
| Application/workspace composition | Level 10 composition layer | Wires owners together without duplicating their state |

### 2.1 One styling engine

There MUST be exactly one authoritative widget styling engine. Theme.hpp MUST NOT introduce a parallel style resolver, per-window theme engine, or alternate registry of widget styles.

Theme tokens express semantic design decisions. WidgetStylingEngine resolves a widget's base style and visual state. Win32WidgetStylingAdapter translates the resolved result into native drawing and control behavior.

### 2.2 ThemeManager is data/domain-facing

The intended ThemeManager contract is data-oriented. It owns or coordinates the active immutable theme state and its revision; it does not own HWND painting responsibilities.

Operations such as creating/deleting GDI brushes, handling WM_CTLCOLOR messages, drawing owner-drawn buttons, handling NM_CUSTOMDRAW, enumerating HWND trees, subclassing controls, or directly invalidating windows belong to Win32WidgetStylingAdapter. If compatibility requires legacy forwarding methods temporarily, they MUST be explicitly marked as transitional and MUST delegate to the adapter; they MUST NOT become a second implementation.

### 2.3 No cross-workspace state leakage

Theme selection and preview state MUST be scoped intentionally. Main Editor, Timeline, Audio Editor, and Creator Studio may share the same committed global design tokens where product policy requires it, but editor-local widget overrides, preview candidates, and transient selection state MUST remain scoped to their owning workspace/window.

Creator Studio and Audio Mixer remain separate workspaces and MUST NOT be merged by theme APIs. A shared visual token does not authorize shared editor state.

## 3. Public-header design requirements

The header MUST:

- Declare stable, documented public types and contracts only.
- Include only the standard and platform declarations required by its public signatures.
- Use forward declarations for implementation-only collaborators wherever possible.
- Avoid including implementation-heavy widget engine or Win32 adapter headers unless a complete type is genuinely required by a public value type.
- Avoid exposing private maps, HWND registries, GDI resource caches, file parser internals, or serialization helpers.
- Keep public names inside `GPlatform::Editor`.
- Use explicit underlying types for persisted enums.
- Mark read-only and failure-capable operations with appropriate `[[nodiscard]]`.
- Define ownership, lifetime, threading, failure, and version semantics for every non-trivial operation.
- Avoid ambiguous booleans where a structured result can identify the failure.
- Keep source compatibility deliberate; public API changes require a migration note and consumer audit.

The header MUST NOT contain function bodies that perform file I/O, parsing, rendering, native window traversal, resource allocation, or message dispatch. Small constexpr value helpers are acceptable when they are deterministic and platform-independent.

## 4. Theme value model

### 4.1 ThemePalette

ThemePalette represents semantic color roles, not arbitrary control-specific drawing instructions. It SHOULD provide stable roles covering at least:

- Application/window and surface backgrounds.
- Primary, elevated, and nested panels.
- Menus, popups, inputs, and controls.
- Primary, secondary, disabled, and inverse text.
- Accent, accent-hover, accent-pressed, and focus indication.
- Borders, separators, outlines, and dividers.
- Selection background, selection foreground, and selected outline.
- Success, information, warning, and error status roles.
- Timeline canvas, ruler, grid, track, playhead, and clip-category roles.
- Video, audio, image, text, and other semantic media categories where the product uses them.

A semantic role MUST have one meaning throughout the product. A color MUST NOT be assigned a new meaning merely because a particular panel needs a convenient value.

Colors MUST use a documented channel representation and color-space policy. The API MUST specify whether values are sRGB, linear-light, premultiplied, or native platform values. Conversion to COLORREF or a graphics API format belongs to the adapter boundary. Alpha MUST NOT be silently discarded.

### 4.2 ThemeMetrics

ThemeMetrics represents shared design-system dimensions and typography metrics, not a replacement for each panel's layout algorithm.

It SHOULD cover:

- Spacing scale and semantic margins.
- Control, button, input, and row heights.
- Border, outline, and corner-radius metrics.
- Panel minimum/preferred dimensions where they are genuinely shared.
- Typography families/roles, sizes, weights, line heights, and scale factors.
- Icon dimensions and standard hit-target sizes.
- Timeline-specific shared measurements only where they are design tokens rather than timeline domain state.

Every metric MUST declare its unit and scaling behavior. Device-independent units SHOULD be the domain representation; conversion to physical pixels MUST occur at the platform adapter using the active DPI/scale context. A raw integer without a documented unit is not a complete metric contract.

Layout-specific coordinates, docking order, viewport geometry, track content, and per-window arrangement MUST remain owned by the relevant layout/workspace system. Theme metrics MUST NOT become hidden layout state.

### 4.3 Typed tokens

ThemeTokenRegistry (or its stable successor) MUST be the single authoritative schema for named tokens. Every token MUST have:

- A stable, namespaced identifier.
- A value type and documented unit/color-space.
- A semantic description and intended consumers.
- A validated range or allowed-value set where applicable.
- A default/fallback policy.
- A schema/version compatibility policy.

The registry MUST reject unknown keys, duplicate keys, type mismatches, invalid values, missing required tokens, and out-of-range metrics. It MUST NOT silently coerce a color into a metric or accept arbitrary text as a token value.

Token enumeration MUST be deterministic (for example, sorted by stable key). Consumers MUST query the registry/schema rather than maintaining a parallel hard-coded token list.

## 5. Immutable theme snapshots and revisions

A committed theme MUST be observable as a coherent snapshot. The public model SHOULD expose a value such as `ThemeSnapshot` containing:

- A stable theme/profile identifier where applicable.
- A monotonically increasing in-process revision.
- The theme schema version.
- Typed palette and metric values, or an immutable validated token registry.
- Optional resolved semantic metadata needed by consumers.
- A content fingerprint suitable for equality, caching, and diagnostics.

A snapshot exposed to readers MUST be immutable. A caller MUST NOT receive a mutable reference into the manager's active state.

A revision MUST identify one complete committed state. It MUST NOT advance for a rejected candidate, failed persistence operation where commit is defined to include persistence, or a no-op update unless the API explicitly documents otherwise.

Readers MUST be able to retain a snapshot safely while a later revision is committed. The implementation MAY use shared immutable ownership, copy-on-write, or another strategy, but lifetime and thread-safety guarantees MUST be explicit.

## 6. ThemeManager contract

ThemeManager is the domain-facing access point for the active theme state. It MUST have one clearly defined application lifetime and one active committed snapshot per declared scope.

The public contract SHOULD provide operations equivalent to:

- `GetSnapshot()`: obtain an immutable active snapshot.
- `GetRevision()`: read the active revision.
- `GetToken<T>(stableKey)`: retrieve a token with explicit type checking.
- `ContainsToken(stableKey)`: query schema membership.
- `Validate(candidate)`: validate without changing active state.
- `Prepare(candidate)`: construct a fully validated candidate state.
- `Commit(preparedCandidate)`: atomically publish a candidate as the new active revision.
- `ResetToDefaults()`: commit the documented default theme through the same validation/notification path.
- `Subscribe / Unsubscribe`: observe committed changes using a lifetime-safe subscription contract.

The final names may follow repository naming conventions, but semantics MUST remain equivalent and unambiguous.

### 6.1 Atomic commit

Commit MUST be all-or-nothing:

1. Validate the complete candidate.
2. Resolve required values and fallback resources.
3. Ensure the candidate is compatible with the active schema/platform capabilities.
4. Construct a complete immutable snapshot.
5. Publish the new snapshot and revision as one atomic state transition.
6. Notify subscribers only after the new snapshot is visible.

If any step before publication fails, the previous snapshot MUST remain active and readable. A partially updated palette, metrics object, widget-state map, or mixed revision MUST never become visible.

### 6.2 Import and export

Import MUST validate the complete source before it can affect active state. Export MUST produce a stable, deterministic representation of a specific snapshot/revision. Exporting must not mutate the active theme.

The manager MUST distinguish:
- Missing token.
- Wrong token type.
- Invalid token value.
- Unsupported schema version.
- Unsupported platform capability.
- Resource-resolution failure.
- Persistence failure.
- Notification/delivery failure.

A default value MUST NOT disguise these failures unless a specific token has an explicit fallback policy.

### 6.3 Reset

Reset MUST restore the canonical defaults for the active schema, not merely clear a few maps. It MUST preserve the manager's invariants, advance revision according to the documented no-op policy, and notify consumers through the same committed-change mechanism.

## 7. Widget style integration

Theme.hpp MAY expose the theme-level style data needed to connect with WidgetStylingEngine, but it MUST preserve a strict distinction:

- ThemePalette/ThemeMetrics/typed tokens define global semantic design values.
- ThemeWidgetStyle defines a widget's theme-level overrides.
- WidgetStylePatch defines a partial override for a visual state.
- WidgetStylingEngine resolves base style, theme values, widget overrides, and state precedence.
- Win32WidgetStylingAdapter applies the resolved result to native controls.

Visual states SHOULD cover the actual product interaction states, including normal, hover, pressed, focused, selected, disabled, checked, expanded, collapsed, loading, warning, and error where relevant.

Precedence MUST be documented and deterministic. A recommended order is: platform/accessibility constraints, semantic theme defaults, widget base style, widget-specific override, then transient visual-state patch. A higher-priority state MUST NOT accidentally erase unrelated properties from a lower-priority style.

A missing widget override MUST mean “use the documented inherited/default style”, not “use an uninitialized value”.

Widget identity used for persistence MUST be stable and logical. HWND values, pointer values, creation order, and transient control IDs MUST NOT be persisted as durable identity. Logical identities MUST be unique within their declared root/workspace scope and must have a documented migration strategy when a widget is renamed.

Theme.hpp MUST NOT become the owner of native widget enumeration or identity subclassing. That is adapter/integration behavior.

## 8. Preview and designer integration

A preview is a candidate state, not a committed theme. Preview operations MUST be isolated from the active snapshot and from unrelated workspaces.

The contract MUST support:
- Begin preview from a known base revision.
- Apply one or more candidate changes to the preview.
- Publish preview-only visual updates to the intended preview scope.
- Commit the validated candidate explicitly.
- Cancel preview and restore the last committed snapshot.
- Detect stale preview bases when another actor commits a newer revision.
- Release all preview resources and subscriptions when the preview owner closes.

Cancel MUST be idempotent and MUST NOT alter the committed revision. Preview failure MUST leave the active theme unchanged. A preview MUST NOT write to ThemeProfilesRepository unless the user explicitly invokes a save operation through the repository workflow.

ThemeDesigner owns authoring interactions and validation presentation. ThemeManager owns the committed domain state. Neither may silently assume the other's responsibilities.

## 9. Persistence and ThemeProfilesRepository boundary

ThemeManager MUST NOT own profile file paths, directory traversal, profile naming, retention, backup rotation, or repository metadata.

ThemeProfilesRepository owns durable profile storage. It MUST pass a bounded, versioned, validated data transfer object or equivalent payload to ThemeSystem. The manager MUST NOT reach into repository internals or independently read/write the repository's files.

The persistence contract MUST define:
- Schema version independently of application version.
- Stable token identifiers and serialization types.
- Maximum file size, token count, nesting/reference depth, and string lengths.
- Unknown-field policy and forward/backward compatibility.
- Migration and backup behavior.
- Atomic write/replace semantics at the repository layer.
- Error codes and whether a failed operation changed durable state.

The active theme and the profile repository's “active profile” reference MUST not diverge silently. The coordinating layer MUST define the transaction/recovery protocol for cases where profile persistence succeeds but application fails, or application commit succeeds but the profile reference cannot be updated.

## 10. Change notifications

Theme changes MUST be represented as an owned, immutable change description that identifies:

- Previous and new revision.
- Changed token categories or keys, when known.
- Whether widget styles/states were replaced.
- Whether a full refresh is required.
- The scope/workspace affected.
- A stable change/transaction identifier for diagnostics.

Notifications MUST be emitted only after a successful commit. Subscribers MUST be able to query the new snapshot during the callback.

Callbacks MUST NOT run while an internal state lock is held. Re-entrant changes MUST be serialized or rejected according to a documented policy; they MUST NOT corrupt the notification sequence.

For Win32 consumers, HWND callbacks MUST execute on the owning UI thread. Cross-thread publishers MUST enqueue owned data to a dispatcher and MUST NOT call window procedures or subscriber callbacks directly. Destroyed windows, expired subscriptions, callback exceptions, and dispatcher shutdown MUST be handled without use-after-free or blocking unrelated subscribers.

The dispatcher is a delivery mechanism; it MUST NOT become another source of theme truth.

## 11. Threading and lifetime contract

The API MUST explicitly state which operations are thread-safe.

A recommended contract is:
- Snapshot reads are safe from any thread.
- Candidate construction/validation may occur off the UI thread if its dependencies are thread-safe.
- Commit is serialized through one coordinator.
- Win32 application and widget updates occur on the owning UI thread.
- Subscribers are invoked without internal theme locks held.
- Subscription handles are RAII/lifetime-safe or have explicit unsubscribe guarantees.
- Shutdown prevents new work, drains or cancels queued notifications, and detaches native callbacks before their owners are destroyed.

No callback may outlive the manager, dispatcher, adapter, or subscribed window it references. No raw pointer or HWND may be treated as a durable identity.

## 12. Native resource and rendering boundary

Theme.hpp MUST NOT expose ownership of HBRUSH, HFONT, HBITMAP, Direct2D/DirectWrite resources, or other renderer-specific caches as part of the domain snapshot.

The Win32WidgetStylingAdapter MUST:
- Convert semantic theme values to native representations.
- Cache native resources by revision, DPI, color-space, and other relevant rendering context.
- Rebuild or invalidate caches when the relevant revision/context changes.
- Release GDI/COM resources deterministically.
- Avoid deleting resources while they are selected into a DC or still in use.
- Handle partial resource creation failure without leaving controls half-styled.
- Respect system high-contrast settings and accessibility overrides.
- Apply updates on the correct UI thread and minimize flicker.

A failed native resource rebuild MUST be reported. The adapter MUST retain a safe prior rendering state or use a documented fallback; it MUST NOT publish a false success.

## 13. Accessibility, contrast and platform adaptation

The theme contract MUST support accessibility as a first-class concern:

- Text/background and control-state contrast can be evaluated.
- Focus indicators remain visible and are not represented by color alone.
- Selection, warning, error, and disabled states remain distinguishable without relying solely on hue.
- High-contrast/system accessibility modes can override or constrain theme values.
- Text scaling and DPI changes do not corrupt stored semantic metrics.
- Reduced-motion preferences are honored by consumers that animate.
- Platform-specific resource conversion remains outside the theme domain.

A theme may be visually valid yet fail accessibility policy. Validation results MUST distinguish structural validity from accessibility warnings/errors. Policy may allow documented exceptions, but exceptions MUST be explicit and diagnosable.

## 14. Validation and diagnostics

Validation MUST be layered:

1. **Structural:** required keys, types, schema version, sizes, identifier syntax, and duplicate detection.
2. **Value/domain:** color representation, metric units/ranges, supported enum values, and semantic constraints.
3. **Cross-token:** relationships such as foreground/background contrast, compatible dimensions, and required paired roles.
4. **Platform/capability:** values that cannot be represented or applied by the active renderer.
5. **Consumer/application:** whether required consumers can apply the candidate without violating their contracts.

A diagnostic SHOULD contain a stable code, severity, token key or scope, concise message, and safe remediation guidance. It MUST NOT leak private filesystem paths or unrelated user/project data.

Validation MUST be deterministic for the same schema, candidate, and capability set. Diagnostics MUST be returned to the caller; they MUST NOT be reduced to an unexplained boolean where actionable detail is needed.

## 15. Security and untrusted data

Imported theme data MUST be treated as untrusted input. A theme definition MUST NOT:
- Execute code, scripts, commands, or plugins.
- Load arbitrary libraries.
- Access the network.
- Choose arbitrary filesystem paths.
- Allocate unbounded resources.
- Create unbounded references, cycles, or recursive structures.
- Override application permissions or security policy.
- Inject native handles or pointers.

All sizes, counts, strings, identifiers, numeric values, and references MUST be bounded and validated before allocation/application. Parsing belongs to a bounded serialization/repository layer, not to the public header.

## 16. Performance and scalability

The design MUST avoid resolving tokens or allocating native resources on every paint operation.

Expected behavior:
- Token lookup is bounded and efficient.
- Candidate validation and resolution occur once per candidate/revision, not per widget paint.
- Snapshot reads are cheap and do not require a global mutable lock on every access.
- A token-only change can identify affected consumers where safe.
- Full refresh remains available when dependency information is incomplete.
- Native resources are cached and invalidated by explicit revision/context.
- Repeated preview/commit/cancel cycles do not leak memory, handles, subscriptions, or queued notifications.

Performance budgets MUST be measured and recorded by tests/benchmarks. This document defines the requirements, not benchmark results.

## 17. Error semantics

Every failure-capable operation MUST define whether it:
- Leaves the active snapshot unchanged.
- Leaves the caller's candidate unchanged.
- May have changed durable repository state.
- May have partially updated native rendering state.
- Can be retried safely.
- Requires recovery or user intervention.

Failure MUST never be silently converted into success. Exceptions MUST NOT escape a `noexcept` boundary; either operations are genuinely non-throwing and report failure, or the signature must permit a documented error result. Catch-all handling without a diagnostic path is insufficient for operations where the caller needs to understand failure.

## 18. Testing contract

Tests MUST verify behavior, not merely that a method can be called.

### 18.1 Unit tests
- Palette and metric defaults and semantic role coverage.
- Token schema uniqueness, type safety, deterministic enumeration, and ranges.
- Snapshot immutability and revision behavior.
- Candidate validation and diagnostic codes.
- Atomic commit and rejected-candidate preservation.
- Widget-style precedence and missing-override behavior.
- Stable logical identity rules and invalid identity rejection.

### 18.2 Integration tests
- ThemeManager with ThemeTokenRegistry.
- ThemeManager with WidgetStylingEngine.
- Win32WidgetStylingAdapter applying a committed snapshot to representative native controls.
- ThemeDesigner preview, commit, cancel, and stale-preview detection.
- ThemeProfilesRepository load/save/import/export and recovery coordination.
- Multi-window notification consistency.
- Workspace isolation, including Creator Studio versus Audio Mixer.

### 18.3 Concurrency and lifecycle tests
- Concurrent snapshot readers during repeated commits.
- Concurrent candidate preparation with serialized commits.
- Subscriber removal during notification.
- Re-entrant publish/commit behavior.
- Window destruction with queued notifications.
- Dispatcher shutdown while work is pending.
- Adapter teardown while theme revisions are being delivered.
- No callback after owner destruction and no deadlock.

### 18.4 Failure and security tests
- Missing, duplicate, unknown, malformed, and wrong-typed tokens.
- Unsupported schema versions and failed migrations.
- Out-of-range and overflow metric values.
- Resource creation failure and partial adapter failure.
- Persistence failure before/after commit boundaries.
- Corrupt or oversized imported profile.
- Repeated preview cancellation and failed commits.
- High-contrast and accessibility policy violations.
- No arbitrary code/path/network behavior from imported data.

### 18.5 Performance tests
- Large token sets and many widgets.
- Multiple windows and workspaces.
- Frequent token updates and theme switching.
- Repeated preview/commit/cancel cycles.
- Snapshot read latency, commit latency, notification fan-out, native resource rebuild time, and handle/memory stability.

A test file, test name, or successful compile is not evidence that a test passed. Reports MUST state the exact command, environment, test count, pass/fail result, and untested areas.

## 19. Build, packaging and compatibility

The owning CMake target MUST publish the include directory and all required transitive dependencies consistently. Public headers MUST compile for intended consumers with the documented language standard and platform definitions.

The build contract MUST ensure:
- No accidental dependence on include order.
- No duplicate theme or widget-style implementation is linked.
- Public types have stable ownership and export visibility.
- Tests link the real production target where integration is claimed.
- Platform-specific tests are gated explicitly.
- Installation/package rules include the intended public headers and dependencies.
- A consumer can include Theme.hpp without reaching into private source paths.

Any public API change MUST include an impact review for all direct consumers and a migration path. The current implementation's compatibility requirements do not justify preserving two competing sources of truth.

## 20. Documentation requirements for Theme.hpp itself

The header's inline documentation SHOULD explain:
- The semantic meaning of each public type.
- The unit and representation of each value.
- Ownership and lifetime of returned snapshots/references.
- Thread-safety and callback thread.
- Failure and rollback behavior.
- Revision and notification ordering.
- The difference between preview and committed state.
- The boundary between theme data, widget styling, and native rendering.

Long implementation narratives, current test reports, and profile-format tutorials belong in their dedicated documents, not in the public header.

## 21. Acceptance criteria

Theme.hpp and its implementation are acceptable only when:

1. There is one authoritative, immutable committed theme snapshot per declared scope.
2. All public tokens are typed, stable, documented, and validated.
3. Palette and metrics have explicit semantics, units, and scaling rules.
4. Candidate validation cannot mutate the active state.
5. Commit is atomic and revisioned.
6. Rejected or failed candidates preserve the previous active state.
7. Widget styling remains owned by one WidgetStylingEngine.
8. Native painting and resource lifetime remain in Win32WidgetStylingAdapter.
9. ThemeDesigner preview is isolated and safely cancellable.
10. ThemeProfilesRepository remains the sole owner of durable profile files and metadata.
11. Change notifications occur after commit and obey UI-thread/lifetime rules.
12. No callback is invoked while internal state locks are held.
13. High-contrast, DPI, text scaling, and accessibility constraints are represented.
14. Imported data is bounded, validated, and incapable of executing code or selecting arbitrary paths.
15. Snapshot reads and repeated theme changes remain stable under concurrency and stress.
16. Unit, integration, concurrency, failure, security, and performance tests exercise the real production path.
17. Build/install consumers can use the public header through the supported CMake target.
18. No API reports success when validation, commit, persistence, or native application failed.
19. Creator Studio and Audio Mixer remain separate workspaces with no accidental shared transient state.
20. Every completion claim is supported by reproducible evidence.

## 22. Explicit non-goals

Theme.hpp is not responsible for:
- Designing or rendering the ThemeDesigner interface.
- Managing theme profile directories or file naming.
- Persisting workspace layout geometry.
- Owning a second widget style engine.
- Enumerating or subclassing HWND trees.
- Drawing controls or handling Win32 paint messages.
- Owning editor commands, project state, selection, timeline data, or media state.
- Merging Creator Studio and Audio Mixer workspaces.
- Claiming build/test/runtime success without executed evidence.

## 23. Final architectural rule

**Theme.hpp defines the stable, typed, revisioned contract for theme data. ThemeManager coordinates the committed data state; WidgetStylingEngine resolves widget appearance; Win32WidgetStylingAdapter performs native rendering; ThemeDesigner authors previews; ThemeProfilesRepository owns persistence; and ThemeChangeDispatcher delivers committed changes safely.**

These responsibilities MUST remain distinct while presenting one consistent visual identity across GPlatform. A solution that duplicates ownership, exposes mutable partial state, applies unvalidated data, or confuses a preview with a committed theme does not satisfy this contract.
