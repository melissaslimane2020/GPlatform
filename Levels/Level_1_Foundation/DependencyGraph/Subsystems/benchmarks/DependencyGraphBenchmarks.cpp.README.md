# DependencyGraphBenchmarks.cpp — Engineering and Benchmarking Specification

> **Document type:** Normative engineering specification  
> **Target source:** `benchmarks/DependencyGraphBenchmarks.cpp`  
> **Component:** GPlatform DependencyGraph Core  
> **Language baseline:** C++20  
> **Build integration:** `GPLATFORM_DEPENDENCY_GRAPH_BUILD_BENCHMARKS`  
> **Status semantics:** This document defines the required benchmark design and acceptance standard. It does not certify that every workload, metric, validation, or reporting capability described here is already implemented.

---

## 1. Purpose and responsibility

`DependencyGraphBenchmarks.cpp` is the executable performance-measurement entry point for the DependencyGraph Core. Its responsibility is to measure the cost, scaling behavior, resource footprint, and concurrency characteristics of representative graph operations under controlled, reproducible workloads.

It is an engineering instrument, not a unit-test substitute, a correctness proof, a production profiler, or a source of universal latency guarantees.

The benchmark must answer measurable questions:

- How does graph construction and transaction commit cost change as node and edge counts grow?
- What is the cost of indexed incoming/outgoing adjacency lookup at different node degrees?
- How do ancestor, descendant, path, cycle, topological-order, and other supported analysis operations scale with graph shape?
- How do sparse, dense, deep, wide, disconnected, and highly connected graphs behave differently?
- What is the additional cost of concurrent readers, and how does it change with worker count?
- How much memory is attributable to graph payloads, indexes, snapshots, and benchmark-owned data?
- Does a code revision improve or regress a workload when compared under the same compiler, machine, build mode, and dataset?
- Are measured results stable enough to support an engineering decision?

A benchmark result is meaningful only when its workload, measurement boundary, environment, correctness checks, and statistical treatment are known.

## 2. Architectural position

The benchmark belongs to the DependencyGraph Core subsystem:

```text
Levels/
└── Level_1_Foundation/
    └── DependencyGraph/
        └── Subsystems/
            └── benchmarks/
                ├── DependencyGraphBenchmarks.cpp
                └── DependencyGraphBenchmarks.cpp.README.md
```

The executable must use the public DependencyGraph API and the same production implementation that consumers link against. It must not copy graph algorithms into the benchmark merely to obtain faster or easier measurements.

The benchmark target is optional and must remain separate from:

- the production DependencyGraph Core library;
- the Subsystems lifecycle library;
- normal unit and integration test executables;
- application startup and runtime paths;
- installed consumer interfaces, unless a separate packaging decision explicitly requires benchmark distribution.

The benchmark must not add a mandatory dependency to the production library. It may depend on the Core target, the C++ standard library, and the thread library required by the measured workload.

## 3. Measurement principles

### 3.1 Measure production behavior

All measured operations must call the real implementation. Do not substitute mock graph containers, simplified adjacency structures, hand-written traversal algorithms, or precomputed answers for the operation under measurement.

Synthetic graph generation is allowed and expected, but generation must be outside the timed region unless graph construction itself is the subject of the measurement.

### 3.2 Separate setup, execution, and verification

Every benchmark case must define three distinct phases:

1. **Setup:** construct deterministic input data, initialize stores, prepare query identifiers, and allocate worker state.
2. **Measurement:** execute only the operation or explicitly named group of operations being measured.
3. **Verification:** validate operation results, counts, invariants, and checksums outside the timed region whenever possible.

If setup or verification is intentionally included in a measurement, the output must say so. A reported number must never ambiguously combine graph generation, transaction commit, query execution, output formatting, and cleanup.

### 3.3 Use a monotonic clock

Use `std::chrono::steady_clock` for elapsed-time measurements. Wall-clock time is unsuitable for duration measurement because system clock corrections can move it.

Use a sufficiently precise duration representation internally. Do not assume that microseconds are sufficiently granular for every small operation. Report a unit explicitly and preserve adequate precision.

### 3.4 Avoid measurement contamination

The timed region should not include:

- console output or CSV formatting;
- graph generation unless graph generation is the measured operation;
- unrelated allocations and initialization;
- thread creation when measuring only concurrent query throughput;
- result rendering or diagnostic formatting;
- correctness assertions that can be performed after the timed region.

Do not remove work that belongs to the real operation merely to improve a number. Keep benchmark instrumentation and synchronization overhead visible and documented.

### 3.5 Prevent dead-code elimination

Every measured result must contribute to an observable validation value, such as a checksum or verified result count. The benchmark must ensure that the compiler cannot legally discard the work.

The checksum mechanism must not dominate the measured operation. In particular, a shared atomic increment on every tiny lookup can measure cache-line contention and atomic serialization more than adjacency lookup itself. Prefer worker-local accumulators and combine them after the timed interval. If atomic coordination is itself the workload, measure and label it separately.

## 4. Workload model

A benchmark suite must not treat node count as a sufficient description of a graph. Graph shape and degree distribution strongly affect traversal and index behavior.

Each workload must publish at least:

- workload identifier and generator version;
- node count and edge count;
- edge-type distribution;
- directedness and whether the generated graph is acyclic;
- degree distribution or enough summary statistics to interpret it;
- number of connected components;
- maximum observed depth where applicable;
- deterministic seed;
- query selection policy;
- whether the workload is cold, warmed, or repeated.

### 4.1 Required graph families

The benchmark suite should provide independently named deterministic families:

| Family | Shape | Main behavior exposed |
|---|---|---|
| Chain | One long directed path | Traversal depth and worst-case sequential reachability |
| Wide star | One central node connected to many leaves | High-degree adjacency and fan-out |
| Sparse DAG | Low average degree with acyclic edges | Typical dependency graphs |
| Layered DAG | Multiple layers with controlled fan-out | Build/load ordering and broad traversal |
| Dense DAG | High edge density without cycles | Edge storage, index growth, and traversal volume |
| Disconnected graph | Many isolated components | Component handling and negative reachability |
| Mixed-degree graph | Skewed degree distribution | Hot nodes and uneven query cost |
| Duplicate-attempt workload | Repeated insertion of existing identities | Validation and duplicate rejection paths |
| Mutation workload | Add/remove/update sequences where supported | Transaction and snapshot update cost |

A family must be generated according to explicit parameters. Do not label a graph as dense, sparse, or representative without recording the actual node and edge counts and degree characteristics.

### 4.2 Deterministic generation

For a fixed seed and workload configuration, generation must produce the same logical nodes, edges, identifiers, and query set.

Use stable identifier schemes and a documented edge-selection rule. Avoid dependence on unordered container iteration, random-device output, thread scheduling, or current time for workload identity.

If randomized distributions are introduced, record the seed and generator algorithm. A benchmark report must be reproducible from the recorded configuration.

### 4.3 Scale points

The current small/medium/large scale points may be retained as smoke and trend workloads, but they must not be the only scale dimension.

Use configurable sizes and edge-density parameters. Include:
- a quick profile suitable for local development;
- a standard profile suitable for routine comparisons;
- a stress profile suitable for large graphs and longer measurements.

A profile must state its limits and expected resource cost. A failed or skipped large profile must not be represented as a successful measurement.

## 5. Required benchmark domains

The benchmark suite should measure each domain independently. A domain may be marked unsupported only when the corresponding production API does not exist; do not fabricate a result for an unavailable operation.

### 5.1 Graph construction and transaction commit

Measure separately:

- creation of an empty store;
- node insertion throughput;
- edge insertion throughput;
- transaction commit latency;
- commit cost as node and edge counts grow;
- invalid-node and invalid-edge rejection paths;
- duplicate identity rejection;
- dangling-reference and constraint validation paths where supported;
- transaction failure and rollback cost where supported.

Record node and edge counts before and after commit. Verify that the committed snapshot contains the expected graph and that failed transactions do not publish partially valid state.

Report both elapsed time and normalized throughput where meaningful, for example nodes/second and edges/second. Do not compare throughput values unless the measured operation and inclusion boundaries are identical.

### 5.2 Adjacency index lookup

Measure incoming and outgoing adjacency independently.

Include:
- repeated lookup of one node;
- lookup across a deterministic set of nodes;
- low-degree and high-degree nodes;
- hot-cache and broader working-set cases;
- empty adjacency;
- mixed incoming/outgoing access.

The benchmark must verify returned edge identities or counts. It must distinguish lookup latency from the cost of traversing all returned edges.

The intended index behavior is degree-sensitive: lookup should locate the relevant adjacency without scanning every edge in the graph. The benchmark must test this claim across graph sizes while keeping queried degree comparable.

### 5.3 Reachability and graph analysis

Where supported by the production API, measure:

- ancestors;
- descendants;
- paths between selected endpoints;
- cycle detection or cycle analysis;
- topological ordering;
- in-degree and out-degree;
- constraint evaluation or dependency resolution when the benchmark scope includes them.

For every analysis case, record:
- operation name;
- graph family and size;
- edge-type filter;
- source and target selection policy;
- result count;
- traversal limits and timeout configuration;
- success/failure status;
- elapsed time.

Do not compare analyses with different edge-type filters, depth limits, result limits, or query endpoints as though they were the same workload.

For bounded operations, distinguish successful completion from cancellation, timeout, and resource-limit rejection. A fast limit rejection is not a fast successful traversal.

### 5.4 Snapshot and memory behavior

Measure the logical memory footprint of the committed graph and its indexes where the production API exposes a documented estimate.

Separate, where measurable:
- node payload;
- edge payload;
- incoming/outgoing index storage;
- snapshot metadata;
- benchmark-owned query and result buffers;
- allocator overhead and process-level memory.

An approximate logical estimate must be labelled as approximate. It must not be called resident set size (RSS), heap usage, or total process memory unless measured with a suitable platform facility and its limitations are documented.

For every memory figure, state whether string capacity, vector capacity, map-node overhead, allocator metadata, shared allocations, and temporary buffers are included.

Compare memory only when the accounting boundary and graph workload are identical.

### 5.5 Concurrent readers

Concurrent-read benchmarks must use an already committed immutable snapshot unless the benchmark explicitly measures concurrent mutation or synchronization.

Measure a configurable number of workers, including one worker as a baseline. Use worker-local result accumulators and combine them after joining.

Record:
- worker count;
- operations per worker;
- total operations;
- query distribution;
- elapsed wall time;
- aggregate operations/second;
- per-worker completion counts;
- checksum or result validation.

Do not infer thread safety merely because a multi-threaded benchmark did not crash. Correctness and race detection require dedicated tests and appropriate tooling.

Thread creation and join overhead must be excluded from the timed interval when the stated objective is steady-state read throughput. If lifecycle overhead is useful, publish it as a separate measurement.

### 5.6 Mutation and snapshot publication

If the public API supports concurrent readers with transactional writers, benchmark this as a distinct workload.

Measure:
- writer transaction preparation;
- commit/publication latency;
- reader latency during publication;
- snapshot revision visibility;
- failed revision conflicts;
- repeated update batches.

The benchmark must verify snapshot consistency and revision behavior. It must not introduce unsupported concurrent access patterns simply to create load.

### 5.7 Persistence and fingerprinting

If included in the benchmark executable, measure separately:
- snapshot serialization;
- snapshot load/deserialization;
- fingerprint calculation;
- listing and retention operations.

Record file size, graph size, schema/policy version, and storage medium. Filesystem cache state and storage device must be described. Never mix persistence time with in-memory graph-analysis time.

## 6. Experimental protocol

### 6.1 Warm-up

Run an explicit warm-up phase for each benchmark case before collecting samples. Warm-up results must not be included in the reported sample distribution.

Warm-up count and behavior must be recorded. It must not mutate the dataset in a way that changes later samples unless the workload is explicitly stateful.

### 6.2 Repetitions and statistics

A single measurement is not a reliable performance conclusion.

The standard comparison profile should collect at least five independent measured repetitions after warm-up. Prefer more repetitions for short operations or noisy environments.

Report:
- sample count;
- minimum;
- median;
- arithmetic mean;
- maximum;
- standard deviation or another documented dispersion measure;
- optionally p90/p95 for sufficiently large sample sets.

Use the median for routine revision-to-revision comparisons. Do not hide outliers; preserve raw samples or provide a machine-readable report.

### 6.3 Baseline comparison

A regression comparison is valid only when both revisions use:
- the same machine and operating-system environment;
- the same compiler and compiler version;
- the same build configuration and optimization flags;
- the same benchmark executable configuration;
- the same graph generator and seed;
- the same warm-up and repetition policy;
- the same measurement boundaries.

Report percentage change and the absolute values. A percentage without sample counts and workload identity is insufficient.

A sustained regression above the threshold adopted by the project (the adjacent benchmark contract currently identifies 20% as a review/release-blocking signal for an unchanged workload) must be investigated. It is a signal for review, not proof of a defect. Noise, hardware contention, changed compiler behavior, and workload mismatch must be ruled out.

### 6.4 Environment metadata

Every report must identify, where available:
- operating system and version;
- CPU model and logical processor count;
- memory capacity;
- compiler name and version;
- C++ standard mode;
- build configuration (Debug/Release/RelWithDebInfo);
- optimization and relevant compile flags;
- benchmark revision/commit;
- benchmark profile and configuration;
- seed;
- date/time of the run;
- power/performance mode and relevant virtualization/container context.

If a field cannot be obtained reliably, mark it unavailable rather than inventing a value.

## 7. Output and report contract

The executable should support machine-readable output, preferably CSV for tabular samples and/or JSON for structured metadata. Human-readable output may be provided as an additional view.

Every measurement record should contain enough fields to interpret it independently:

| Field | Meaning |
|---|---|
| schema_version | Output format version |
| benchmark_name | Stable operation/workload identifier |
| workload | Graph family |
| seed | Deterministic generator seed |
| nodes | Node count |
| edges | Edge count |
| repetitions | Measured sample count |
| workers | Worker count, or 1 for serial cases |
| sample_index | Repetition index |
| duration_value | Measured duration |
| duration_unit | Explicit unit |
| result_count | Verified result count |
| checksum | Validation value |
| memory_bytes | Memory estimate, when available |
| status | Success, skipped, timeout, cancelled, or failed |
| compiler/build | Build identity |
| commit | Source revision |

The output must:
- use a stable column order and stable field names;
- escape strings according to the selected format;
- avoid locale-dependent decimal separators;
- keep diagnostics on stderr when stdout is machine-readable;
- return a non-zero exit code for setup, correctness, or execution failures;
- never emit a successful result row for a failed or unverified operation;
- document schema changes and preserve compatibility where practical.

A summary row may be added, but it must not replace raw samples.

## 8. Correctness gates

Performance numbers are accepted only after the measured operation passes correctness validation.

Minimum requirements:
- expected node and edge counts match the generated input;
- committed snapshots are valid and non-null;
- adjacency results match independently computed expected counts or identities;
- traversal results match expected reachable sets for deterministic fixtures;
- worker completion counts equal the configured work;
- checksums are stable for the same deterministic workload;
- failure cases return the expected error category;
- no result is silently truncated by an analysis limit;
- no benchmark case continues after a failed prerequisite.

Reference computations should be simple, independent, and outside the timed interval. They must not reuse the same optimized index path in a way that merely repeats the implementation's possible defect.

Benchmark correctness checks are not a replacement for the dedicated Unit, Integration, Concurrency, Stress, FailureRecovery, or Security test suites.

## 9. Failure handling and resource safety

The executable must handle:
- invalid command-line arguments;
- unsupported profile names;
- graph generation failure;
- transaction insertion or commit failure;
- analysis failure;
- timeout, cancellation, and resource-limit results;
- worker exceptions or incomplete worker execution;
- output stream failure;
- allocation failure where recoverable.

A failed case must identify the operation and workload. Do not continue to print plausible-looking timing rows after an earlier setup or correctness failure.

All worker threads must be joined before resources they access are destroyed. Shared snapshots must outlive all readers. Avoid detached threads and shared mutable benchmark state unless the measured scenario explicitly requires it.

Large profiles should have explicit resource limits so that an accidental configuration cannot allocate unbounded memory or run indefinitely.

## 10. Command-line and configuration expectations

A mature benchmark executable should expose documented controls for:
- profile selection (quick, standard, stress);
- node/edge scale or workload selection;
- seed;
- warm-up count;
- repetition count;
- worker count;
- output format and destination;
- optional baseline/report metadata.

Defaults must be deterministic and suitable for a short local run. Invalid or contradictory arguments must fail clearly.

Configuration parsing and report-file creation should occur outside timed regions. The exact command-line surface may evolve, but it must be documented and tested.

## 11. Build integration

The benchmark is opt-in and should be built using the repository's existing CMake option:

```bash
cmake -S Levels/Level_1_Foundation/DependencyGraph/Subsystems \
  -B build/dependency-graph-benchmarks \
  -DGPLATFORM_DEPENDENCY_GRAPH_BUILD_BENCHMARKS=ON \
  -DGPLATFORM_SUBSYSTEMS_BUILD_TESTS=OFF

cmake --build build/dependency-graph-benchmarks \
  --config Release \
  --target gplatform_dependency_graph_benchmarks
```

Run the executable from the generated build directory using the platform-appropriate executable path.

For meaningful performance measurements:
- use Release or another explicitly documented optimized configuration;
- keep compiler and flags constant between comparisons;
- do not use a Debug result as a production performance claim;
- record the actual command and build configuration;
- do not make benchmark compilation a mandatory prerequisite for normal library consumers.

The benchmark target should link to the real `GPlatformDependencyGraphCore` target and the thread library when needed. It should not link to the Subsystems lifecycle library merely to obtain graph functionality.

## 12. Recommended source organization

As the suite grows, keep the entry point small and separate concerns into focused internal helpers or additional benchmark translation units when justified:

- argument/configuration parsing;
- deterministic graph generators;
- workload definitions;
- timing and sample collection;
- correctness/reference validation;
- memory measurement adapters;
- output serialization;
- environment metadata collection.

Do not create an abstraction layer for every trivial operation. Any helper must make measurement boundaries clearer and preserve transparent access to the production API.

The benchmark should not become a second graph implementation or a general-purpose framework unrelated to DependencyGraph.

## 13. Performance interpretation

Benchmark output is evidence about a particular workload and environment, not a universal property of the library.

Interpret results with these rules:

1. Compare like with like: same graph shape, edge count, degree distribution, query policy, and build environment.
2. Inspect absolute values as well as relative changes.
3. Examine scaling across multiple graph sizes; one data point cannot establish complexity.
4. Separate fixed overhead from per-node, per-edge, and per-result costs.
5. Distinguish CPU time from wall-clock latency when measuring parallel work.
6. Do not infer lock freedom, race freedom, or linear scalability from throughput alone.
7. Treat approximate memory estimates as estimates, not allocator or operating-system truth.
8. Investigate outliers and variance before attributing a regression to code.
9. Preserve raw results so later analysis can revisit earlier conclusions.
10. Never convert a benchmark result into a latency guarantee without a separately defined service-level contract and controlled target environment.

## 14. Acceptance checklist

A production-quality benchmark implementation should satisfy the following before its results are used for release decisions:

- [ ] Uses the real DependencyGraph Core API and implementation.
- [ ] Is opt-in and isolated from production runtime behavior.
- [ ] Has deterministic graph generation and recorded seeds.
- [ ] Covers multiple graph families, sizes, and degree distributions.
- [ ] Separates setup, measured operation, and verification.
- [ ] Uses a monotonic clock and sufficiently precise durations.
- [ ] Includes warm-up and repeated independent samples.
- [ ] Reports median and dispersion, not only one elapsed time.
- [ ] Measures adjacency, construction, analysis, and concurrency independently.
- [ ] Measures memory with an explicit accounting boundary.
- [ ] Avoids shared checksum contention in unrelated workloads.
- [ ] Validates results and checksums outside timed regions where possible.
- [ ] Records compiler, build, hardware, revision, and workload metadata.
- [ ] Emits stable machine-readable output and preserves raw samples.
- [ ] Distinguishes successful work from timeout, cancellation, and failure.
- [ ] Has explicit resource limits and safe thread/resource lifetimes.
- [ ] Documents baseline comparison and regression review rules.
- [ ] Has a documented command line and reproducible build/run instructions.
- [ ] Does not claim tests or performance runs that were not actually executed.

## 15. Current source behavior versus target standard

The current benchmark source is a compact executable that:
- creates deterministic chain-plus-neighbor DAGs at 1,000, 10,000, and 50,000 nodes;
- measures one transaction commit per graph;
- performs 10,000 outgoing adjacency queries;
- runs one ancestor query from the final node;
- runs four reader threads with 10,000 incoming adjacency queries per worker;
- prints one CSV header and one row per graph size;
- reports the snapshot's approximate memory estimate.

This is a useful smoke/trend baseline, but it is not the complete benchmark contract described above.

In particular, the current single-pass output does not by itself provide warm-up, repeated sample distributions, medians, environment metadata, configurable profiles, broad graph-family coverage, or a baseline comparison. The shared atomic checksum also adds synchronization to the query loops and must be considered when interpreting timings. The current workload must not be described as a comprehensive dense/sparse/deep/wide graph benchmark.

This section describes the inspected source shape, not a claim that every behavior has been independently built or executed in this environment. The requirements in the preceding sections define the target standard.

## 16. Verification and evidence policy

A documentation update does not implement benchmark features and does not prove runtime performance.

After implementation changes, verification should include:
- successful CMake configuration with benchmarks enabled;
- successful Release build of the benchmark target;
- successful execution of the quick profile;
- validation of CSV/JSON output and exit codes;
- deterministic result checks across repeated runs;
- comparison of serial and multi-worker correctness;
- a standard-profile run with raw samples retained;
- a baseline comparison on the same controlled machine;
- review of resource use for the stress profile.

Record exact commands, compiler/build configuration, commit, and observed results. If a test was not run, mark it not run. If a platform-specific measurement is unavailable, state that limitation.

**Governing rule:** the benchmark must make performance claims reproducible, interpretable, and falsifiable. A fast number without a verified workload and trustworthy measurement boundary is not evidence.
