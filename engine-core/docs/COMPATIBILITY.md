# Compatibility Policy

Version public APIs and persisted data schemas independently where necessary. Classify changes as compatible, deprecated, migration-required, or breaking.

Persisted formats require explicit schema versions and tested migrations. Migrations must be deterministic, preserve data where possible, and fail safely with actionable diagnostics.

Maintain a compatibility matrix for GPlatform consumers and supported platform runtimes. Do not promise compatibility outside the versions actually tested.
