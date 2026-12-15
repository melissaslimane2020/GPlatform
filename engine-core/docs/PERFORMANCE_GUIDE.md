# Performance Guide

Measure before optimizing. Record baseline throughput, latency, frame-time impact, allocation rate, memory footprint, and tail latency for relevant services.

Benchmarks must be reproducible and identify hardware, OS, runtime, build mode, workload, warm-up, sample count, and variance. Avoid timing assertions that are unstable in ordinary unit tests.

Performance budgets should be tied to real GPlatform workloads. Pooling, caching, lock-free structures, and custom allocators require evidence that their complexity improves measured results.
