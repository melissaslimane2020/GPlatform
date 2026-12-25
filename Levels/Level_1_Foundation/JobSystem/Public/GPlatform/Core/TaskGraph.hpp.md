# TaskGraph — Typed Dependency Graph for GPlatform Jobs

## 1. Purpose

`GPlatform::Core::TaskGraph` is the Level 1 Foundation facility for expressing a finite set of independent or dependent units of work as a directed acyclic graph (DAG), then executing that graph through the canonical `GPlatform::Core::JobSystem`.

A task graph answers three related questions:

1. **What work exists?** Each node owns one callable and one typed result channel.
2. **What must happen first?** Directed dependency edges determine when a node becomes eligible to run.
3. **What can run together?** Nodes whose prerequisites have all completed successfully form an execution batch and may be submitted concurrently.

The graph is intended for orchestration of work whose dependency structure is known before execution: asset preparation, staged data processing, parallel analysis, compilation stages, and other foundational workloads. It is not a second worker pool and does not create or own threads. The JobSystem remains the sole execution service.

This document defines the public contract, lifecycle, scheduling semantics, failure model, ownership rules, and expected verification standard for this API. It describes the intended contract of the public header, not an inventory of implementation defects.

## 2. Architectural ownership and boundaries

### 2.1 Owner

- **Architecture level:** Level 1 — Foundation.
- **Owning system:** JobSystem.
- **Public header:** `Public/GPlatform/Core/TaskGraph.hpp`.
- **Namespace:** `GPlatform::Core`.
- **Language baseline:** C++20.
- **Execution backend:** `GPlatform::Core::JobSystem`.

The header is part of the installed public include tree. Consumers include it as:

```cpp
#include <GPlatform/Core/TaskGraph.hpp>
```

The JobSystem target supplies the public include directory and the C++20 requirement. TaskGraph is template-facing and header-defined; consumers should link the canonical JobSystem target rather than compiling a private copy of the graph implementation.

### 2.2 Relationship to neighboring facilities

| Facility | Responsibility | Relationship to TaskGraph |
|---|---|---|
| `JobSystem` | Worker lifecycle, admission, priorities, affinity, execution and futures | The only execution backend used by TaskGraph |
| `TaskHandle<T>` | Typed access to one task's shared result | Returned by `AddTask`; can be captured by dependent callables |
| `JobGroup` | Group submission, cooperative stop requests and group accounting | Separate grouping/lifecycle abstraction; not a graph scheduler |
| `SubmitWithContinuation` | A linear continuation chain | Suitable for a simple sequence; TaskGraph handles branching and joins |
| `RuntimeTaskCoordinator` | Runtime task registration, named dependencies and read/write resource hazards | Separate runtime coordination contract; it is not a replacement for the typed TaskGraph API |

TaskGraph must not create a second JobSystem, own worker threads, or reach upward into editor, renderer, audio-workstation, or application layers. Higher-level systems may use the Level 1 contract; Level 1 must remain independent of those consumers.

Level 6 EngineRuntime also has its own `Engine::Tasks::TaskGraph` abstraction. That is a separately owned Level 6 API with a different namespace and contract. It must not be copied into Level 1, silently substituted for `GPlatform::Core::TaskGraph`, or used to justify reversing the architecture dependency direction.

## 3. Core concepts

### 3.1 Task node

A node represents one callable that takes no arguments and produces either a value of type `T` or `void`.

Each node has:

- a non-empty descriptive name;
- an optional non-negative duration estimate;
- zero or more prerequisite node IDs;
- zero or more dependent node IDs;
- one execution callable;
- one typed result state exposed through its `TaskHandle<T>`.

Names are diagnostic labels, not dependency keys. The graph's handles and edges establish identity. Names should therefore be descriptive and preferably unique within a graph, even though callers should not use a name as a substitute for a handle.

A task callable is invoked at most once by a successful submission path. The graph does not silently retry a failed callable.

### 3.2 Directed dependency

An edge `A -> B` means:

- A must complete successfully before B becomes eligible for submission;
- B must not start while A is pending or running;
- A's result is not implicitly passed to B;
- B may consume A's result by capturing A's `TaskHandle<T>` and reading it after the dependency has completed.

A dependency is an ordering and readiness constraint, not a data-transfer mechanism. Data ownership and synchronization for objects captured by callables remain the caller's responsibility.

### 3.3 Ready set and execution batch

A node is ready when all of its direct prerequisites have completed successfully. At each graph iteration, all currently ready nodes are collected into one batch and submitted to JobSystem. The graph waits for every accepted future in that batch before it releases the next dependent batch.

This creates a clear barrier between dependency generations:

```text
        [Import]
        /      \\
 [Decode A]  [Decode B]
        \\      /
        [Combine]
            |
         [Publish]
```

The two decode tasks can execute concurrently. Combine is not submitted until both decode tasks have succeeded.

## 4. Public API reference

### 4.1 `TaskHandle<T>`

A handle is a small typed reference to the result channel for one graph node.

| Member | Contract |
|---|---|
| Default constructor | Creates an invalid handle |
| `Id() const noexcept` | Returns the node's zero-based ID within its graph |
| `Valid() const noexcept` | Reports whether the associated shared future is valid |
| `Result() const noexcept` | Returns a const reference to the `std::shared_future<T>` |
| `Get() const` for non-`void` T | Retrieves the completed value through the shared future |
| `Get() const` for `void` | Waits for completion and propagates the task exception |

A handle is associated with the graph that created it. Its node ID is local to that graph and is not a process-wide identifier. A handle must not be treated as an index into another graph.

The shared future allows more than one observer to retrieve the same completed result. A result is not ready merely because its handle is valid; callers must only read it after the relevant dependency has completed or use the future's normal waiting facilities. A failed task stores its exception in the future, and reading the result rethrows that exception.

For non-`void` results, the value-returning `Get()` interface returns a value. Types used through that convenience function should support the copy semantics required by `std::shared_future<T>::get()`. Consumers needing reference-based access should use `Result()` and follow the standard shared-future lifetime rules.

### 4.2 `TaskGraphCriticalPath`

The critical-path query returns:

- `taskNames`: the ordered names on the selected longest estimated dependency path;
- `estimatedDuration`: the sum of the path's task estimates.

It is a planning estimate, not a measurement of wall-clock execution time. It excludes queue delay, worker contention, synchronization overhead, I/O variability, and runtime scheduling effects.

### 4.3 `TaskGraphExecutionReport`

A successful execution returns:

| Field | Meaning |
|---|---|
| `completedTasks` | Number of graph nodes whose futures completed successfully |
| `executionBatches` | Number of non-empty ready batches submitted |
| `maximumBatchSize` | Largest number of nodes submitted in one batch |
| `criticalPathEstimate` | Estimated duration of the graph's critical path |

The report is a successful-run summary. If submission or task execution fails, `Execute` propagates an exception rather than returning a success-shaped partial report.

### 4.4 `TaskGraph`

#### Construction and ownership

`TaskGraph` is default-constructible and is neither copyable nor movable. Its identity is stable for its lifetime. The graph owns its node metadata and callable wrappers; it does not own arbitrary objects referenced by callable captures.

#### `AddTask`

Conceptual signature:

```cpp
template<class F>
auto AddTask(
    std::string name,
    F&& callable,
    std::chrono::nanoseconds estimate = std::chrono::nanoseconds::zero());
```

Contract:

1. The callable must be invocable with no arguments.
2. Its invocation result determines the returned `TaskHandle<T>`.
3. A callable returning `void` produces `TaskHandle<void>`.
4. The name must not be empty.
5. The estimate must be non-negative.
6. The new node initially has no dependencies.
7. The graph must still be mutable.

Invalid name or estimate input is rejected with `std::invalid_argument`. Attempting to mutate a graph after it has been consumed by execution is rejected with `std::logic_error`.

#### `AddDependency`

Conceptual signature:

```cpp
template<class Before, class After>
void AddDependency(
    const TaskHandle<Before>& before,
    const TaskHandle<After>& after);
```

The edge makes `after` depend on `before`. Both handles must be valid, belong to this graph, identify existing nodes, and refer to different nodes. Invalid handles and self-dependencies are rejected with `std::invalid_argument`.

Adding an edge that already exists is idempotent: it does not create duplicate adjacency entries. The graph maintains both prerequisite and dependent relationships so execution and topological analysis can traverse the DAG.

The operation should preserve graph consistency if memory allocation fails; callers must not observe a half-added edge.

#### `RemoveDependency`

Conceptual signature:

```cpp
template<class Before, class After>
bool RemoveDependency(
    const TaskHandle<Before>& before,
    const TaskHandle<After>& after);
```

Removes the specified edge and returns `true` when an edge was removed, or `false` when the valid pair had no such edge. Invalid or foreign handles are rejected. Removing an edge is useful when repairing a graph after cycle validation has rejected it.

#### `CriticalPath`

```cpp
TaskGraphCriticalPath CriticalPath() const;
```

Calculates the longest estimated path using a topological traversal. It does not execute tasks or consume the graph. A cyclic graph is rejected with `std::logic_error`. Duration accumulation must saturate at the maximum representable `std::chrono::nanoseconds` value rather than overflow.

#### `Execute`

```cpp
TaskGraphExecutionReport Execute(JobSystem& jobs);
```

Executes the graph through the supplied, already-started JobSystem. The caller must invoke it from a thread external to that JobSystem's worker pool. A worker-thread invocation is rejected with `std::logic_error` before graph execution begins.

Before submitting work, execution validates the dependency topology and prepares its readiness state. Cycles are rejected before any node is submitted, leaving the graph available for repair. An empty graph completes successfully with an empty report and becomes consumed.

The graph becomes single-use when the first node is accepted by JobSystem. After that point, it cannot be edited or executed again, including after a later submission or task failure. This prevents accidental replay of already accepted work.

#### `Size`

```cpp
std::size_t Size() const noexcept;
```

Returns the number of nodes currently stored in the graph.

## 5. Execution lifecycle and scheduling semantics

The lifecycle is:

1. **Build:** add nodes and retain their typed handles.
2. **Connect:** add prerequisite edges.
3. **Inspect:** query size and estimated critical path; validate the graph's acyclic structure.
4. **Execute:** submit ready nodes through JobSystem in topological batches.
5. **Observe:** read typed results from handles and inspect the execution report.
6. **Retire:** allow graph metadata and handles to leave scope after all required result observations are complete.

The scheduling policy is dependency-driven, not a second priority scheduler. TaskGraph submits each node through the ordinary JobSystem submission path, so the JobSystem owns worker selection, queue admission, affinity, and its configured scheduling policy. TaskGraph does not expose per-node priority, affinity, tenant, or deadline settings in this API.

Within one ready batch, nodes are independent according to the graph's declared edges and can be submitted without imposing an ordering among themselves. The graph waits for all successfully submitted members of the batch before making dependents ready. The actual start and completion order within a batch is determined by JobSystem and the platform.

A dependency edge is only as accurate as the graph supplied by the caller. If two tasks access shared mutable data, the caller must add the required ordering edge or provide appropriate synchronization. TaskGraph does not infer data hazards from lambda captures or memory access.

## 6. Failure, rejection, and recovery contract

### 6.1 Invalid graph

A dependency cycle prevents a valid topological ordering. `CriticalPath` and `Execute` reject the cycle with `std::logic_error`. Since validation precedes submission, no task is run as a side effect of cycle detection. The owner may remove an edge and retry validation or execution.

### 6.2 Task exception

If a task callable throws:

- its packaged task stores the exception in its shared future;
- the JobSystem future for the submitted wrapper also reports the exception;
- TaskGraph observes the failed future;
- TaskGraph still waits for all other already-submitted futures in the same batch;
- the first observed task exception is rethrown after the batch has been joined;
- no dependent batch is submitted after the failed batch.

Independent tasks already submitted in the failing batch are not force-cancelled. They are allowed to finish and are joined before the exception leaves `Execute`. This is necessary to avoid returning while accepted work is still using its captures.

### 6.3 Submission failure

JobSystem may reject submission because it is stopped, shutting down, or unable to admit work under its configured queue policy. If a later submission in a ready batch fails after earlier nodes have already been accepted, TaskGraph waits for every accepted future in that batch before propagating the submission exception. It does not launch dependent batches.

A graph that has accepted at least one task is consumed even if a later submission fails. The caller must not attempt to replay it, because some nodes may already have executed.

### 6.4 Result observation

TaskGraph does not convert exceptions into default values or success states. The task's typed shared future preserves the result or exception. Callers should observe results with `Get()` or `Result()` and handle exceptions at the appropriate application boundary.

### 6.5 Cancellation and retries

TaskGraph itself does not define forced cancellation, retry policy, rollback, compensation, or deadline semantics. If a workload needs cooperative cancellation, retries, or transactional recovery, that policy must be designed explicitly around the owning service and its task callables. A failed graph is not automatically replayable.

## 7. Deadlock avoidance and thread restrictions

`Execute` waits for futures submitted to the same JobSystem. Calling it from one of that JobSystem's workers can occupy a worker while waiting for work that requires the pool, particularly when the pool has one worker or is under saturation. The public contract therefore rejects worker-thread execution.

The supported pattern is:

- build the graph on the owning/control thread;
- call `Execute(jobs)` from an external orchestration thread;
- let JobSystem workers execute graph nodes;
- observe the report and results after the batch barriers complete.

Do not call `Execute` recursively from a graph node running on the same JobSystem. Do not replace the guard with an unbounded blocking wait inside workers.

## 8. Result and capture lifetime

A graph owns the callable object and its packaged-task state, but a lambda capture may still contain references, pointers, views, spans, iterators, or handles to externally owned objects. Those referenced objects must remain alive and synchronized until every accepted task that uses them has completed.

Safe patterns include:

- capture immutable values by value;
- capture shared ownership when shared lifetime is genuinely required;
- use references only when the caller can prove the referenced object's lifetime exceeds graph execution;
- make concurrent writes disjoint or protect them with an explicit synchronization contract;
- capture prerequisite handles by value when a dependent task needs a prerequisite's typed result.

Do not destroy the JobSystem while TaskGraph execution is active. The JobSystem must outlive the call to `Execute` and all submitted work it owns. Handles may continue to expose completed shared results after graph storage is no longer needed, but the result type itself must obey its own lifetime rules (for example, a returned reference or view must not outlive its referent).

## 9. Thread-safety contract

A TaskGraph is a mutable builder followed by a single execution. Callers should externally serialize graph construction, dependency edits, critical-path inspection concurrent with mutation, and execution. The graph is not a concurrent mutation container.

After a graph has been built and is no longer being modified, independent read-only inspection may be performed under the caller's normal object-lifetime discipline. Do not mutate a graph while another thread calls `CriticalPath` or `Execute`.

TaskHandle's shared future follows the C++ standard shared-future concurrency contract. Multiple observers may retrieve a completed shared result; this does not make the captured application data or the graph itself thread-safe.

## 10. Critical-path model and observability

A task estimate is an optional duration supplied by the graph author. The critical path is the dependency path with the greatest sum of estimates. It is useful for:

- identifying a long serial chain that limits graph-level parallelism;
- comparing alternative dependency structures;
- spotting an expensive stage that deserves decomposition;
- reporting a stable, deterministic planning estimate alongside execution batch counts.

It must never be presented as measured latency, a scheduling deadline, a worker reservation, or a guarantee of completion time. For meaningful estimates, use a consistent unit and measurement basis across tasks. Zero means that no positive estimate was supplied; it does not mean that the task consumes no real execution time.

The execution report deliberately distinguishes graph shape from actual runtime telemetry. A larger maximum batch indicates more graph-level concurrency was available, not that all tasks ran simultaneously or that the machine had sufficient workers. Actual latency, queue wait, CPU time, and per-task duration require separate instrumentation at the JobSystem or task boundary.

## 11. Recommended usage

### 11.1 Typed fan-out and join

```cpp
#include <GPlatform/Core/JobSystem.hpp>
#include <GPlatform/Core/TaskGraph.hpp>

#include <chrono>
#include <iostream>
#include <stdexcept>

int main()
{
    using namespace std::chrono_literals;
    using GPlatform::Core::JobSystem;
    using GPlatform::Core::TaskGraph;

    JobSystem jobs;
    if (!jobs.Start(4))
        return 1;

    try
    {
        TaskGraph graph;

        auto load = graph.AddTask("load-source", [] {
            return 20;
        }, 2ms);

        auto decodeA = graph.AddTask("decode-a", [] {
            return 10;
        }, 3ms);

        auto decodeB = graph.AddTask("decode-b", [] {
            return 12;
        }, 4ms);

        auto combine = graph.AddTask("combine", [decodeA, decodeB] {
            return decodeA.Get() + decodeB.Get();
        }, 2ms);

        auto publish = graph.AddTask("publish", [load, combine] {
            const int value = load.Get() + combine.Get();
            if (value != 42)
                throw std::runtime_error("unexpected pipeline result");
        }, 1ms);

        graph.AddDependency(load, decodeA);
        graph.AddDependency(load, decodeB);
        graph.AddDependency(decodeA, combine);
        graph.AddDependency(decodeB, combine);
        graph.AddDependency(combine, publish);

        const auto estimate = graph.CriticalPath();
        const auto report = graph.Execute(jobs);

        std::cout << "Critical path estimate (ns): "
                  << estimate.estimatedDuration.count() << '\\n';
        std::cout << "Completed nodes: " << report.completedTasks << '\\n';
        std::cout << "Execution batches: " << report.executionBatches << '\\n';
    }
    catch (...)
    {
        (void)jobs.Shutdown();
        throw;
    }

    return jobs.Shutdown().completed ? 0 : 2;
}
```

The example illustrates the intended separation:

- the graph expresses prerequisites;
- handles expose typed results;
- dependent callables explicitly consume the values they need;
- JobSystem performs the actual scheduling;
- the external caller owns orchestration and observes completion.

### 11.2 Validate before execution

```cpp
TaskGraph graph;
auto first = graph.AddTask("first", [] {});
auto second = graph.AddTask("second", [] {});

graph.AddDependency(first, second);
graph.AddDependency(second, first);

try
{
    (void)graph.CriticalPath(); // Rejects the cycle before any submission.
}
catch (const std::logic_error&)
{
    graph.RemoveDependency(second, first);
}

// The repaired graph can now be inspected and executed.
```

### 11.3 Observe a typed task failure

```cpp
TaskGraph graph;
auto result = graph.AddTask("parse", []() -> int {
    throw std::runtime_error("invalid input");
});

try
{
    (void)graph.Execute(jobs);
}
catch (const std::runtime_error&)
{
    // The graph has joined accepted work. The task handle preserves its
    // own exception as well; do not replay this consumed graph.
}

try
{
    (void)result.Get();
}
catch (const std::runtime_error&)
{
    // Handle the task-specific result failure at the appropriate boundary.
}
```

## 12. Non-goals and explicit limits

The TaskGraph contract should remain focused. The following capabilities belong to other policies or future, explicitly designed APIs and must not be inferred from the existence of a DAG:

- owning or creating worker threads;
- replacing JobSystem queueing, priorities, affinity, tenant fairness, or backpressure;
- implicit dataflow or automatic argument injection between nodes;
- automatic resource-hazard detection from callable captures;
- forced termination of running C++ callables;
- implicit retries, rollback, compensation, or durable workflow persistence;
- hard real-time deadlines or guaranteed completion times;
- automatic measurement of task duration or CPU consumption;
- concurrent mutation of a graph during execution.

Keeping these boundaries explicit prevents TaskGraph from becoming a second scheduler or a hidden runtime framework.

## 13. Verification expectations

The graph's public contract should be verified at three levels.

### 13.1 API and unit coverage

Tests should cover:

- empty graph construction and execution;
- typed value results and `void` results;
- invalid/default handles;
- empty task names and negative estimates;
- valid dependencies, duplicate edges, edge removal, self-edge rejection, and foreign-graph handles;
- independent nodes, chains, fan-out, fan-in, and multiple roots;
- deterministic topological validity and cycle rejection;
- graph repair after cycle rejection;
- critical-path names, duration accumulation, zero estimates, equal estimates, and saturation;
- single-use enforcement after accepted submission;
- typed result observation through both `Get()` and `Result()`.

### 13.2 Integration and failure coverage

Tests should exercise the real JobSystem and prove:

- independent nodes can be in the same ready batch;
- dependents never start before all prerequisites complete;
- typed results are visible to dependent tasks;
- a failed task prevents dependent batches from running;
- all already-submitted peers in a failed batch are joined;
- a later submission rejection does not leave accepted tasks unobserved;
- worker-thread calls to `Execute` are rejected without consuming an untouched graph;
- a graph becomes consumed after work has been accepted;
- JobSystem shutdown and queue backpressure are handled without hidden detached work.

### 13.3 Concurrency, stress, and toolchain coverage

Where supported by the platform and toolchain, include repeated fan-out/fan-in stress, large DAGs, allocation-failure paths, AddressSanitizer, and ThreadSanitizer or an equivalent race detector. Validate the public header as an installed-package consumer would include it, not only from inside the repository build.

Tests must be run and reported with their exact command, environment, and result. The existence of a test source file is not evidence that it was executed. The canonical JobSystem integration suite is the appropriate place to exercise TaskGraph against the real Level 1 JobSystem contract; keep test ownership in Level 1 and register any dedicated test target through the owning JobSystem CMake test configuration.

## 14. Build and consumption

The owning JobSystem CMake target:

- exports the public include directory for build-tree consumers;
- exposes the C++20 compile feature;
- links the platform thread library;
- installs the complete `Public/GPlatform/` header tree into the configured include directory.

A consumer should link the exported JobSystem target and include the public header. It should not add a private source copy of TaskGraph or create a parallel task executor.

Because TaskGraph is a public header, changes to its templates, constraints, result semantics, or exposed report structures are API changes. Review downstream consumers and package-consumer compilation whenever that public contract changes.

## 15. Design invariants

The following invariants are the acceptance standard for the TaskGraph abstraction:

1. Every node has one stable identity within its owning graph.
2. Every dependency edge points between valid nodes in the same graph.
3. The graph's adjacency representation remains symmetric and consistent.
4. A graph is validated as acyclic before any task is submitted.
5. A node is submitted only after all of its prerequisites have succeeded.
6. Nodes in one ready batch are not ordered by an invented dependency.
7. Every accepted future is observed before `Execute` returns or throws.
8. A task failure prevents all downstream batches from being submitted.
9. A consumed graph cannot be mutated or replayed.
10. TaskGraph never owns or shuts down the supplied JobSystem.
11. Captured object lifetime remains the responsibility of the caller.
12. Critical-path values are explicitly estimates and cannot be mistaken for measurements.
13. Worker-thread execution is rejected to avoid blocking the pool on its own work.
14. Runtime resource hazards remain owned by the appropriate runtime coordination contract.
15. Public headers, installation, tests, and documentation describe the same API.

## 16. Related source and contract references

- Public API: `Levels/Level_1_Foundation/JobSystem/Public/GPlatform/Core/TaskGraph.hpp`
- Job execution service: `Levels/Level_1_Foundation/JobSystem/Public/GPlatform/Core/JobSystem.hpp`
- Job types and scheduling metadata: `Levels/Level_1_Foundation/JobSystem/Public/GPlatform/Core/JobTypes.hpp`
- Linear continuations: `Levels/Level_1_Foundation/JobSystem/Public/GPlatform/Core/JobContinuation.hpp`
- Group lifecycle: `Levels/Level_1_Foundation/JobSystem/Public/GPlatform/Core/JobGroup.hpp`
- Runtime task/resource coordination: `Levels/Level_1_Foundation/JobSystem/Public/GPlatform/Core/RuntimeTaskCoordinator.hpp` and `Source/RuntimeTaskCoordinator.cpp`
- JobSystem integration coverage: `Levels/Level_1_Foundation/JobSystem/Tests/Integration/JobSystemTests.cpp`
- Owning build and installation rules: `Levels/Level_1_Foundation/JobSystem/CMakeLists.txt` and `CMakeTests/CMakeLists.txt`
- Ownership rules: `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` and `Levels/TEST_OWNERSHIP.md`

---

**Summary:** TaskGraph is the typed, single-use DAG orchestration layer of Level 1 JobSystem. It expresses dependencies and typed result access, validates graph structure, submits ready batches to the canonical JobSystem, joins accepted work, propagates failures, and provides a clearly labelled critical-path estimate. It does not become a second scheduler, infer resource hazards, or take ownership of the caller's data or worker lifecycle.
