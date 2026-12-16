# Event test suites

Tests for the unified event library are organized by the failure mode and property being verified:

- `Unit/`
- `Integration/`
- `Concurrency/`
- `Stress/`
- `FailureRecovery/`
- `Security/`
- `Performance/`

Each suite must contain executable tests wired into the build. Documentation-only placeholders do not count as test coverage.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
