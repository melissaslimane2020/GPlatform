# FBI.MD
# GPlatform repository forensic inventory and ownership verification

**Repository:** https://github.com/melissaslimane2020/GPlatform  
**Branch:** `main`  
**Audited HEAD:** `fd0685a05be0d65dbc34dda0b213048c93c18851`  
**Audit date:** 2026-12-21  
**Method:** complete Git tree inventory (`truncated=false`), root-path classification, and inspection of the repository build/ownership guards. This is a static audit. No CMake configure/build/CTest and no GitHub Actions workflow was run as part of this inventory.

## 1. Current inventory

The audited Git tree contains **2,180 entries**, including **1,389 tracked files**. Of these, **1,373 files are under `Levels/`** and **16 tracked files are outside `Levels/`**.

The complete current outside-`Levels/` file list is:

```text
.gitattributes
.github/workflows/android-platform-readiness.yml
.github/workflows/manual-windows-build.yml
.gitignore
ARCHITECTURE_BASELINE_2026-12-21.md
CMakeLists.txt
FBI.MD
README.md
REPOSITORY_ROOT_ALLOWLIST.md
cmake/GPlatformRuntimeConfig.cmake.in
cmake/VerifyDomainPublicInterfaceOwnership.cmake
cmake/VerifyRepositoryLayout.cmake
cmake/VerifyTestOwnership.cmake
real.md
vcpkg-configuration.json
vcpkg.json
```

The only top-level directories outside `Levels/` are:

- `.github/`: repository automation metadata only.
- `cmake/`: repository-level build verification and package-config metadata.
- `.git/`: Git's internal metadata and not part of the tracked product tree.

There is no other tracked root directory. In particular, the retired root trees `src/`, `include/`, `tests/Core/` and `Config/` are absent from the audited tree.

## 2. Root allowlist decisions

The 14 files above are intentional exceptions, not product-system owners:

| Category | Allowed paths | Reason |
|---|---|---|
| Git metadata | `.gitattributes`, `.gitignore` | Repository behavior and hygiene. |
| Product documentation | `README.md`, `ARCHITECTURE_BASELINE_2026-12-21.md`, `real.md`, `REPOSITORY_ROOT_ALLOWLIST.md` | Project-level documentation/planning and root exception rationale only. |
| Forensic record | `FBI.MD` | This inventory and its evidence. |
| Build coordinator | `CMakeLists.txt` | Top-level policy and owner orchestration, not product source ownership. |
| Dependency manifests | `vcpkg.json`, `vcpkg-configuration.json` | Third-party dependency resolution. |
| Automation | The two listed `.github/workflows/*.yml` files | Workflow definitions only; this audit did not execute them. |
| CMake support | The four listed `cmake/` files | Package-config template and static ownership/layout guards only. |

The authoritative executable allowlist is maintained in `cmake/VerifyRepositoryLayout.cmake`; the rationale is maintained in `REPOSITORY_ROOT_ALLOWLIST.md`.

## 3. Findings and remediation status

| Finding | Current evidence | Status |
|---|---|---|
| Root product source tree | No tracked `src/` path exists. | Retired path absent. |
| Root public include tree | No tracked `include/` path exists. | Retired path absent. |
| Root system tests | No tracked `tests/Core/` path exists. | Retired path absent. |
| Root configuration profiles | No tracked `Config/` path exists. | Retired path absent. |
| Product files outside Levels | The 14-file list above contains only documentation, build coordination, dependency metadata, automation and CMake governance. | Explicit allowlist added. |
| Stale process-entrypoint ownership guard | The prior domain guard still expected `src/Platform/Windows/WinMain.cpp`, although the entry point is now under Level 10. | Corrected to validate Level 10 owner files. |
| Reappearance prevention | Prior checks covered only selected headers and test paths. | Configure-time whole-tree allowlist guard added. |
| FBI baseline drift | The prior report described HEAD `47ed002e...`, not the currently audited `fd0685a...`. | This report replaces the stale inventory with the current tree. |

## 4. Single-owner placement rule

Every product source, public C/C++ header, system test, system-local CMake file and product-system directory must be contained by exactly one numbered owner directory:

`Levels/Level_<number>_<name>/<system>/...`

The only permitted direct file under `Levels/` is the cross-level normative ownership contract `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md`. It is architecture governance, not a product system.

Repository-root CMake may set toolchain policy, options, include owner subdirectories in dependency order, and coordinate installation/export. It must not become an alternate owner for implementation sources or public interfaces. Public C++ APIs remain with their owning system under `Public/` or `include/`.

## 5. Automated guard

`cmake/VerifyRepositoryLayout.cmake` now:

1. Rejects every root directory except `.git/`, `.github/`, `cmake/` and `Levels/`.
2. Rejects every outside-`Levels/` file not named in the exact allowlist.
3. Rejects product files directly under `Levels/` unless they are the normative top-level Markdown ownership contract.
4. Rejects resurrection of the retired root trees.
5. Scans active CMake metadata for stale references to retired build/source/include/test/config paths.
6. Runs at configure time, before any product target is added, including when optional tests are disabled.

The existing domain-public-interface and test-ownership guards remain separate, narrower checks. The domain guard was corrected so it validates the Level 10 process entry point and Windows host instead of a deleted root source path.

## 6. Compatibility and archive classification

A path-name scan found historical/compatibility-labelled artifacts inside their owning Levels. They are not root-level product systems, and the label alone is not sufficient evidence that a file is an expired runtime shim:

- Configuration's `Tests/Legacy/Archive/` sources are explicitly documented as uncompiled historical regression evidence for the removed `GPlatform::Core` facade; the owner README maps each archived test to active Level 1 coverage.
- EngineRuntime's `Tests/Legacy/Archive/` sources are likewise documented as uncompiled historical evidence with replacement coverage mapped to current Level 6/subsystem tests.
- `Configuration/Documentation/LEGACY_COMPATIBILITY.md` defines supported historical file-format reading, not a second runtime API. `ConfigurationMigration.hpp` is an active data migration contract.
- `EventBusFacadeCompatibilityTests.cpp` and `EngineRuntime/StandaloneEngine/tests/Core/ApiCompatibilityTests.cpp` exercise the current public API/facade contracts; they are tests, not compatibility implementation copies.

These artifacts were retained because their current documentation describes explicit historical-evidence or data-format compatibility roles. No deletion was made solely on filename heuristics. A time-bounded compatibility facade with an expired removal date must be removed at its owning system after checking active references and replacement tests. This static filename/content sample does not claim a complete semantic audit of every compatibility-related symbol in the repository.

## 7. Verification record and limits

The GitHub tree audit proves the exact tracked-path inventory at the audited commit and that the response was not truncated. The source changes in this commit add a configure-time guard, but **the guard has not yet been executed by a local CMake configure in this environment**. Consequently, this report does not claim a successful configure, build, CTest, install or package-export run.

No GitHub Actions or other workflow was triggered. The workflow files were only counted as repository metadata.

## 8. Acceptance status

- **Tracked root-path inventory:** passes the exact allowlist by static tree inspection.
- **Retired root trees:** absent by static tree inspection.
- **Configure-time guard implementation:** added, execution still needs local CMake verification.
- **Every product system has exactly one owner:** enforced structurally by requiring product files to reside under one numbered Level; deeper semantic duplicate-domain review remains a separate architecture audit.
- **Build/install/export validation:** not proven by this static inventory.
