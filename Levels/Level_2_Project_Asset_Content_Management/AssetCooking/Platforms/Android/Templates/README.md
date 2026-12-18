# Android Export Templates

Templates are source-controlled project blueprints, not generated game projects.

Keep the Gradle application template and the native game/runtime integration template versioned and independently testable. The native runtime implementation is owned by Level 6 and renderer backends by Level 5; this directory may contain only the application glue needed to consume their published artifacts/contracts.

Do not include SDK/NDK binaries, generated build folders, signing keys, local.properties, or user project assets.
