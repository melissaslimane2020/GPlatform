# Android Host

Composes the Android platform adapters with the existing Level 6 runtime/session services. Owns native entry-point orchestration and orderly startup/teardown, but not simulation policy or renderer internals. The host must be safe under repeated create/destroy cycles and must expose initialization failures to the application layer.
