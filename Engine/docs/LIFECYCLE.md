# Lifecycle
EngineRuntime states: Created -> Initializing -> Initialized -> Running -> Stopping -> Stopped. Initialization failure transitions to Failed after rolling back successfully initialized subsystems and stopping the worker pool. Subsystem registration is accepted only in Created. Shutdown is idempotent for Created and Stopped.


# Advanced lifecycle orchestration

EngineRuntime validates the complete subsystem dependency graph before creating runtime workers or starting event dispatch. Every dependency must name a registered subsystem; self-dependencies, duplicate edges, unknown nodes, and cycles are rejected while the runtime remains Created.

The graph is topologically sorted with registration-index tie breaking. Initialization and each tick follow that stable order. Shutdown and initialization rollback follow the exact reverse order. This makes provider-before-consumer initialization/update and consumer-before-provider cleanup explicit and reproducible.

If a subsystem initialize() returns failure or throws, its shutdown() compensation hook is invoked first, followed by reverse-order cleanup of previously initialized subsystems. The subsystem contract therefore requires shutdown() to tolerate partially completed initialization. Successfully initialized systems are tracked by actual execution index rather than registration index.

The original add_subsystem(subsystem) API remains and means no dependencies. The overload add_subsystem(subsystem, dependencies) permits forward references; the full graph is checked at initialize().

Limits: orchestration is synchronous and single-runtime-thread controlled. It does not parallelize independent initialization, provide asynchronous start/stop phases, enforce timeouts against blocked subsystem code, or recover from process termination, native memory corruption, or an uncooperative shutdown(). The runtime mutex protects snapshot/tick interaction, not arbitrary concurrent calls to initialize/start/shutdown. Dependency edges describe ordering only; they do not inject service references or authorize subsystem access.
