# FoundationContracts

**Level:** 1 — Foundation  
**Role:** Dependency-free, header-only shared value contracts for Foundation and higher levels.

## Public surface

- `GPlatform/Foundation/Error.hpp`: broad, stable error categories and an owning error value. Domain-specific error taxonomies remain with their owning subsystem.
- `GPlatform/Foundation/Result.hpp`: explicit `Result<T, E>` and `Result<void, E>`; no implicit conversion from an error and no hidden exception-based error channel.
- `GPlatform/Foundation/StrongId.hpp`: compile-time separation of semantically distinct integral identifiers. It does not generate IDs or define persistence.
- `GPlatform/Foundation/Version.hpp`: numeric version value and ordering only. Schema compatibility policy remains with the schema owner.
- `GPlatform/Foundation/Foundation.hpp`: umbrella include.

## Dependency and ownership rules

1. FoundationContracts depends only on the C++ standard library and has no dependency on another GPlatform subsystem.
2. It owns only generic value semantics. Event identity, job handles, resource handles, configuration keys, project/asset IDs, trace/span IDs and domain state remain owned by their existing systems.
3. A subsystem may adopt these types through an explicit API migration. This initial introduction does not silently change existing public signatures or serialized formats.
4. No system may add a second generic Result/Error/StrongId implementation under another owner; subsystem-specific wrappers must add real domain semantics or remain private.
5. Consumers link `GPlatform::FoundationContracts` and include the owner-published `GPlatform/Foundation/*` headers.

## Verification

The standalone test executable checks Result success/failure paths, void results, compile-time identifier separation, hash-container behavior, and version ordering. It is registered as `GPlatform.FoundationContracts.Unit` when `GPLATFORM_BUILD_TESTS` is enabled.

This module is a shared contract vocabulary, not proof that every existing subsystem has migrated to it. Migration is performed owner-by-owner with compatibility and serialization tests.
