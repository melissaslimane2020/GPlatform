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
