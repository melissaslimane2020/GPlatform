# Configuration Test Source Matrix

This matrix is the authoritative classification of every checked-in test source in this module. Only sources listed as **Active** are compiled or registered with CTest by `Tests/CMakeLists.txt`. An archived source is historical evidence only; it is not a product test and must never be cited as coverage of the modern service.

| Source | Classification | Build target / reason |
|---|---|---|
| `Unit/ConfigurationServiceTests.cpp` | Modern Active | `GPlatformConfigurationTests`; current service, resolver, profile, persistence and lifecycle behavior |
| `Unit/ConfigurationSchemaContractTests.cpp` | Modern Active | `GPlatformConfigurationSchemaContractTests`; current schema contract |
| `Concurrency/ConfigurationServiceConcurrencyTests.cpp` | Modern Active | `GPlatformConfigurationConcurrencyTests`; eight concurrent writers, two snapshot readers, monotonic revisions, typed values and final snapshot consistency |
| `FailureRecovery/ConfigurationPersistenceFailureRecoveryTests.cpp` | Modern Active | `GPlatformConfigurationPersistenceFailureRecoveryTests`; injected failures before publication preserve the previous revision, while failures after atomic replacement recover the already-published revision |
| `Security/ConfigurationSecretStorageTests.cpp` | Modern Active | `GPlatformConfigurationSecretStorageTests`; current secret protector/file-store boundary, redacted events and snapshots, authorized/denied legacy secret deletion, move-clearing and recursive temporary-value wiping |
| `Security/ConfigurationPlatformPathTests.cpp` | Modern Active | `GPlatformConfigurationPlatformPathTests`; safe private-directory creation and symlink traversal rejection |
| `Unit/ConfigurationApplyCancellationTests.cpp` | Modern Active | `GPlatformConfigurationApplyCancellationTests`; cooperative apply deadline token and rollback |
| `Security/ConfigurationAuditStoreTests.cpp` | Modern Active | `GPlatformConfigurationAuditStoreTests`; durable append, query, export and retention |
| `Security/ConfigurationAuthorizationAuditTests.cpp` | Modern Active | `GPlatformConfigurationAuthorizationAuditTests`; deny-by-default RBAC, production rejection of custom permissive policies through an unforgeable built-in fail-closed capability, principal-aware secret read/write/erase, denied secret access, rejection of legacy secret APIs in production, empty-subject denial, tenant isolation, value-free audit and revision-bound profile import |
| `Security/ConfigurationAuthenticatorTests.cpp` | Modern Active | `GPlatformConfigurationAuthenticatorTests`; HMAC known vector, metadata binding and rehashed payload tamper rejection |
| `Security/ConfigurationBackupRepositoryTests.cpp` | Modern Active | `GPlatformConfigurationBackupRepositoryTests`; versioned snapshots, retention, selective restore and revision binding |
| `Compatibility/ConfigurationFormatMigrationTests.cpp` | Legacy Compatibility Active | `GPlatformCompatibilityFormatMigrationTests`; verifies supported old on-disk formats are read by the modern store |
| `PackageConsumer/CMakeLists.txt`, `PackageConsumer/main.cpp`, `PackageConsumer/RunInstalledPackageConsumer.cmake` | Modern Active Integration | `GPlatformConfigurationInstalledPackageConsumer`; installs the module and builds a clean external consumer without manually finding Threads |
| `VerifyAndroidBridgeParity.cmake` | Modern Active Integration | `GPlatformConfigurationAndroidBridgeParity`; requires the canonical module Java bridge and exported Android template bridge to be byte-for-byte identical; source parity only |
| `VerifyAndroidApplicationIntegration.cmake` | Modern Active Integration (static source contract) | `GPlatformConfigurationAndroidApplicationIntegration`; verifies the Java bridge is in the Android app's conventional `src/main/java` source set and native JNI initialization precedes runtime creation; not a device test |
| `Legacy/Archive/LegacyAtomicConfigurationPersistenceTests.cpp` | Archived | Historical `GPlatform/Core` API; excluded from modern build |
| `Legacy/Archive/LegacyConfigurationSecurityTests.cpp` | Archived | Historical `GPlatform/Core` security API; excluded from modern build |
| `Legacy/Archive/LegacyConfigurationLayerStackTests.cpp` | Archived | Historical layer-stack API; excluded from modern build |
| `Legacy/Archive/LegacyConfigurationProfilesTests.cpp` | Archived | Historical profile API; excluded from modern build |
| `Legacy/Archive/LegacyConfigurationTestingFrameworkTests.cpp` | Archived | Historical testing framework and APIs; excluded from modern build |
| `Legacy/Archive/LegacyConfigurationValidationTests.cpp` | Archived | Historical validation API; excluded from modern build |
| `Legacy/Archive/onfigurationTests.cpp` | Archived | Obsolete typo-named smoke source; excluded from modern build |

## Enforcement

- The twelve compiled Active C++ source rows above must correspond one-to-one with executable targets and `add_test` registrations in `Tests/CMakeLists.txt`. The package-consumer integration test is an additional script-driven CTest entry and builds its own external executable.
- Files under `Legacy/Archive` are not part of the product's test inventory, cannot be used as evidence of modern behavior, and must not be added to active targets without migration to current public APIs and a matrix update.
- The compatibility target is intentionally active because reading supported legacy file formats is a current compatibility promise. Its tests use the modern `ConfigurationStore` implementation.
- A new test source must be classified here in the same change that adds or removes its CMake target.
- Source-parity and source-order checks prove repository integration contracts only. They do not prove Gradle packaging, AndroidKeyStore behavior, JNI invocation, or native secret round-tripping on a device.


## Android instrumentation suite (outside CTest)

CTest also runs `GPlatformConfigurationAndroidBridgeParity` on every configured host build to reject source drift between the canonical Java bridge and the exported Android template copy. This is a source-parity check, not a substitute for device execution.

The exported Android application template has a device-side instrumentation suite at
`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/app/src/androidTest/java/com/gplatform/configuration/ConfigurationSecretBridgeInstrumentedTest.java`.
It exercises the packaged `ConfigurationSecretBridge` against the real `AndroidKeyStore` and covers AES-GCM round-trip, plaintext input-buffer clearing, V1 historical-envelope decryption after V2 write-key rotation using isolated test aliases, ciphertext tampering, unknown/missing aliases, and deletion of a required key. It is intentionally not counted among the CTest executables above.

Run it on an attached Android device or emulator with:
`./gradlew :app:connectedDebugAndroidTest`
from the Android application template root. A successful compile or a JVM-only CTest run does not establish that this instrumentation suite passed. This suite currently tests the Java Keystore bridge directly; JNI initialization and native ProtectSecret/UnprotectSecret round-tripping still require a dedicated native instrumentation assertion.
