# Engine Lifecycle

The lifecycle contract covers creation, configuration, initialization, ready/running state, suspension where supported, graceful shutdown, and disposal.

Initialization must respect subsystem dependencies and fail deterministically. If initialization partially succeeds, already-started components must be unwound in reverse dependency order. Shutdown must be idempotent, bounded where possible, and safe after partial startup.

Lifecycle transitions must be validated and observable. Tests must cover invalid transitions, duplicate calls, dependency failures, partial startup rollback, and repeated shutdown.
