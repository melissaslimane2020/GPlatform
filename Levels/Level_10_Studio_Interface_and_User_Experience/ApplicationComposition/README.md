# Application Composition (Level 10)

## Ownership

This module is the Level 10 application Composition Root. It owns startup ordering,
partial-startup rollback, reverse-order shutdown, and application-session restart.
It does not reimplement or take ownership of composed systems:

- Level 6 provides core engine and game runtime services.
- Level 3 provides scene management and asynchronous scene loading.
- Level 2 provides project and asset services.
- Level 10 owns editor application composition and UI integration.

The Level 10 Windows editor host registers concrete owner callbacks and delegates
lifecycle execution to this module. The process entry point remains limited to COM
setup/teardown and invoking the host. System implementation remains in its owning level.

## Lifecycle contract

Stages are registered in dependency order. A stage is considered initialized only
when its initialization callback returns true. If initialization fails or throws,
the root unwinds only previously completed stages in reverse order. A failing stage
must clean up any partial work it performed before returning false. Shutdown is
idempotent and attempts every completed stage even if a shutdown callback throws.
After shutdown, the same registered stages can be initialized again.

Current Windows application order:

1. Level 6 Core Engine Runtime.
2. Level 6 Game Runtime.
3. Level 3 Scene Services (event-bus binding and asynchronous loader).
4. Level 10 editor document services (timeline, asset pipeline, project session).

Shutdown is the exact reverse order. COM apartment initialization remains a
process-entry concern and is paired by the Windows entry point.

## Public contract

`include/GPlatform/Editor/ApplicationCompositionRoot.hpp` is the sole public
interface for lifecycle composition. Consumers link
`GPlatformEditorApplicationComposition`; they do not copy lifecycle sequencing
into platform entry points.

## Verification

`GPlatform.ApplicationCompositionRoot` verifies successful startup and reverse
shutdown, partial-startup rollback, exception handling, idempotent shutdown, and
session restart. The test is built when `GPLATFORM_BUILD_TESTS` is enabled.
