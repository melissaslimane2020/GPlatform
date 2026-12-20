# DependencyGraph benchmark contract

Build with `-DGPLATFORM_DEPENDENCY_GRAPH_BUILD_BENCHMARKS=ON` and run `gplatform_dependency_graph_benchmarks`. The executable uses deterministic chain-plus-neighbor DAGs at 1k, 10k and 50k nodes and reports commit, adjacency lookup, reachability and four-reader timings plus an approximate logical snapshot footprint including index string/vector storage. The estimate excludes allocator and standard-library map-node overhead; it is not process RSS.

Acceptance rules:
- Adjacency lookup work must scale with the queried node degree, not total edge count.
- Index memory must be included in any measured production footprint before comparing revisions.
- Run at least five repetitions on the same machine/build configuration; compare medians, not a single run.
- Treat a sustained regression above 20% in any unchanged workload as a release blocker until explained.
- These are reproducible measurements, not universal absolute latency promises; hardware and compiler are recorded with benchmark results.
