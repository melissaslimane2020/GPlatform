# Module Structure

This directory is the proposed boundary for Core & Engine Runtime. The source sets are organized by responsibility and platform, not by UI feature.

- `src/main`: production contracts and shared implementation.
- `src/test`: deterministic unit tests and fakes.
- `src/integrationTest`: cross-service and consumer integration tests; configure this source set only after inspecting the repository build conventions.
- `src/benchmark`: performance benchmarks; configure only with an existing compatible benchmark toolchain.

Platform-specific code belongs in explicit platform packages/source sets. Do not add Android framework or desktop-window dependencies to common contracts.

The module build file is intentionally not wired to guessed Gradle plugins or versions. First identify the repository's actual build system, Kotlin/Java versions, source layout, and dependency catalog.
