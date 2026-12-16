# Runtime Plugin Architecture — Professional Architecture Assessment & Roadmap

**System:** 54 — Runtime Plugin Architecture  
**Level:** 6 — Game Runtime and Execution  
**Canonical owner:** Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/  
**Document status:** Architecture assessment and implementation specification, not a claim that the roadmap is implemented.  
**Assessment basis:** Repository files inspected on 2026-12-16.

---

## 1. Executive assessment

Runtime Plugin Architecture is the runtime extension boundary that allows engine and game capabilities to be added without recompiling the whole host for every extension. It should own plugin discovery, package validation, ABI compatibility, dependency resolution, authorization, loading, activation, callback registration, health monitoring, safe deactivation, unloading, reload, diagnostics, and compatibility policy.

The repository already contains meaningful foundations in two host integrations:

1. **GPlatform runtime integration** — a versioned C-compatible descriptor and host-function table, scheduler/event integration, capability checks, callback draining, safe-point lifecycle operations, fault quarantine, and a real DLL integration-test fixture.
2. **StandaloneEngine integration** — dynamic-library abstraction, ABI descriptor/fingerprint checks, registry and manager, SHA-256/trusted-root validation, explicit capability allowlists, default-deny in-process loading, hot-reload tests, security tests, and a written security-boundary warning.

These are substantial foundations, but they are not yet evidence of one unified, production-complete plugin platform. The two integrations currently expose different plugin contracts and lifecycle models. The GPlatform host uses a C-compatible descriptor/host table; StandaloneEngine uses a C++ IPlugin interface plus separate exported factory/destructor and an ABI fingerprint. Their behavior, portability, security controls, package model, and lifecycle guarantees must be reconciled through one normative architecture specification and host-specific adapters.

**Overall judgement:** strong prototype/early production foundations; not yet a verified, cross-platform, third-party-safe plugin ecosystem. Do not describe arbitrary native plugins as sandboxed. Native in-process code has the privileges of the host process.

## 2. What the system is responsible for

The system must provide these capabilities as one coherent lifecycle:

1. Discover plugin packages from configured roots.
2. Parse and validate a versioned manifest before loading executable code.
3. Validate identity, package structure, target platform, architecture, engine compatibility, ABI version, plugin version, signature/hash, and declared capabilities.
4. Resolve dependencies, version ranges, conflicts, optional dependencies, and deterministic load order.
5. Authorize every requested capability against host policy and the current security context.
6. Load the module using a platform abstraction and resolve only documented exports.
7. Create the plugin instance and pass a bounded, versioned host API.
8. Initialize transactionally: registrations are staged and either committed together or fully rolled back.
9. Activate only after dependencies and required host services are ready.
10. Track callbacks, jobs, event subscriptions, resources, handles, and outstanding asynchronous work owned by the plugin.
11. Detect callback failures, contain them, quarantine unhealthy plugins, and produce actionable diagnostics.
12. Deactivate at safe points, stop new work, drain in-flight work, unregister owned resources, and release plugin memory before unloading the library.
13. Reload with compatibility checks, rollback, and optional explicit state migration.
14. Expose status, provenance, permissions, health, lifecycle history, and performance telemetry.
15. Support deterministic shutdown and reverse dependency-order teardown.

## 3. Current repository inventory

### 3.1 GPlatform integration

Current files observed:

- GPlatform/include/GPlatform/Runtime/RuntimePlugin.hpp
  - ABI version 1 and Engine API version 1.
  - Capability bits: RuntimeSystems, Events, SceneRead, SceneWrite.
  - C-compatible host API table and plugin descriptor.
  - Factory, destroy, load, unload, system-update, and event callback function pointers.
- GPlatform/include/GPlatform/Runtime/RuntimePluginManager.hpp
  - Load, unload, reload, unload-all, pending-fault processing, event publishing, status queries.
  - Scheduler and EventBus integration.
  - Safe-point predicate and per-plugin callback state.
- GPlatform/src/RuntimePluginManager.cpp
  - Dynamic module lifecycle, host API callbacks, callback gate/in-flight tracking, capability enforcement, event and scheduler registration, and fault handling.
- GPlatform/integrations/DependencyGraph/PluginSubsystemAdapter.hpp/.cpp
  - Dependency-graph subsystem adapter integration.
- GPlatform/docs/RUNTIME_PLUGINS.md
  - Current ABI, capabilities, lifecycle, reload, fault handling, host-surface limits, and Windows/MSVC integration-test instructions.
- GPlatform/tests/RuntimePluginTestContract.hpp
- GPlatform/tests/RuntimePluginTestPlugin.cpp
- GPlatform/tests/RuntimePluginTests.cpp
  - Real test DLL fixture and runtime integration coverage for capability rejection, scheduler registration, event delivery, reload, callback fault quarantine, safe-point unload, and callback removal.

**Observed constraints and gaps:**

- The documented GPlatform plugin module is a native Windows DLL. A cross-platform loader contract is not demonstrated by the inspected documentation.
- ABI and Engine API versions are currently fixed at version 1. A formal compatibility matrix and ABI evolution policy are still needed.
- The host API is intentionally narrow: scheduler registration, named byte events, entity-count reads, and entity creation. Rendering/GPU resources, filesystem access, broad component access, and process isolation are not part of this ABI.
- The documented reload restores the prior library if replacement fails, but does not migrate plugin-owned memory/state.
- Dependencies must already be loaded; a complete package-level dependency solver and cycle diagnostics are not documented.
- The descriptor is exported from the binary; a separate pre-load manifest/package validation and signature-verification pipeline is not demonstrated.
- Capability gating is not an OS sandbox. A DLL executes inside the host process.
- Verify the production source is linked into the intended runtime target on every supported configuration; the root CMake file contains a GPlatform plugin test target, but test-target presence alone does not prove every production integration path.

### 3.2 StandaloneEngine integration

Current files observed:

- StandaloneEngine/include/Engine/Plugins/DynamicLibrary.hpp
- StandaloneEngine/src/Plugins/DynamicLibrary.cpp
  - Dynamic library RAII abstraction.
- StandaloneEngine/include/Engine/Plugins/PluginABI.hpp
  - ABI descriptor and compatibility fingerprint.
- StandaloneEngine/include/Engine/Plugins/PluginRegistry.hpp
- StandaloneEngine/src/Plugins/PluginRegistry.cpp
  - In-process plugin registry and dependency-aware unload.
- StandaloneEngine/include/Engine/Plugins/PluginManager.hpp
- StandaloneEngine/src/Plugins/PluginManager.cpp
  - Load, reload, unload, acquire, security-context authorization, and dependency checks.
- StandaloneEngine/include/Engine/Plugins/PluginSecurity.hpp
- StandaloneEngine/src/Plugins/PluginSecurity.cpp
  - Trusted roots, SHA-256 allowlist, file-size limit, canonical path checks, regular-file/non-symlink validation, and writable-permission checks.
- StandaloneEngine/docs/PLUGIN_SECURITY_BOUNDARY.md
  - Explicitly documents that in-process native code is not sandboxed, the default-deny policy, and the need for an isolated worker process for untrusted plugins.
- StandaloneEngine/tests/Plugins/
  - ABI, manager, security, and hot-reload test sources; compatible/incompatible test plugin fixtures.
- StandaloneEngine/tests/Security/RuntimeSecurityTests.cpp

**Observed constraints and gaps:**

- allow_in_process_execution defaults to false. This is the correct safe default; do not weaken it to make third-party plugins appear supported.
- The security document identifies a time-of-check/time-of-use limitation: the file is validated by path and later opened by path, rather than loading from an immutable already-verified handle.
- Plugin capability declarations are queried by executing module code after the library has been mapped and its factory/metadata methods have run. They cannot protect against malicious native code.
- The C++ IPlugin interface is a separate ABI model from the GPlatform C-compatible host API. Cross-compiler and cross-runtime C++ ABI compatibility must not be assumed.
- The public find() API returns a raw pointer. Its lifetime is not protected like the shared ownership lease returned by acquire(); prefer a lease/handle-only API or clearly constrain raw-pointer use.
- Reload and unload behavior must be verified against concurrent users, outstanding callbacks, and retained plugin object leases. A library must never be unloaded while any code or object originating from it can still execute.
- The current security checks are useful hardening for trusted binaries, not a substitute for operating-system isolation, signed publisher identity, or secure update distribution.

### 3.3 Architectural inconsistency to resolve

| Concern | GPlatform runtime | StandaloneEngine |
|---|---|---|
| Plugin boundary | C-compatible descriptor and host function table | C++ IPlugin plus exported factory/destructor |
| ABI compatibility | ABI/API integer versions | ABI descriptor/fingerprint |
| Capabilities | Bitmask in descriptor and host table | String capability declarations and policy |
| Host services | Scheduler, events, limited scene operations | Engine plugin interface and runtime security authority |
| Lifecycle safety | Explicit runtime safe-point and callback gate | Lifecycle mutex and shared ownership lease |
| Fault containment | Callback failure quarantine and runtime diagnostics | Result/error handling; verify equivalent fault quarantine |
| Binary trust | Native DLL trust warning | SHA-256, trusted roots, size/permission checks, default deny |
| Untrusted-code isolation | Not provided | Not provided; explicitly documented as future worker-process requirement |

**Decision required:** define one canonical plugin contract and lifecycle semantics. Retain host-specific adapters where the hosts genuinely differ, but do not maintain two competing definitions of plugin identity, versioning, permissions, lifecycle state, and failure semantics. Prefer a stable C ABI for the cross-module binary boundary; C++ interfaces may remain private implementation details within a single compatible toolchain/build.

## 4. Target professional architecture

Use a layered architecture with explicit ownership and narrow interfaces:

    Plugin Package / Catalog
              |
              v
    Manifest + Signature + Compatibility Validation
              |
              v
    Dependency Resolver + Policy Authorization
              |
              v
    Plugin Runtime Coordinator
              |
              +--> Platform Module Loader
              +--> ABI / Host API Bridge
              +--> Lifecycle State Machine
              +--> Capability Broker
              +--> Resource & Registration Ownership
              +--> Callback / Job Quiescence
              +--> Fault Containment
              +--> Reload & Rollback Coordinator
              |
              v
    Host Adapters
       +----+-------------------+
       |                        |
    GPlatform Runtime      StandaloneEngine
    Scheduler/EventBus     Engine services
    Scene capability       Runtime security
       |                        |
       +----------+-------------+
                  |
           Diagnostics / Telemetry

### 4.1 Core architectural rules

- The plugin coordinator owns lifecycle state; plugins cannot mutate manager internals.
- The host defines interfaces; plugins implement them. Dependencies point toward stable host contracts, not concrete host internals.
- No STL containers, exceptions, RTTI objects, C++ standard-library ownership types, or allocator-owned memory cross the stable C ABI.
- Every cross-boundary structure carries a size and version field. Unknown versions and unsupported required fields fail closed.
- Every plugin-owned registration returns an opaque token/handle owned by the host. All tokens are revoked during rollback, deactivation, and unload.
- Every callback entry is guarded by an admission gate and in-flight counter. Unload closes admission and drains all active callbacks and plugin-originated jobs before releasing code.
- All lifecycle changes occur on a coordinator-controlled safe point or explicit lifecycle executor. Never unload a module from inside one of its callbacks.
- Initialization is transactional. If any stage fails, reverse all staged registrations and destroy the instance while the module is still mapped.
- Do not expose arbitrary engine internals as convenience APIs. Add a capability only with a threat analysis, owner, limits, and tests.
- Host API calls validate pointers, lengths, identifiers, enum values, versions, handles, and thread/context rules at the boundary.
- The plugin manager must not depend upward on Level 7–10. Higher levels consume this level's public contracts.

### 4.2 Canonical lifecycle state machine

Required states:

- Discovered
- ManifestValidated
- BinaryVerified
- DependencyResolved
- Authorized
- Mapped
- InstanceCreated
- Initializing
- Initialized
- Active
- Quiescing
- Deactivating
- Unloading
- Unloaded
- Faulted
- Rejected

Every transition must have a single owner, preconditions, timeout/failure behavior, rollback action, and diagnostic event. Invalid transitions must be rejected. State changes must be observable and testable.

### 4.3 Plugin manifest and package format

Add a versioned manifest that can be read and validated before loading the native library. A proposed package contains:

    ExamplePlugin.gplugin/
      plugin.json
      binaries/
        windows-x64/ExamplePlugin.dll
        linux-x64/ExamplePlugin.so
        macos-arm64/ExamplePlugin.dylib
      assets/
      licenses/
      signatures/
        publisher-signature
      README.md

The manifest should define:

- Schema version and stable reverse-domain plugin ID.
- Display name, description, publisher identity, homepage/support URL, license, and project version.
- Plugin semantic version and supported engine-version range.
- ABI family/version and host API minimum/maximum.
- Target OS, CPU architecture, compiler/runtime constraints where relevant.
- Binary relative path and cryptographic digest for each target.
- Required, optional, and conflicting plugin dependencies with version ranges.
- Required and optional capabilities, with human-readable purpose.
- Load phase and activation conditions.
- Content/assets declarations and resource limits.
- Signature/key identity and provenance metadata.
- Optional state migration version and migration compatibility declaration.

Manifest parsing must reject duplicate keys, malformed UTF-8, oversized input, path traversal, absolute package paths, symlink escapes, duplicate IDs, invalid semantic versions, unsupported schema versions, and unknown required fields. Never execute code to discover basic package metadata.

### 4.4 Dependency resolver

Implement a deterministic resolver that supports:

- Semantic-version constraints and compatibility ranges.
- Required and optional dependencies.
- Conflict declarations.
- Missing dependency diagnostics with the complete dependency chain.
- Cycle detection with a readable cycle path.
- Topological activation order and reverse deactivation order.
- Atomic group activation: if a required member fails, the group does not remain partially active.
- Dependency pinning/lock snapshots for reproducible builds and deployments.

Do not rely only on “dependency already loaded” checks as the final dependency architecture.

### 4.5 Capability and security model

Define capability IDs centrally and version them. Each capability must specify:
- What operation it permits.
- Whether it is read-only or mutating.
- Required execution thread/context.
- Resource and rate limits.
- Whether user/operator consent is required.
- Revocation behavior.
- Audit/diagnostic events.
- Tests for both allowed and denied cases.

Suggested capability domains (all are proposals until implemented):

- Runtime systems and frame hooks.
- Event subscribe/publish.
- Scene read and narrowly scoped scene mutation.
- Asset/resource read and controlled registration.
- Audio, input, UI extension points.
- Network access through a host broker, never unrestricted by default.
- File access through scoped virtual paths.
- Storage/configuration access through quotas and validated schemas.
- Telemetry/logging.
- Editor-only extension APIs, kept out of shipping runtime builds.

**Security tiers:**

1. **Built-in/trusted in-process:** signed/pinned first-party code, reviewed and shipped with the host.
2. **Approved in-process:** explicitly trusted publisher and exact binary provenance; still has host-process privileges.
3. **Untrusted/out-of-process:** mandatory worker process with OS-enforced isolation, bounded IPC, separate identity, filesystem/network restrictions, CPU/memory/time/process limits, watchdog, crash restart, and kill/revoke controls.

Do not claim tier 2 is sandboxed. Do not enable tier 3 until the worker and its platform-specific isolation tests exist.

### 4.6 Cross-platform module loader

Introduce one platform abstraction with explicit implementations and tests:

- Windows: LoadLibraryEx with safe search flags, restricted DLL search paths, verified-file strategy, and architecture validation.
- Linux: dlopen with controlled paths and documented symbol visibility/loader constraints.
- macOS: dlopen with code-signing/notarization policy where applicable and hardened runtime considerations.

The loader must:
- Load only an already-validated binary from a controlled package root.
- Resolve exact versioned export names.
- Validate descriptor size/version before reading optional fields.
- Reject missing or duplicate required exports.
- Keep the module mapped until all instance objects, callbacks, jobs, threads, and leases are gone.
- Return structured error codes and preserve OS loader diagnostics.
- Avoid current-working-directory and ambient search-path dependency.

A cross-platform abstraction is not complete until each platform has real loader tests on its supported CI/build environment.

### 4.7 ABI and host API evolution

Define a stable ABI policy:

- C calling convention and explicit export visibility.
- Fixed-width scalar types and documented alignment/packing.
- Struct size + abi_version headers.
- Opaque handles instead of host object pointers where practical.
- Host-owned allocation/free functions for buffers crossing the boundary.
- Explicit string encoding and length semantics (UTF-8 recommended).
- Error result structure with stable error code and caller-owned output buffer.
- No exceptions across the boundary; catch every plugin entry point.
- Additive optional fields only when size/version rules permit.
- Breaking changes require a new ABI major version and migration window.
- Publish an ABI compatibility matrix and compile-time layout assertions.
- Test ABI from separately compiled plugin fixtures, not only code built in the same target.

### 4.8 Transactional registration and resource ownership

Every registration API should return a host-owned token. The host tracks ownership by plugin ID and generation:

- Scheduler system tokens.
- Event subscriptions.
- Commands/actions.
- Asset types and resource factories.
- UI extension registrations.
- Input mappings.
- Background jobs and timers.
- File/resource handles.
- Network/session callbacks.
- Any host callback or delegate.

On failed initialization, deactivation, fault, or unload, revoke registrations in deterministic reverse order. A generation number prevents stale callbacks from a previous reload from being accepted by the new instance.

### 4.9 Fault containment and recovery

- Catch all plugin callback exceptions at the ABI boundary.
- Treat timeouts, invalid host calls, repeated budget violations, and callback failures as health signals.
- Quarantine unhealthy plugins and stop admitting new callbacks.
- Ensure one plugin's failure cannot corrupt the manager or prevent unrelated plugins from unloading.
- Record plugin ID, version, binary digest, phase, callback name, frame/job ID, error code, and stack trace where available.
- Provide configurable restart policy only for isolated worker processes. Restarting an in-process DLL is not a reliable recovery from memory corruption.
- Preserve the previous known-good version during update/reload and make rollback deterministic.

### 4.10 Hot reload and state migration

Hot reload is a controlled transaction, not simply unload followed by load.

Required stages:
1. Validate replacement package and ABI.
2. Resolve dependent-plugin impact.
3. Ask old instance to prepare for quiescence.
4. Stop new callback admission and drain active work.
5. Serialize state through a versioned, bounded, host-owned state buffer if migration is supported.
6. Deactivate and release registrations.
7. Load and initialize replacement.
8. Migrate/validate state.
9. Commit replacement and increment plugin generation.
10. If any step fails, restore the previous known-good binary and state where supported.

State migration must be optional and explicitly versioned. Never assume arbitrary C++ object memory can be copied between DLL versions.

## 5. Recommended repository structure

Keep the existing canonical module directory. The following is the target organization; it is a plan, not a statement that all files already exist.

    RuntimePluginArchitecture/
      README.md
      ARCHITECTURE_AND_ROADMAP.md
      CMakeLists.txt                         # module-owned target, if compatible with repo build design
      contracts/
        ABI_VERSIONING.md
        HOST_API_CONTRACT.md
        CAPABILITY_CATALOG.md
        LIFECYCLE_STATE_MACHINE.md
        PLUGIN_MANIFEST_SCHEMA.md
        SECURITY_THREAT_MODEL.md
        COMPATIBILITY_MATRIX.md
      common/
        include/                             # shared normative contract only
        src/                                 # host-neutral validation/resolution
      GPlatform/
        include/
        src/
        integrations/
        docs/
        tests/
      StandaloneEngine/
        include/
        src/
        docs/
        tests/
      platform/
        windows/
        linux/
        macos/
      package/
        manifest/
        signature/
        validation/
      worker/
        protocol/
        host/
        sandbox/
      tools/
        plugin_inspector/
        package_validator/
        signing/
      tests/
        Unit/
        ABI/
        Integration/
        Security/
        FaultInjection/
        Concurrency/
        Stress/
        Compatibility/
        CrossPlatform/
      samples/
        minimal_plugin/
        event_plugin/
        system_plugin/
        dependency_chain/
        failing_plugin/
        incompatible_abi_plugin/

Do not move existing files merely to match this drawing. First settle ownership, target boundaries, and CMake integration; then migrate incrementally while preserving one authoritative implementation per responsibility.

## 6. Missing or recommended deliverables

| Deliverable | Current evidence | Priority |
|---|---|---|
| Unified normative ABI/host contract | Two different host contracts exist | P0 |
| Plugin manifest schema and pre-load validator | Not demonstrated in inspected module | P0 |
| ABI versioning and compatibility matrix | Version/fingerprint checks exist; policy incomplete | P0 |
| Formal lifecycle state machine | Lifecycle functions exist; formal transition contract missing | P0 |
| Transactional registration/rollback | Cleanup mechanisms exist; full transaction contract needs proof | P0 |
| Dependency solver with semver ranges/cycle diagnostics | Loaded-dependency checks exist | P1 |
| Cross-platform loader implementation and tests | GPlatform docs Windows; Standalone abstraction present | P1 |
| Safe verified-file loading / TOCTOU mitigation | Explicitly identified limitation | P0 |
| Publisher signatures and revocation policy | Hash allowlist exists; publisher signing/revocation not demonstrated | P1 |
| Isolated worker process for untrusted plugins | Documented as missing/future | P0 before third-party plugins |
| State migration across reload | Not supported in GPlatform docs | P2 |
| Plugin package manager/catalog/update channel | Not demonstrated | P2 |
| Plugin inspector and diagnostics UI/CLI | Runtime status/diagnostics foundations exist | P2 |
| Performance budgets and telemetry | Not demonstrated as a full plugin budget system | P1 |
| Module-owned build/test boundary | Root test integration exists; standalone module boundary should be verified | P1 |
| Samples and developer SDK documentation | Test DLLs exist; distributable SDK/sample suite not demonstrated | P2 |

## 7. Implementation roadmap and acceptance gates

### Phase 0 — Architecture and build ownership (P0)

- Write and approve the canonical contract.
- Decide whether the stable shared boundary is C ABI; retain private C++ wrappers where safe.
- Document which host owns each service and which adapter implements it.
- Verify source files are compiled into the correct production targets and test targets.
- Define supported OS/architecture/compiler combinations.
- Add module-owned CMake targets only if consistent with the repository's level/module build rules.
- No duplicate manager, registry, or ABI owner may be introduced.

**Exit gate:** architecture decision record, dependency graph, target/source ownership map, and a reproducible build plan exist.

### Phase 1 — ABI, manifest, and validation (P0)

- Define versioned manifest schema.
- Implement strict parser and package path validation.
- Verify binary digest/signature before mapping code.
- Define ABI descriptor size/version rules and compatibility matrix.
- Add malformed manifest, truncated descriptor, wrong architecture, missing export, bad digest, revoked publisher, and unsupported ABI tests.

**Exit gate:** invalid packages are rejected before plugin code executes.

### Phase 2 — Lifecycle and dependency correctness (P0)

- Implement formal state machine and deterministic dependency resolver.
- Make initialization transactional.
- Track every registration/resource/job by plugin generation.
- Enforce safe-point operations and callback/job draining.
- Test cycles, dependency removal, concurrent callback/unload, stale handles, partial initialization, and shutdown order.

**Exit gate:** no plugin code executes after module release; failed initialization leaves no registrations or leaked resources.

### Phase 3 — Security and isolation (P0/P1)

- Keep in-process execution deny-by-default for untrusted extensions.
- Mitigate file replacement/TOCTOU between verification and load.
- Add publisher signing, key rotation, revocation, and audit trail.
- Implement worker process and bounded IPC before enabling untrusted native plugins.
- Apply OS-level restrictions and resource quotas per supported platform.

**Exit gate:** threat model and security tests demonstrate the stated trust tier; no sandbox claims without OS enforcement.

### Phase 4 — Host adapters and ecosystem APIs (P1)

- Implement GPlatform and StandaloneEngine adapters against the same normative contract.
- Add scoped asset/resource, audio, input, UI, and network broker APIs only as actual host requirements arise.
- Keep editor-only APIs separate from shipping runtime APIs.
- Provide stable handles and API documentation.

**Exit gate:** same plugin contract behaves consistently across supported hosts without upward dependencies.

### Phase 5 — Hot reload, tools, and distribution (P2)

- Add optional state migration.
- Add package validator/inspector, plugin diagnostics, signing and packaging tools.
- Add catalog/update mechanism with rollback and pinned versions.
- Provide SDK templates, examples, and compatibility reports.

**Exit gate:** plugin authors can build, validate, package, sign, install, diagnose, update, and roll back without undocumented manual steps.

## 8. Required test strategy

### Unit tests

- Manifest schema and semantic-version parser.
- ABI size/version/fingerprint validation.
- Capability bitmask and policy evaluation.
- Dependency graph ordering, missing dependency, conflict, and cycle detection.
- Package path traversal and symlink rejection.
- Registration token ownership and generation validation.
- State transition validity.

### ABI and binary integration tests

- Independently compiled plugin fixture.
- Old/new compatible ABI fixtures.
- Incompatible major version and truncated descriptor.
- Missing export, null factory, invalid descriptor strings, invalid counts.
- Platform-specific load/unload and symbol resolution.
- Host API structure layout and calling convention checks.

### Security tests

- Default-deny behavior.
- Untrusted root, symlink, path traversal, writable directory, oversized binary.
- Digest mismatch and signature failure.
- Revoked signing key.
- File replacement between validation and load.
- Malformed IPC and oversized payload.
- Worker crash, timeout, resource exhaustion, and permission denial.
- Capability escalation and unknown capability rejection.

### Lifecycle, concurrency, and fault tests

- Partial onLoad failure rolls back every registration.
- Callback races with unload and reload.
- Callback blocked while quiescing.
- Outstanding jobs and handles prevent premature unload.
- Dependency-aware unload and reverse shutdown order.
- Faulted plugin no longer receives callbacks.
- Plugin crash in worker does not crash host.
- Stale generation callbacks are rejected.
- Failed replacement preserves old known-good plugin.

### Performance and soak tests

Measure and publish:
- Discovery and manifest validation latency.
- Cold load and activation latency.
- Per-callback overhead and scheduler cost.
- Event dispatch overhead.
- Memory overhead per loaded plugin.
- Reload and unload latency.
- Number of active callbacks/jobs during quiescence.
- Long-running leak and stability behavior.

Use configurable budgets based on target hardware; do not invent fixed performance claims before measurement. Keep benchmarks separate from correctness tests and record compiler, OS, CPU, build mode, and plugin count.

## 9. Operational requirements

- Plugin install roots must be explicit and non-writable by untrusted users.
- Production builds must define an allowlist/approval policy.
- Every plugin must have a stable ID, version, digest, publisher, license, and compatibility declaration.
- Log all load/activate/deactivate/reload/reject events with structured reason codes.
- Provide a way to disable a plugin at startup/recovery without loading it.
- Detect and report dependency failures before gameplay begins.
- Maintain a last-known-good plugin set and rollback metadata.
- Keep crash dumps and diagnostic records free of secrets.
- Document plugin data ownership, retention, and cleanup.
- Define deterministic behavior when a plugin is absent, disabled, incompatible, or faulty.

## 10. Definition of done

The system is not production complete until all applicable items are true:

- [ ] One authoritative ABI and lifecycle specification is published.
- [ ] GPlatform and StandaloneEngine adapters conform to it.
- [ ] Manifest validation happens before executable code is mapped.
- [ ] ABI compatibility is tested with independently compiled fixtures.
- [ ] Dependency resolution handles ranges, conflicts, and cycles.
- [ ] Initialization and registration are transactional.
- [ ] Every callback/job/resource is tracked and drained before unload.
- [ ] Safe-point and concurrency guarantees are tested.
- [ ] Capability authorization is deny-by-default and audited.
- [ ] Binary provenance/signature and revocation policy are implemented.
- [ ] TOCTOU mitigation is implemented and tested.
- [ ] Untrusted native plugins use a real OS-isolated worker process.
- [ ] Reload rollback is reliable; state migration is versioned if supported.
- [ ] Cross-platform loaders are tested on every claimed platform.
- [ ] Fault injection, security, stress, and performance tests are reproducible.
- [ ] Developer documentation and sample plugins are complete.
- [ ] Production integration is verified; test target presence alone is not accepted as proof.
- [ ] No placeholder or unconnected API is reported as implemented.

## 11. Recommended immediate work order

1. Reconcile the two current plugin contracts and publish the canonical ABI decision.
2. Audit actual CMake production linkage for both host integrations; confirm every implementation file is compiled exactly once.
3. Add manifest schema and a pre-load package validator.
4. Formalize lifecycle states, transactional registration, dependency graph resolution, and generation-safe callback ownership.
5. Close the StandaloneEngine verified-file/TOCTOU gap.
6. Keep untrusted in-process plugins disabled; design the worker-process protocol and platform isolation.
7. Expand ABI, concurrency, failure-injection, security, and cross-platform tests.
8. Only then expand host capabilities and plugin distribution tooling.

## 12. Repository governance and level boundaries

- This module is the sole authoritative owner of Runtime Plugin Architecture.
- All system-specific code, contracts, tests, and documentation belong under this module unless a host-level integration point must remain in its host-owned location.
- Host integration code may adapt this system but must not create a second independent plugin architecture.
- Level 6 may depend on Levels 1–5 and documented acyclic Level 6 contracts; lower levels must never depend on Level 6.
- Higher levels consume stable public APIs and must not reach into private implementation details.
- Contract changes require compatibility notes, migration guidance, and test impact documentation.
- Keep planned, partial, implemented, integrated, and verified statuses separate.
- All repository changes for this project must be committed directly to main; do not create or switch branches.
- After any push, do not trigger, rerun, or otherwise start GitHub Actions/workflows. Workflow execution is reserved for the repository owner.

---

## 13. References inspected

- [Module README](README.md)
- [GPlatform runtime plugin contract](GPlatform/docs/RUNTIME_PLUGINS.md)
- [GPlatform ABI header](GPlatform/include/GPlatform/Runtime/RuntimePlugin.hpp)
- [GPlatform manager header](GPlatform/include/GPlatform/Runtime/RuntimePluginManager.hpp)
- [GPlatform manager implementation](GPlatform/src/RuntimePluginManager.cpp)
- [GPlatform runtime integration test](GPlatform/tests/RuntimePluginTests.cpp)
- [StandaloneEngine security boundary](StandaloneEngine/docs/PLUGIN_SECURITY_BOUNDARY.md)
- [StandaloneEngine ABI](StandaloneEngine/include/Engine/Plugins/PluginABI.hpp)
- [StandaloneEngine manager](StandaloneEngine/src/Plugins/PluginManager.cpp)
- [StandaloneEngine security implementation](StandaloneEngine/src/Plugins/PluginSecurity.cpp)
- [StandaloneEngine hot-reload tests](StandaloneEngine/tests/Plugins/PluginHotReloadTests.cpp)
- [StandaloneEngine security tests](StandaloneEngine/tests/Plugins/PluginSecurityTests.cpp)

External architectural background: plugin boundaries should invert dependencies toward stable host-owned contracts; runtime execution flow and source dependency flow are intentionally different. See [Clean Architecture plugin architecture](https://github.com/MatthewKerns/software-development-best-practices-guide/blob/main/03-clean-architecture/PLUGIN_ARCHITECTURE.md). This is supporting background, not a substitute for repository evidence.
