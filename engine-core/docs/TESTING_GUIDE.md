# Testing Guide

Use layered evidence:

- Unit tests for contracts, state machines, edge cases, and error paths.
- Deterministic tests with fake clocks, executors, file systems, and platform services.
- Integration tests for interactions between services and real consumers.
- Stress and soak tests for concurrency, resource lifetime, and long-running stability.
- Benchmarks for measured performance claims.
- Device/runtime checks for Android and Desktop platform adapters.

Every report records command, commit, environment, platform, result, and tests not run. Do not state that a build, test, or runtime validation passed unless it was actually executed.
