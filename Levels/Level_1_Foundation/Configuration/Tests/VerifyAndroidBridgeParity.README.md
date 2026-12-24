# VerifyAndroidBridgeParity.cmake — Contract and Engineering Guide

## 1. Purpose

This document defines the required behavior, integration contract, failure semantics, and verification boundaries of:

`Levels/Level_1_Foundation/Configuration/Tests/VerifyAndroidBridgeParity.cmake`

The script is a repository-level integration test for the Android Configuration secret bridge. Its primary responsibility is to prevent the Android application template from silently carrying a Java implementation that has drifted from the canonical implementation owned by the Level 1 Configuration module.

This document specifies the intended contract. It is not a claim that every requirement described here is already implemented or that any test has been executed successfully.

## 2. Architectural ownership and source of truth

There must be exactly one authoritative implementation of the bridge:

- **Canonical source:** `Levels/Level_1_Foundation/Configuration/src/Platform/Android/java/com/gplatform/configuration/ConfigurationSecretBridge.java`
- **Packaged template copy:** `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/app/src/main/java/com/gplatform/configuration/ConfigurationSecretBridge.java`

The canonical Configuration module owns the implementation and its security-sensitive behavior. The Android application template contains a distribution copy so that a generated/consuming application can compile the bridge as part of its ordinary Android application source set.

The template copy is not an independent implementation and must not be edited as a separate product variant. A change to the bridge must be made in the canonical source first, reviewed there, and then propagated byte-for-byte to the template copy. This test enforces that relationship; it must never repair, overwrite, or synchronize either file automatically.

The test must not compare against a third copy, generated cache, build output, installed package, or developer-local path. The two paths above are the only parity endpoints for this contract.

## 3. Required observable behavior

A correct invocation must do all of the following:

1. Resolve both source paths relative to the script location, not the caller's current working directory.
2. Require both paths to exist and to be regular readable files.
3. Read both complete files without truncation or line-range filtering.
4. Compare their complete contents exactly, including bytes representing line endings, whitespace, comments, declarations, method signatures, constants, and implementation statements.
5. Exit successfully only when the two complete contents are identical.
6. Emit a concise success status that identifies the parity check as a source-level check.
7. Exit non-zero with a clear `FATAL_ERROR` for a missing, unreadable, or divergent source.
8. Include both resolved paths in diagnostics wherever that helps the maintainer identify the broken endpoint.
9. Avoid modifying the source tree or producing generated files as a side effect.

Exact equality is intentional. A semantic or whitespace-normalized comparison could allow an unreviewed change to the distributed bridge to pass. If normalization is ever required by an explicit repository policy, it must be introduced as a separately reviewed contract change with tests proving that no security-relevant source difference is hidden.

## 4. Path resolution and invocation independence

The script must use `CMAKE_CURRENT_LIST_DIR` as its stable anchor. It must not rely on:

- `CMAKE_SOURCE_DIR` or `PROJECT_SOURCE_DIR` being the Configuration module;
- the shell's current working directory;
- a hard-coded drive letter or absolute checkout path;
- an environment variable that silently redirects either endpoint;
- a path inferred from the build directory.

The relative path from `Tests` to the canonical Java source and the relative path from `Tests` to the Level 2 Android template are architectural paths. If either module is intentionally moved, the script and this document must be updated in the same reviewed change.

The test should be runnable both from the module's configured CTest suite and directly with CMake script mode:

```sh
cmake -P Levels/Level_1_Foundation/Configuration/Tests/VerifyAndroidBridgeParity.cmake
```

The command above is illustrative for a checkout root that contains the stated path. CTest integration must invoke the script using its absolute or correctly resolved source path, not an assumed working directory.

## 5. Comparison contract

The comparison is a whole-file source parity assertion. The implementation must not:

- compare only selected methods or constants;
- remove comments before comparison;
- normalize whitespace or line endings;
- compare file names, timestamps, sizes, or hashes without comparing content;
- accept a missing endpoint as a skip;
- convert an I/O error into a passing result;
- emit a warning and continue after detecting drift.

The success condition is:

`canonical content == exported template content`

Any other result is failure. The diagnostic should say that the exported Android template must contain the exact canonical bridge implementation and should name both paths.

If the files are unreadable, CMake's read failure must be surfaced as a failure rather than being interpreted as an empty file. The test should distinguish missing-file errors from content-drift errors where practical.

## 6. Security and compatibility context

The Java bridge is security-sensitive code. It mediates calls to Android Keystore for Configuration secret protection and unprotection. The bridge contract currently includes concepts such as:

- Android Keystore-backed AES/GCM;
- versioned key aliases and historical envelope decryption;
- authenticated decryption failure for modified ciphertext;
- explicit rejection of unsupported aliases;
- clearing mutable plaintext and temporary byte buffers where the implementation owns them;
- fail-closed behavior when required keys or Keystore operations are unavailable.

The parity script must not reimplement, inspect heuristically, or claim to validate these cryptographic properties. Its job is to guarantee that the template ships the same source that the Configuration module designates as canonical.

Cryptographic correctness belongs to Java unit/instrumentation tests and security review. Native/JNI correctness belongs to native integration and Android device/emulator tests. The parity script is one necessary repository-integrity check, not a substitute for those layers.

## 7. Relationship to native JNI and Android application integration

The canonical Java class is called by the native Android secret protector through JNI. The Android application must package the bridge in the conventional:

`app/src/main/java/com/gplatform/configuration/`

source set, unless an explicitly verified alternative source-set configuration is adopted.

The application bootstrap must initialize the native bridge with a valid Application Context before any configuration load or save can require secret protection. Failure to initialize the bridge must leave secret operations unavailable; it must not cause plaintext persistence or an insecure fallback.

The parity test must remain independent from the static application-integration test. The latter verifies application source-set placement and initialization ordering. Neither test proves that Android Gradle actually packaged the class in a produced APK, that JNI successfully resolved and invoked the methods, or that a device's Keystore accepted the operations.

## 8. CMake and CTest integration

The script is an active integration test and must be registered by the Configuration module's `Tests/CMakeLists.txt` under the stable test name:

`GPlatformConfigurationAndroidBridgeParity`

The CTest entry must invoke:

`cmake -P <absolute-or-source-root-resolved-path-to-VerifyAndroidBridgeParity.cmake>`

The registration must not be hidden behind a host-only condition if the repository contract requires parity to be checked on every configured host build. It must not require an Android device, Android SDK, Gradle invocation, or Android toolchain merely to compare checked-in source files.

The test must preserve a non-zero process result on failure so CTest reports the integration test as failed. Do not wrap the command in a construct that ignores its exit status, marks it as expected failure, or converts failure to success.

The test name and source classification must remain synchronized with `Tests/TEST_MATRIX.md`. If the script is renamed, moved, disabled, or replaced, update the CTest registration and test matrix in the same change.

## 9. Failure model and diagnostics

The following conditions must fail the test:

| Condition | Required result |
|---|---|
| Canonical Java source is missing | Fatal failure naming the canonical path |
| Exported template Java source is missing | Fatal failure naming the template path |
| Either file cannot be read | Fatal failure; never treat unreadable content as valid |
| Contents differ by any byte | Fatal parity-drift failure naming both paths |
| CMake cannot evaluate the script | Non-zero CMake/CTest result |
| Both files are identical | Success status and zero exit status |

Diagnostics should be deterministic and actionable. They should avoid dumping the Java source or any secret-like content into CI logs. A parity failure needs only the paths and a concise explanation; maintainers can inspect the diff locally.

## 10. Required verification layers

This script is only one layer in the Android Configuration verification strategy.

| Layer | What it proves | What it does not prove |
|---|---|---|
| Bridge parity CTest | Canonical and exported Java source files are byte-for-byte identical | Android compilation, Keystore behavior, JNI execution |
| Android application integration CTest | Required bridge source placement and native initialization ordering are present in source | Actual APK contents or runtime behavior |
| Android instrumentation tests | Packaged Java bridge behavior against a real Android Keystore on a device/emulator | Native JNI round-trip unless explicitly exercised |
| Native/JNI instrumentation | Native ProtectSecret/UnprotectSecret calls cross JNI and return correct results | Broad device/OS compatibility unless tested across the supported matrix |
| Full application/device validation | End-to-end bootstrap, secret persistence, recovery, and failure behavior in the consuming app | Untested device/OS configurations |

The device-side bridge suite should cover, at minimum, authenticated encryption/decryption round-trip, plaintext input-buffer clearing, historical key-version reads after write-key rotation, ciphertext tampering, unsupported and missing aliases, and fail-closed behavior when a required key is deleted. Test aliases must be isolated from production aliases and removed during test cleanup.

A dedicated native instrumentation assertion should additionally exercise the full path from native secret-protector API through JNI into the packaged Java bridge and back. It should verify successful round-trip and negative paths such as uninitialized bridge, rejected alias/version, and Keystore failure. It must not log plaintext or protected payload contents.

## 11. Maintenance rules

1. Make security-sensitive Java bridge changes in the canonical Configuration source.
2. Review the cryptographic and compatibility implications of each change, including key-version behavior.
3. Copy the reviewed canonical source to the Android application template without manual divergence.
4. Run the parity script directly and through CTest.
5. Run the Android instrumentation suite on a supported emulator/device when Java bridge behavior changes.
6. Run native/JNI instrumentation when JNI signatures, initialization, lifecycle, or native marshaling changes.
7. Update `Tests/TEST_MATRIX.md` whenever the active test inventory or its claimed scope changes.
8. Update this document when paths, ownership, invocation, comparison semantics, or test boundaries change.
9. Never weaken exact comparison to make a failing test pass.
10. Never claim device, JNI, cryptographic, or end-to-end success based solely on this parity test.

## 12. Acceptance criteria

The file and its integration satisfy this contract only when:

- [ ] Both endpoint paths are derived from the script directory.
- [ ] Both endpoints are mandatory and readable.
- [ ] The complete source contents are compared exactly.
- [ ] Missing files and content drift produce a non-zero fatal result.
- [ ] Success is possible only for identical source contents.
- [ ] Diagnostics identify the relevant paths without exposing source payloads.
- [ ] No file is modified and no synchronization is performed by the test.
- [ ] CTest registers the script as `GPlatformConfigurationAndroidBridgeParity`.
- [ ] The test matrix classifies it as an active source-parity integration check.
- [ ] Documentation explicitly limits its claim to repository source parity.
- [ ] Android instrumentation and native/JNI validation remain separate required evidence for runtime claims.

## 13. Evidence boundary

A passing result from this script establishes only that the two checked-in Java source files are identical at the time of the run. It does not establish that the source compiles, is packaged into an APK, executes correctly, that Android Keystore is available, that JNI initialization succeeds, or that secrets can be persisted and recovered on a real device.

All reports must preserve this distinction. A source-parity pass must never be described as proof that the Android Configuration security pipeline is fully operational.
