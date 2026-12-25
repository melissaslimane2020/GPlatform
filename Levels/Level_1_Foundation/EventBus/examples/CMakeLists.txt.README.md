# EventBus Examples CMake Contract and Engineering Guide

## 1. Purpose

This document defines the intended engineering contract for `Levels/Level_1_Foundation/EventBus/examples/CMakeLists.txt`.

The file is the build-registration boundary for the executable examples shipped with the Level 1 EventBus subsystem. Its responsibility is narrow: declare one executable target for each maintained example, connect each executable to the public EventBus product target, and keep the examples isolated behind the EventBus examples option.

It is not responsible for implementing event delivery, defining event schemas, configuring application services, running examples, registering correctness tests, or measuring performance. Those responsibilities belong to the C++ example sources, the EventBus product target, the test suite, and the benchmark subsystem.

This document is normative. It specifies the contract the examples build file must preserve as the examples and public API evolve. A successful CMake configure alone does not prove that an example demonstrates correct EventBus behavior.

## 2. Ownership and architectural placement

- **Architecture level:** Level 1 — Foundation.
- **Owning subsystem:** EventBus.
- **Owning CMake module:** `Levels/Level_1_Foundation/EventBus/CMakeLists.txt`.
- **Registration file:** `Levels/Level_1_Foundation/EventBus/examples/CMakeLists.txt`.
- **Example implementations:** the C++ translation units in this directory.
- **Public dependency:** `GPlatform::Events`.
- **Public API entry point:** `<GPlatform/Events/Events.hpp>`, or a narrower public header when sufficient.
- **Supplementary system guide:** `../README.md`.

Level 1 owns the EventBus implementation and its example build integration. The examples are consumers of the EventBus API; they do not own or redefine the library.

The parent EventBus CMake module owns `GPLATFORM_EVENTS_BUILD_EXAMPLES` and decides whether this directory is added to the build graph. This directory must not introduce a competing option or add itself unconditionally.

## 3. Responsibility boundary

The file must:

1. Declare one executable target for each supported example.
2. Associate each target with its dedicated source file.
3. Link every executable privately to `GPlatform::Events`.
4. Preserve stable target names used by developers and build instructions.
5. Apply the target-local language, warning, and sanitizer policy required by the owning EventBus module.
6. Keep examples separate from the production library, tests, fuzzers, and benchmarks.
7. Remain declarative, deterministic, and safe to include as a subdirectory.

The file must not:

- add example sources to `GPlatformLevel1EventBus`;
- compile EventBus implementation sources a second time;
- link directly to private implementation targets or source paths;
- include private implementation headers on behalf of an example;
- create or modify global compiler flags, global include paths, or global linker settings;
- discover optional packages that are not direct requirements of an example;
- download dependencies or perform network operations during configure/build;
- execute examples during configuration or compilation;
- register examples as CTest correctness tests;
- generate runtime data or build outputs in the source tree;
- introduce machine-specific absolute paths;
- change EventBus public dependencies or its install/export contract;
- make examples part of the default production build.

Application-specific setup belongs in the C++ source and its example guide. Product dependencies belong to the EventBus target. Optional profile selection belongs to the parent EventBus CMake module.

## 4. Registered example targets

The registration contract contains four independently buildable executables:

| CMake target | Source file | Teaching purpose |
|---|---|---|
| `EventsBasicPublishSubscribe` | `BasicPublishSubscribe.cpp` | Typed event publication, subscription, and inspection of the synchronous delivery result. |
| `EventsScopedSubscription` | `ScopedSubscription.cpp` | Subscription-handle lifetime, scoped unsubscription, and behavior after the subscriber leaves scope. |
| `EventsAsyncDispatch` | `AsyncDispatch.cpp` | Local asynchronous admission, callback execution, safe cross-thread completion observation, and orderly shutdown. |
| `EventsAdvancedBus` | `AdvancedEventBus.cpp` | Schema registration, event context, routing, subscription filtering, synchronous/asynchronous publication, history inspection, and lifecycle management. |

Each target name is a stable developer-facing build interface. Documentation, local scripts, IDE configurations, and developer workflows may address targets by these names. Renaming a target, changing its source association, or removing an example requires updating all affected documentation and in-repository references in the same change.

Each source file has one owning executable target. Do not combine all examples into one executable: independent targets let developers build and run one concept without compiling or executing unrelated demonstrations.

The target inventory must remain synchronized with the source files and source-specific guides. Adding an example requires an explicit target and source file; it must not be discovered implicitly through a directory glob.

## 5. Product linkage and dependency ownership

Every example must link privately to the public target:

```cmake
target_link_libraries(<example-target> PRIVATE GPlatform::Events)
```

The EventBus module defines the concrete product library `GPlatformLevel1EventBus` and its public aliases, including `GPlatform::Events`. The examples layer must use the public alias rather than depending on the concrete implementation target name.

Private linkage is correct because an example executable consumes EventBus; it does not expose EventBus as part of a reusable public interface of its own.

The examples must rely on the EventBus target to propagate its public requirements. The owning EventBus target declares C++20 and its production link requirements, including:

- `Threads::Threads`;
- `OpenSSL::Crypto` from the required OpenSSL 3.x Crypto component;
- `ws2_32` on Windows for the EventBus transport implementation.

The examples build file must not manually repeat these transitive product dependencies. Repeating them duplicates ownership and can drift from the actual EventBus package contract. If an example introduces a genuinely new direct dependency, link it only to the affected example target and document why it is required.

No example may link against a private `detail` target, compile files from `../src`, or reach into EventBus implementation directories to make a demonstration work. The examples must validate the public consumption boundary used by downstream GPlatform components.

## 6. Language standard and target-local build policy

All example translation units must compile as C++20, matching the EventBus public API contract.

The language requirement should be explicit and target-local where practical:

```cmake
target_compile_features(<example-target> PRIVATE cxx_std_20)
```

The public EventBus target also publishes its C++20 requirement, so consumers receive the required language feature through target linkage. An explicit requirement on each executable nevertheless makes the example's own source-level contract visible and resilient to later changes in the product target's implementation details.

Compiler warnings must remain target-local. The intended baseline is:

- **MSVC:** `/W4 /permissive- /Zc:__cplusplus`
- **GCC and Clang:** `-Wall -Wextra -Wpedantic`

Do not apply these options through global variables or directory-wide commands that affect unrelated Level 1 systems. If the repository introduces a shared target-configuration helper, use it rather than creating a second policy here.

When the EventBus sanitizer profile is enabled, each example target must receive the sanitizer instrumentation and link requirements appropriate to that profile through the parent-owned `gplatform_events_apply_sanitizer(<target>)` helper. Do not invent a second sanitizer option or duplicate compiler/platform compatibility checks in this directory.

The supported sanitizer profiles are controlled by the parent module. The examples directory must not silently override the selected profile. Unsupported compiler/profile combinations must fail through the owning policy rather than producing partially instrumented executables.

## 7. Opt-in configuration and build isolation

The parent EventBus module owns the option:

```cmake
option(GPLATFORM_EVENTS_BUILD_EXAMPLES
    "Build GPlatform EventBus examples"
    OFF)

if(GPLATFORM_EVENTS_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
```

The default is `OFF`. The examples directory must be absent from the configured target graph unless the option is explicitly enabled.

Required behavior:

| Configuration | Expected behavior |
|---|---|
| `GPLATFORM_EVENTS_BUILD_EXAMPLES=OFF` | No example executable targets are created. |
| `GPLATFORM_EVENTS_BUILD_EXAMPLES=ON` | All four registered example targets are available for explicit building. |
| Examples ON, tests OFF | Examples build without enabling the EventBus test suite. |
| Examples ON, benchmarks OFF | Examples build without creating benchmark targets. |
| Examples ON, fuzzers OFF | Examples build without requiring Clang/libFuzzer. |
| Examples ON, stress tests OFF | Examples build without enabling the concurrency/stress profile. |

Enabling examples must not implicitly enable tests, stress tests, fuzzers, or benchmarks. Disabling examples must not change the production EventBus library, its public API, or its installation/export behavior.

The examples option is a build-profile switch, not a runtime feature flag. It must not change EventBus behavior for consumers that do not build the examples.

## 8. Build and run workflow

Use an out-of-source build directory. The repository root rejects in-source builds, and generated CMake files, object files, executables, and runtime artifacts must remain outside the source tree.

A focused examples configuration is:

```powershell
cmake -S . -B build/events-examples -DGPLATFORM_EVENTS_BUILD_EXAMPLES=ON -DGPLATFORM_EVENTS_BUILD_TESTS=OFF -DGPLATFORM_EVENTS_BUILD_STRESS_TESTS=OFF -DGPLATFORM_EVENTS_BUILD_FUZZERS=OFF -DGPLATFORM_EVENTS_BUILD_BENCHMARKS=OFF
```

Build one example at a time:

```powershell
cmake --build build/events-examples --config Debug --target EventsBasicPublishSubscribe
cmake --build build/events-examples --config Debug --target EventsScopedSubscription
cmake --build build/events-examples --config Debug --target EventsAsyncDispatch
cmake --build build/events-examples --config Debug --target EventsAdvancedBus
```

Build all registered examples:

```powershell
cmake --build build/events-examples --config Debug
```

For a single-configuration generator, select the configuration at configure time, for example with `-DCMAKE_BUILD_TYPE=Debug`; `--config` is primarily relevant to multi-configuration generators. Executable output paths depend on the generator and configuration and must not be hard-coded here.

The current repository root supports the full desktop GPlatform build on Windows 10/11 x64 and performs platform validation before adding the desktop subsystem graph. The EventBus subdirectory's declarations do not remove that root-level platform requirement. A full repository build must satisfy the root toolchain/platform contract as well as EventBus's Threads and OpenSSL requirements.

## 9. Execution is separate from configuration and compilation

CMake configuration declares targets. Compilation produces executables. Running an example is a separate, explicit developer action.

The examples build file must not use `execute_process()`, custom commands, post-build hooks, or CMake test registration to run programs automatically.

Each example must be runnable independently and communicate its own outcome through its process exit code. The C++ source and its dedicated guide own the exact scenario, expected output, failure behavior, and timeout semantics.

The build file must not imply that:

- successful compilation proves successful event delivery;
- successful synchronous publication proves durable persistence;
- asynchronous queue admission proves callback completion;
- a local in-process example proves distributed transport behavior;
- a successful example run replaces EventBus unit, integration, stress, security, or reliability tests.

## 10. Separation from tests, fuzzers, and benchmarks

Examples are educational executable clients, not correctness-test infrastructure.

| Build area | Owner | Purpose |
|---|---|---|
| Production library | `EventBus/CMakeLists.txt` | Build and export the EventBus product target. |
| Examples | `EventBus/examples/CMakeLists.txt` | Build small, manually runnable usage demonstrations. |
| Tests | `EventBus/tests/CMakeLists.txt` | Verify behavioral, lifecycle, concurrency, persistence, security, and integration contracts. |
| Fuzzers | `EventBus/tests/CMakeLists.txt` under the fuzzing option | Exercise parser robustness with supported Clang/libFuzzer instrumentation. |
| Benchmarks | `EventBus/benchmarks/CMakeLists.txt` | Measure selected performance workloads under controlled execution. |

Do not call `enable_testing()` or `add_test()` from the examples directory. Test discovery and registration belong to the EventBus module and its tests directory.

A future example may be referenced by a test, but that does not make the example executable itself a test. Automated behavioral checks require dedicated test targets with deterministic assertions, bounded execution, and explicit CTest registration.

## 11. Example-source contracts preserved by this build file

The CMake file does not implement the following behaviors, but its target structure must allow each example to demonstrate them correctly through the public API.

### 11.1 Basic publish/subscribe

The basic example should remain the smallest complete demonstration of a typed event, a retained subscription handle, publication, and inspection of the synchronous delivery result. It should not require advanced schema, persistence, or distributed configuration merely to demonstrate the basic API.

### 11.2 Scoped subscription

The scoped example should demonstrate that a subscription handle has an ownership lifetime. The callback must not be expected to receive events after the subscription is released. A separate executable keeps this lifecycle concept independently buildable and inspectable.

### 11.3 Asynchronous dispatch

The asynchronous example should distinguish queue admission from callback completion. State shared by the publishing thread and callback must be synchronized. Waits must be bounded, callback dependencies must remain alive until dispatch has completed, and shutdown must follow the documented EventBus lifecycle contract.

A successful `PublishAsync` admission result must not be documented as proof that a subscriber has completed processing the event.

### 11.4 Advanced EventBus usage

The advanced example may demonstrate schema registration and validation, event context, routing, subscription filters, synchronous and asynchronous publication, event-history inspection, and orderly shutdown. It must use public APIs and must not couple the examples build file to the internal details of that scenario.

Detailed behavioral requirements belong in the source-specific guide, not in target registration logic.

## 12. Public API and architectural boundaries

The examples are clients of Level 1 EventBus. Their build integration must preserve these boundaries:

- They consume EventBus through `GPlatform::Events`.
- They do not create a dependency from EventBus back to an example.
- They do not pull in Level 2 project/asset management, Level 5 rendering, Level 6 runtime, or Level 10 Studio targets merely to demonstrate EventBus.
- They do not introduce application-domain concepts into the EventBus library.
- They do not require a running editor, game runtime, external broker, or remote service for local examples.
- They do not imply that local dispatch provides durable, cross-process, or exactly-once delivery guarantees.
- They do not expose internal implementation headers as supported public API.

An asset-oriented event name in the advanced sample is illustrative application data only; it does not transfer ownership of the example or EventBus to the asset-management subsystem.

## 13. Source-tree hygiene and reproducibility

All generated files belong under the binary/build tree or an explicitly managed temporary directory.

The examples build integration must not create generated source files beside example sources, write logs/journals/databases into the repository, modify tracked files while building or running, rely on a developer-specific working directory, depend on undocumented environment variables, or assume a previous build directory contains valid targets from another configuration.

A clean build directory must be sufficient to configure and build the examples when the supported compiler and product dependencies are available.

## 14. Change procedure

When adding, removing, or modifying an example target:

1. Confirm that the example belongs to EventBus and is a public-API consumer.
2. Identify one dedicated C++ source file and one stable executable target name.
3. Add or update exactly one target declaration for that example.
4. Link the executable privately to `GPlatform::Events`.
5. Preserve the C++20, warning, and parent-owned sanitizer policies.
6. Do not add unrelated EventBus implementation sources or dependencies.
7. Keep examples opt-in through `GPLATFORM_EVENTS_BUILD_EXAMPLES`.
8. Do not register the example in CTest or run it as a build side effect.
9. Add or update the source-specific usage guide, including purpose, API semantics, expected outcome, failure behavior, and run instructions.
10. Update this target inventory and the examples directory's navigation documentation where applicable.
11. Configure once with examples disabled and once with examples enabled to verify opt-in isolation.
12. Build the changed target explicitly, then build all example targets to detect cross-target conflicts.
13. Run the executable manually when the environment supports it and record the actual result in the engineering task record.
14. Review the final diff for unintended production-target, global-build-setting, test-profile, or unrelated subsystem changes.

A target is not complete merely because it appears in CMake. Its source must compile against the public API, its behavior must be bounded and understandable, and its documentation must accurately describe the guarantees demonstrated.

## 15. Acceptance criteria

The examples CMake integration is acceptable only when all applicable conditions hold:

- [ ] The examples directory is added only when `GPLATFORM_EVENTS_BUILD_EXAMPLES` is enabled by the parent module.
- [ ] The default EventBus build creates no example executable targets.
- [ ] Exactly the four documented example targets are available when examples are enabled.
- [ ] Each target maps to its intended, existing C++ source file.
- [ ] Every target links privately to `GPlatform::Events`.
- [ ] No target compiles EventBus implementation sources a second time.
- [ ] Every example compiles under the C++20 contract.
- [ ] Warning options remain target-local and follow the owning module's compiler policy.
- [ ] The selected EventBus sanitizer profile is propagated through the parent-owned helper where applicable.
- [ ] Enabling examples does not enable tests, stress tests, fuzzers, or benchmarks.
- [ ] Examples are not registered as CTest tests and are not executed by CMake.
- [ ] Each executable can be built explicitly by its stable target name.
- [ ] Each example remains independently runnable.
- [ ] No unnecessary example-only dependency is added to the production EventBus target.
- [ ] No dependency on higher-level GPlatform systems is introduced.
- [ ] Generated artifacts remain outside the source tree.
- [ ] Documentation target names and source mappings match the CMake declarations.
- [ ] A clean out-of-source build can configure and compile the examples with the supported toolchain.

## 16. Authoritative related files

| Path | Responsibility |
|---|---|
| `CMakeLists.txt` | Repository-wide configuration, platform validation, language baseline, and subsystem inclusion. |
| `Levels/Level_1_Foundation/CMakeLists.txt` | Level 1 Foundation composition and EventBus ownership placement. |
| `Levels/Level_1_Foundation/EventBus/CMakeLists.txt` | EventBus product target, public aliases, production dependencies, options, sanitizer helper, and conditional inclusion of examples/tests/benchmarks. |
| `Levels/Level_1_Foundation/EventBus/examples/CMakeLists.txt` | Four example executable declarations and their target-local build contract. |
| `Levels/Level_1_Foundation/EventBus/examples/BasicPublishSubscribe.cpp` | Basic typed publication and subscription scenario. |
| `Levels/Level_1_Foundation/EventBus/examples/ScopedSubscription.cpp` | Subscription lifetime scenario. |
| `Levels/Level_1_Foundation/EventBus/examples/AsyncDispatch.cpp` | Local asynchronous dispatch scenario. |
| `Levels/Level_1_Foundation/EventBus/examples/AdvancedEventBus.cpp` | Advanced schema, context, routing, publication, and history scenario. |
| `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt` | Independent correctness, integration, concurrency, and fuzz target registration. |
| `Levels/Level_1_Foundation/EventBus/benchmarks/CMakeLists.txt` | Independent performance benchmark registration. |
| `Levels/Level_1_Foundation/EventBus/README.md` | EventBus system responsibilities, public behavior, and architectural contracts. |
| `Levels/Level_1_Foundation/EventBus/CMakeLists.md` | EventBus product-level CMake contract and option policy. |
| `Levels/Level_1_Foundation/EventBus/SECURITY.md` | EventBus security boundary and operational requirements. |
| `Levels/Level_1_Foundation/EventBus/DISTRIBUTED_TRANSPORT.md` | Distributed transport capabilities and limitations. |

The C++ source and public headers define actual API behavior. The parent EventBus CMake file defines the product and option policy. This document defines only how the educational executables are registered and built.

## 17. Documentation maintenance rule

Update this document in the same change whenever an example target is added, removed, renamed, or remapped; whenever its direct build dependencies or target-local compile policy changes; or whenever the parent option or directory-inclusion contract changes.

Keep this document focused on the intended build contract, architectural ownership, isolation rules, and verification procedure. Do not turn it into a line-by-line copy of CMake, a substitute for source-specific guides, or a claim that builds or runtime checks passed when they were not actually performed.
