# Dependency Extraction Performance and Limits

## Enforced defaults

| Limit | Default |
|---|---:|
| Registered assets | 100,000 |
| Unique graph edges | 500,000 |
| Traversal depth | 4,096 |
| References per asset | 100,000 |
| Total references, including repeated provenance | 1,000,000 |
| Analysis duration | 30 seconds |
| Secure file read size | 512 MiB per file |

Callers can override analysis limits through `DependencyAnalysisOptions`. Zero or negative limits are rejected.

## Measured result metrics

- Registered asset count.
- Visited asset count.
- Unique graph edge count.
- Number of references examined.
- End-to-end elapsed milliseconds.

The implementation does not currently measure bytes read, per-format latency, peak memory, cache hits, or parser-specific CPU time. Those metrics are deliberately not represented as populated counters.

## Complexity

Registry indexing is expected O(A) average time using hash maps. Traversal is O(A + R) average time for A reachable assets and R discovered references, plus deterministic sorting of the reachable IDs and provenance edges. Memory is bounded by configured asset/reference/edge limits, though the selected per-request limits can still be large.

## Not implemented

No benchmark executable, cache, parallel extraction, incremental analysis, or performance baseline is currently present in this module. Performance targets must be measured on representative project snapshots before being published.
