# Dependency Rules

1. Core contracts must not depend on higher-level GPlatform systems.
2. Platform adapters may depend on platform SDKs; common code may not.
3. Specialized systems depend on Core APIs, never Core internals.
4. No dependency cycles between Core subdomains.
5. External libraries require a documented need, license review, supported-platform check, and version policy.
6. Do not add a second scheduler, resource manager, logger, or clock before auditing existing project services.
7. Keep build plugins and dependency versions aligned with the repository's established convention; do not invent versions in this module.
