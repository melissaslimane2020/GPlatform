# CycleAnalyzer — Strongly Connected Components, Cycle Witnesses, and Dependency Impact

> **Document type:** Normative component contract and engineering specification  
> **Owning system:** GPlatform / Level 1 — Foundation / DependencyGraph  
> **Public header:** `Subsystems/include/GPlatform/DependencyGraph/CycleAnalyzer.hpp`  
> **Namespace:** `GPlatform::DependencyGraph`  
> **Language baseline:** C++20  
> **Related tests:** `Subsystems/tests/CycleAnalyzerTests.cpp`, `GraphAnalysisTests.cpp`, `AnalysisLimitsTests.cpp`

---

## 1. Purpose

`CycleAnalyzer` is the graph-analysis component responsible for finding directed dependency cycles, grouping mutually reachable nodes into strongly connected components (SCCs), producing concrete cycle witnesses, classifying the execution-order implications of those witnesses, and identifying nodes outside a cyclic component that depend transitively on it.

It is not a graph store, transaction manager, dependency resolver, scheduler, build executor, or repair engine. It consumes a stable graph view and returns evidence. It must never mutate the graph, silently remove an edge, rewrite a dependency, choose a provider, or execute a subsystem to make a cycle disappear.

The component exists to answer these questions precisely:

1. Which selected directed relationships participate in cyclic regions?
2. Which nodes belong to each maximal strongly connected component?
3. What concrete ordered sequence of nodes and edges proves that a component is cyclic?
4. Which edge types occur on that witness, and does that witness prevent a valid execution order?
5. Which external nodes depend on the cyclic component and may therefore be blocked or affected?
6. Which graph snapshot, context, and relationship-selection policy produced the result?

The output is diagnostic evidence for higher-level policy and planning components. A caller decides whether a reported cycle is an error, warning, accepted reference relationship, or a condition requiring user intervention.

## 2. Ownership and architectural boundaries

The canonical implementation and public contract belong to Level 1:

`Levels/Level_1_Foundation/DependencyGraph/Subsystems/include/GPlatform/DependencyGraph/`

The component is part of the standalone DependencyGraph core. It must not depend on the Subsystems lifecycle registry, editor UI, project UI, renderer, player, cooker, scene manager, or any Level 2+ implementation.

The dependency direction is:

```text
Graph / Snapshot / Transaction contracts
                 |
                 v
       GraphAnalyzer (SCC primitives)
                 |
                 v
          CycleAnalyzer
                 |
       +---------+----------+
       |         |          |
       v         v          v
  diagnostics  planning   explanation /
  and audit    consumers   reporting
```

The graph model owns node and edge identity, edge semantics, context, provenance, validation, transactions, and immutable snapshots. `GraphAnalyzer` owns reusable graph algorithms, including strongly connected components. `CycleAnalyzer` composes those primitives into cycle-specific evidence and impact reports.

The dependency graph is a directed graph. In the current graph convention, an edge `from -> to` expresses a relationship declared by the source node toward its target (commonly, a dependent/requester pointing to a prerequisite). Consumers must use the edge type's documented semantics rather than infer scheduling meaning from direction alone. A topological execution order is the responsibility of the ordering/planning API, not of CycleAnalyzer.

## 3. Inputs and snapshot consistency

### 3.1 Immutable snapshot input

The primary analysis input is a `Snapshot`. Analysis must observe one coherent graph revision for its entire duration. It must not combine node data from one revision with edge indexes from another, nor retain pointers or references beyond the lifetime of the supplied snapshot.

A snapshot supplies:

- stable node identifiers and node records;
- stable edge identifiers, endpoints, types, reasons, metadata, and provenance;
- incoming and outgoing adjacency access;
- the graph context in which the snapshot was validated;
- snapshot identity and revision information.

The snapshot is read-only from the analyzer's perspective. The analyzer may allocate temporary adjacency, traversal, and result storage, but it must not modify the snapshot or its indexes.

### 3.2 Transaction input

A transaction overload is useful for validation before publication. It must:

- reject a closed or otherwise invalid transaction;
- analyze the transaction's complete draft state, not a mixture of draft and committed records;
- preserve the transaction's draft context and relationship types;
- use a clearly defined draft identity/revision in diagnostics;
- never commit, roll back, or otherwise change transaction state.

The transaction overload should be understood as analysis of a candidate graph, not proof that the candidate has been committed.

### 3.3 Snapshot identity in results

Every diagnostic should be traceable to the exact input snapshot (or candidate transaction revision). The context alone is not a sufficient identity: two snapshots may share the same project/platform context while containing different nodes or edges.

The durable diagnostic contract should therefore carry, directly or through an enclosing analysis report:

- snapshot ID;
- snapshot revision;
- context identity or context payload;
- selected edge-type set / analysis policy identity;
- analyzer or diagnostic schema version.

A consumer must not merge diagnostics from different snapshot revisions as if they described one graph state.

## 4. Relationship selection and cycle semantics

### 4.1 Edge-type filter

Cycle analysis is performed over an explicit set of edge types.

- A non-empty set means that only edges whose type belongs to that set participate.
- An empty set means all edge types participate.
- The default execution-order-oriented set is the set of relationship types that impose precedence in the graph model: `Requires`, `OptionalRequires`, `BuildsOn`, `LoadsAfter`, and `InitializesAfter`.

The selected set is part of the meaning of the result. A cycle found using all relationship types is not interchangeable with a cycle found using only ordering relationships.

Callers should pass an explicit set when the business question is specific. For example, a reference-integrity audit may intentionally include `References`, while an initialization planner should select only relationship types that actually constrain initialization order.

### 4.2 What constitutes a cycle

A directed component is cyclic if:

- it contains more than one node; or
- it contains exactly one node with a selected self-loop.

A strongly connected component with multiple nodes is cyclic because each member is reachable from every other member through selected directed edges. A singleton without a selected self-loop is not a cycle and must not produce a cycle diagnostic.

Parallel edges and multiple edge types between the same pair of nodes must retain their individual edge identities. A cycle witness must identify the exact edge IDs used, not merely the sequence of endpoint nodes.

### 4.3 Relationship semantics are not interchangeable

The analyzer must not treat every edge type as an execution-order constraint. For example, a `References` relationship may form a graph cycle without requiring one object to be built, loaded, or initialized before another.

The classification must be derived from the selected relationship semantics and the exact witness edges. In particular:

- **Execution-order blocking witness:** every edge in the reported directed cycle imposes an ordering constraint according to the graph model's canonical ordering predicate.
- **Non-ordering witness:** none of the witness edges imposes execution order.
- **Mixed witness:** the witness contains both ordering and non-ordering relationships.

A mixed or non-ordering witness must not automatically be described as an execution-order deadlock.

A diagnostic that reports one representative witness for an SCC must state that its classification applies to that witness. It must not imply that every possible cycle in the entire SCC has the same classification. If a future API needs a component-wide answer such as “contains at least one ordering-only cycle,” it must calculate that answer over the ordering-edge subgraph separately and expose it as a distinct fact.

## 5. Strongly connected components

The analyzer uses `GraphAnalyzer::StronglyConnectedComponents(snapshot, edgeTypes)` as the canonical SCC primitive. The graph-analysis layer is responsible for the SCC partition; CycleAnalyzer is responsible for interpreting cyclic components and creating cycle-specific evidence.

The SCC result must satisfy these invariants:

1. Every input node appears in exactly one component.
2. No component contains a node absent from the input snapshot.
3. Every pair of nodes in a component is mutually reachable using only selected edge types.
4. No component can be enlarged while preserving mutual reachability.
5. Components are disjoint.
6. Results are deterministic for the same snapshot and edge-type filter.
7. The component members are returned in a stable order, and the component list itself has a stable order.

The SCC partition is a structural result. It is not itself a list of all elementary cycles. A component can contain many overlapping cycles, potentially an exponential number of simple cycles. The API should normally return a bounded, concrete witness per cyclic component rather than enumerate every possible cycle.

## 6. Cycle witness contract

For each cyclic SCC, the analyzer produces a witness consisting of:

- `component_nodes`: all nodes in the SCC, in deterministic order;
- `cycle_nodes`: the ordered closed walk proving one directed cycle;
- `cycle_edges`: the ordered edge IDs connecting consecutive witness nodes;
- `cycle_edge_types`: the type of each corresponding witness edge;
- classification and execution-order impact for that witness.

The witness must obey all of the following:

1. `cycle_nodes` is non-empty for a cyclic diagnostic.
2. The first and last node IDs are equal.
3. The number of witness edges equals the number of transitions in the closed node sequence.
4. For every index `i`, the edge at `cycle_edges[i]` exists in the analyzed snapshot and connects `cycle_nodes[i]` to `cycle_nodes[i + 1]`.
5. Every witness edge belongs to the selected edge-type set, unless the set is empty (all types).
6. Every witness node belongs to `component_nodes`.
7. Every witness edge is internal to that SCC.
8. Edge IDs are preserved exactly; parallel relationships must not be collapsed.
9. The witness must be deterministic for identical input and policy.
10. The witness must be independently verifiable by a consumer using the source snapshot.

The witness is evidence, not a repair suggestion. It must not be shortened by omitting an edge, reordered for presentation without preserving the corresponding edge order, or reconstructed from node IDs alone.

### 6.1 Representative witness versus exhaustive enumeration

One witness proves that an SCC is cyclic. It does not enumerate all cycles in the SCC. This distinction must be explicit in API documentation and diagnostics. A caller requiring all elementary cycles needs a separately designed, explicitly bounded enumeration API; it must not assume that `cycle_nodes` or `cycle_edges` contains every cyclic path.

### 6.2 Self-loop witness

A self-loop witness is represented by a node repeated as the first and last element and exactly one edge ID connecting that node to itself.

## 7. Affected-node analysis

A cycle may block more than the nodes inside its SCC. Nodes outside the component may depend on one or more members of the cyclic component.

The analyzer should calculate the transitive predecessor/consumer closure using only the same selected edge-type set:

1. Seed the traversal with every node in the cyclic component.
2. Follow incoming selected edges from each visited node.
3. Add each predecessor that is outside the component.
4. Continue until no new predecessor is found.
5. Return a deterministic, duplicate-free collection.

The affected-node result must exclude the component members themselves. It describes external nodes connected to the component through the selected incoming dependency relationships; it does not prove that every such node is unable to run under every possible policy.

The report should distinguish:

- **cycle members:** nodes in the SCC;
- **direct external dependents:** nodes with a selected incoming edge into any cycle member;
- **transitively affected dependents:** external predecessors reachable by repeatedly following incoming selected edges.

If the public data structure exposes only one `affected_nodes` list, its documentation must define it as the transitive external predecessor closure. The analyzer must not silently mix unrelated edge types into this traversal.

For high-value diagnostics, include evidence paths or at least the edge IDs that connect affected nodes to the cyclic component. A bare list of affected node IDs is less actionable and must not be mistaken for a complete explanation.

## 8. Diagnostic model and error behavior

A successful analysis returns zero or more cycle diagnostics. An acyclic graph is a successful analysis with an empty diagnostic collection; it is not an analysis failure.

An analysis failure is reserved for conditions that prevent a trustworthy result, including:

- invalid or closed transaction input;
- inconsistent or unusable graph state;
- inability to produce a witness for an SCC that the SCC algorithm identified as cyclic;
- cancellation;
- deadline expiration;
- configured resource limits being exceeded;
- invalid analysis options or unsupported policy.

Failures must use the graph's `Result<T>` / `Error` contract and a stable error code. They must not return a partial result as if it were complete. If partial diagnostics are ever supported, the result must explicitly identify itself as partial and state which limits stopped the analysis.

Each cycle diagnostic should be machine-readable and actionable. It should preserve:

- stable diagnostic code and ID;
- severity or policy disposition (when assigned by the caller);
- snapshot ID and revision;
- graph context;
- SCC member node IDs;
- witness node IDs and edge IDs;
- witness edge types;
- classification and whether the witness blocks execution ordering;
- affected external node IDs;
- source/provenance references where available;
- a concise human-readable explanation;
- recommended next investigative action, without automatically editing the graph.

Diagnostic identity should be stable for the same snapshot, policy, cycle evidence, and diagnostic schema. It must not depend on memory addresses, hash-map iteration order, thread scheduling, or display labels.

## 9. Determinism and reproducibility

For identical immutable snapshot content and identical analysis policy, the analyzer must produce identical:

- SCC membership and component ordering;
- selected witness node sequence;
- selected witness edge sequence;
- edge-type sequence;
- classification;
- affected-node ordering;
- diagnostic identity and stable codes.

Determinism requires stable traversal roots, stable adjacency ordering, and explicit tie-breaking. It must not rely on incidental container iteration or pointer ordering.

A stable witness-selection policy should be documented. A practical policy is lexicographic node-ID root order followed by lexicographic edge-ID traversal order. Changing that policy is a behavior change and should be versioned or covered by compatibility tests.

The graph's provenance and context must remain attached to the result. The analyzer must not claim reproducibility if the snapshot identity, edge selection policy, or graph schema version is unknown.

## 10. Complexity and scalability

Let:

- `V` be the number of nodes in the snapshot;
- `E` be the number of edges in the snapshot;
- `Vc` and `Ec` be the nodes and edges in one cyclic component;
- `Va` and `Ea` be the nodes and edges visited during affected-node traversal.

The SCC computation should remain linear in the selected graph size: `O(V + E)`. Extracting one witness per component and computing the external predecessor closure should also be linear in the visited subgraph, excluding deterministic adjacency sorting. If adjacency lists are sorted for deterministic traversal, document the additional sorting cost as the sum of `O(d log d)` over node degrees.

Temporary storage should be linear in the graph size. The implementation should prefer iterative DFS/SCC traversal or otherwise establish a safe recursion-depth policy so a deeply chained, adversarial graph cannot exhaust the native call stack.

The mature analysis contract should support bounded execution:

- maximum visited nodes/edges;
- maximum diagnostics/components;
- maximum witness length or traversal depth where applicable;
- deadline/timeout;
- cooperative cancellation;
- explicit resource-limit failure.

The options must be checked during long traversals, not only before starting. Exceeding a limit must never silently truncate a witness or return an apparently complete report.

The current public analysis entry points take a snapshot (or transaction) and an edge-type set. Any future overload accepting `AnalysisOptions` must be added consistently with the graph analyzer's existing options contract and covered by tests. Documentation must not imply that an overload exists until it is present in the public header and linked consumers can compile against it.

## 11. Complexity-safe implementation requirements

The implementation should:

- avoid recursive traversal proportional to untrusted graph depth;
- avoid copying complete node/edge records when IDs and snapshot lookups are sufficient;
- retain exact edge identity throughout traversal;
- avoid repeated linear searches through a path when an indexed position can be maintained safely;
- avoid holding graph-store or transaction locks during expensive analysis;
- keep all mutable traversal state local to one call;
- avoid static mutable caches and hidden process-wide state;
- validate assumptions at API boundaries;
- return explicit errors rather than dereference missing nodes or edges;
- preserve deterministic order without depending on pointer addresses.

If a cache is introduced in the future, it must be keyed by immutable snapshot identity/revision and the complete edge-type/policy identity. Cache invalidation must not allow a result from one snapshot to be returned for another.

## 12. Thread-safety and lifetime

CycleAnalyzer should be stateless: independent calls over immutable snapshots may execute concurrently.

The analyzer must not:

- mutate shared graph state;
- keep references to a transaction after the call returns;
- retain pointers into a snapshot beyond the call;
- expose references to temporary traversal buffers;
- call arbitrary user callbacks while internal locks are held.

The caller must keep the snapshot or transaction alive for the duration of the call. Returned diagnostics own their strings and collections and remain valid independently of the input snapshot, although verifying their evidence requires access to the corresponding snapshot revision.

No internal lock should be required for ordinary analysis if all input data is immutable and the analyzer owns its temporary state.

## 13. Public API expectations

The public API belongs in `GPlatform::DependencyGraph` and should remain small and value-oriented.

The current header exposes the following conceptual entry points:

```cpp
Result<std::vector<CycleDiagnostic>> CycleAnalyzer::Analyze(
    const Transaction& transaction,
    const std::set<EdgeType>& types = /* execution-order edge types */);

Result<std::vector<CycleDiagnostic>> CycleAnalyzer::Analyze(
    const Snapshot& snapshot,
    const std::set<EdgeType>& types = /* execution-order edge types */);
```

The default edge set must be documented centrally and kept aligned with the graph model's canonical ordering predicate. Do not duplicate subtly different edge-type lists across schedulers, resolvers, validators, and cycle analysis.

The result should remain a value type. Callers should not need to understand the internal SCC traversal frames, color maps, adjacency construction, or witness-search implementation.

Any API extension should preserve:
- source compatibility where practical;
- explicit policy selection;
- stable result semantics;
- clear failure propagation;
- no hidden graph mutation.

## 14. Integration with the rest of DependencyGraph

### 14.1 Graph and Snapshot

`Graph.hpp` owns the node, edge, context, transaction, snapshot, error, and result contracts. CycleAnalyzer consumes those contracts; it does not redefine them.

### 14.2 GraphAnalyzer

`GraphAnalyzer::StronglyConnectedComponents` is the canonical SCC implementation. CycleAnalyzer must not introduce a second, subtly different SCC algorithm. Its local traversal is only for extracting a concrete witness from an already identified cyclic component.

### 14.3 AnalysisOptions and CancellationToken

Bounded traversal and cancellation semantics should be consistent with other graph analyses. If cycle analysis accepts options, the same meaning of timeout, maximum visits, cancellation, and resource-limit errors must be used. Cancellation must be cooperative and must not mutate the input.

### 14.4 DependencyResolver

The resolver determines whether a compatible set of dependencies can be selected. CycleAnalyzer reports directed cycles under a selected relationship policy. A resolver may use cycle analysis as evidence or a validation stage, but the two components must not be conflated: a cycle in a reference-only subgraph does not automatically mean that a dependency solution is impossible.

### 14.5 IncrementalAnalyzer

An incremental update can invalidate previous cycle diagnostics when nodes, edges, edge types, or context change. A cached cycle report is reusable only when the snapshot identity and complete analysis policy match. Context changes require re-evaluation of context-dependent relationships and policies.

### 14.6 Diagnostic, Explanation, GraphAudit, and reporting

Cycle diagnostics should integrate with the shared diagnostic and explanation model. Stable IDs, evidence IDs, related node/edge IDs, source provenance, context, and recommended actions should be preserved when reports are converted to audit records, UI models, logs, or machine-readable exports.

Presentation layers may format the result but must not recompute graph semantics or invent missing evidence.

### 14.7 Subsystems lifecycle graph

The generic DependencyGraph and the Subsystems lifecycle dependency model have separate ownership and public contracts. Similar concepts do not authorize a duplicate implementation or a dependency from the generic graph engine into the lifecycle registry. Any bridge must be an explicit adapter owned by the appropriate integration boundary.

## 15. Security and robustness

Graph data may originate from project files, plugins, imported assets, build metadata, or other external systems. Cycle analysis must therefore treat graph size, identifiers, relationship density, and provenance as untrusted input.

Required safeguards include:

- bounded traversal and memory use;
- no execution of node code, plugin code, scripts, or external commands;
- no file or network access during analysis;
- no implicit trust escalation based on a node's presence in a cycle;
- safe handling of missing or revoked provenance;
- stable error reporting without dumping secrets or unrestricted metadata;
- resistance to extremely deep graphs, dense SCCs, self-loops, parallel edges, and large numbers of disconnected components;
- no partial success presented as complete success after cancellation or resource exhaustion.

Cycle analysis is a structural operation. It must not grant permission to load, initialize, build, install, or execute any node.

## 16. Required test strategy

The test suite must verify observable contracts, not merely that the analyzer returns a non-empty vector.

### 16.1 Unit tests

At minimum:

1. Empty graph returns success with no diagnostics.
2. A single isolated node is not cyclic.
3. A directed acyclic chain is not cyclic.
4. A two-node cycle returns one cyclic SCC and a valid closed witness.
5. A longer cycle returns a valid ordered witness.
6. A self-loop is detected.
7. Multiple disconnected cycles produce separate diagnostics.
8. Multiple cycles sharing nodes are grouped into the correct SCC.
9. A strongly connected component with multiple possible witnesses returns one deterministic representative witness.
10. Parallel edges preserve the selected edge ID.
11. A cycle is ignored when its edge type is excluded.
12. An empty edge-type filter includes all edge types.
13. A reference-only cycle is classified as non-ordering when its witness contains no ordering edges.
14. An ordering-only cycle is classified as execution-order blocking.
15. A mixed witness is classified as mixed and is not mislabeled as ordering-only.
16. Acyclic singleton SCCs do not generate diagnostics.
17. The context and snapshot identity are preserved.
18. The transaction overload rejects a closed transaction and analyzes the complete open draft without committing it.
19. Missing witness evidence is surfaced as an explicit analysis failure.
20. Repeated runs over the same snapshot return byte-for-byte equivalent ordered result fields.

### 16.2 Affected-node tests

Test:

- one direct external dependent;
- a multi-hop chain of external dependents;
- multiple incoming paths that converge on the same external node;
- external nodes connected only through excluded edge types;
- cycles feeding other cycles;
- no external dependents;
- no duplicate affected IDs;
- deterministic output order;
- correct exclusion of SCC members from the external affected set.

### 16.3 Property and differential tests

Generate many small directed graphs and compare the SCC partition with an independent reference implementation. For every returned witness, independently verify each edge endpoint, selected edge type, closed-path property, and SCC membership.

For every node, verify it appears in exactly one SCC. For every reported affected node, independently verify a selected-edge path from that node into a component member.

Randomize insertion order while keeping graph content and policy identical; the ordered diagnostics must remain stable.

### 16.4 Limits, cancellation, and failure recovery

When bounded analysis is implemented, test:

- cancellation before analysis starts;
- cancellation during SCC traversal;
- cancellation during witness extraction;
- cancellation during affected-node traversal;
- expired deadline;
- zero/invalid limits;
- node-visit and edge-scan exhaustion;
- dense and deep graphs;
- failure without partial-success ambiguity;
- safe reuse of the same analyzer after a failed or cancelled call.

### 16.5 Concurrency and stress

Run concurrent analyses against the same immutable snapshot and against different snapshots. Verify no cross-call state leakage, data races, nondeterministic result corruption, or lifetime errors.

Stress scenarios should include large sparse graphs, dense SCCs, long chains, many isolated nodes, many small SCCs, high fan-in/fan-out, self-loop-heavy graphs, and parallel edges. Record graph size, selected edge count, duration, peak memory, compiler, build mode, and machine environment.

### 16.6 Integration and packaging

Verify:

- the public header compiles when included on its own;
- the umbrella `DependencyGraph.hpp` exposes the public API;
- the owning CMake target registers all required sources and tests;
- installed headers include CycleAnalyzer and its direct dependencies;
- an external installed-package consumer can compile and link;
- the generic graph target does not acquire an unintended dependency on the Subsystems lifecycle library.

A test file existing in the repository is not evidence that it was built or executed. Report compilation, test execution, stress, sanitizer, and package-consumer results separately.

## 17. Acceptance criteria

CycleAnalyzer is acceptable as a dependable foundation component only when all of the following are true:

- [ ] It analyzes one immutable, coherent snapshot or one valid transaction draft.
- [ ] It uses the canonical SCC implementation.
- [ ] It detects multi-node SCC cycles and singleton self-loops correctly.
- [ ] Every diagnostic contains a verifiable, ordered node-and-edge witness.
- [ ] Relationship filtering is exact and empty-filter semantics are explicit.
- [ ] Ordering classification follows canonical edge semantics and does not overgeneralize from one witness to an entire mixed SCC.
- [ ] Affected external dependents are computed with the same edge filter and clearly defined direction.
- [ ] Results are deterministic for identical snapshot and policy.
- [ ] Errors, cancellation, timeouts, and resource limits are explicit and never masquerade as complete success.
- [ ] The analyzer is stateless and safe for concurrent calls on immutable inputs.
- [ ] Diagnostics preserve snapshot identity, context, and provenance evidence.
- [ ] Unit, property, differential, integration, concurrency, stress, failure, and package-consumer tests cover the promised contracts.
- [ ] CMake, installation, public-header isolation, and umbrella-header exposure are correct.
- [ ] No UI, scheduler, resolver, lifecycle, or domain ownership has leaked into the component.
- [ ] Documentation distinguishes implemented behavior from future requirements and from tests that have merely been authored.

## 18. Non-goals

CycleAnalyzer must not:

- enumerate every elementary cycle by default;
- decide whether a project-level policy permits a particular reference cycle;
- select dependency providers or resolve version ranges;
- produce or execute a complete build/startup/shutdown plan;
- repair the graph automatically;
- remove, downgrade, or rewrite edges;
- load plugins or inspect external files;
- own graph persistence or snapshot history;
- replace GraphAnalyzer's generic SCC algorithm;
- replace the Subsystems lifecycle dependency graph;
- infer that every node in an SCC is necessarily impossible to execute in every operating context.

## 19. Operational guidance for callers

A typical caller should:

1. obtain the exact immutable snapshot it intends to validate;
2. select edge types matching the question being asked;
3. invoke CycleAnalyzer;
4. treat a successful empty result as “no cycles under this selected relationship policy”;
5. treat each diagnostic as evidence tied to that snapshot;
6. present the witness and affected dependents to the responsible policy/UI layer;
7. ask the owning domain to correct its source relationships;
8. re-ingest and re-analyze a new snapshot after a correction.

Do not reuse a report after the graph changes. Do not claim that a graph is globally acyclic when only a restricted edge-type subset was analyzed.

## 20. Documentation and implementation discipline

This file defines the intended engineering contract for CycleAnalyzer. It is not a claim that every listed future safeguard, option, diagnostic field, test category, or integration is already implemented or has been executed.

The public header, implementation, tests, CMake registration, installed package, and this contract must evolve together. When implementation behavior changes, update the tests and this document in the same change. When a requirement is not implemented, keep it visible as an acceptance gap rather than describing it as a completed capability.

The source of truth for graph-wide product requirements remains the owning DependencyGraph architecture documentation. This file narrows those requirements to the cycle-analysis boundary and must not redefine graph ownership, edge semantics, transaction guarantees, or diagnostic identity independently.
