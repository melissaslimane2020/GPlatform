# Repository-root allowlist and ownership boundary

**Normative rule:** product systems, implementation sources, public C/C++ interfaces, tests and system-local build metadata belong to exactly one numbered directory under `Levels/Level_<number>_<name>/`. The repository root coordinates the build and carries only the explicitly listed support artifacts below.

## Allowed root directories

| Path | Reason for exception | Ownership boundary |
|---|---|---|
| `.git/` | Git's internal repository metadata. | Tooling metadata, never product code. |
| `.github/workflows/` | Repository automation definitions. | CI/automation only; workflows remain manually triggered by the repository owner. |
| `cmake/` | Cross-cutting repository-level CMake verification and installed package-config template. | Build governance/package metadata only; no product implementation. |
| `Levels/` | Canonical product/system tree. | Every product system has one numbered Level owner. |

No other root directory is permitted.

## Allowed root files

| Path | Reason for exception |
|---|---|
| `.gitattributes`, `.gitignore` | Git behavior and repository hygiene. |
| `CMakeLists.txt` | Top-level build coordinator: project/toolchain policy, ordered owner inclusion, options and package orchestration. It must not become a source/header owner. |
| `README.md` | Product entry-point documentation. |
| `ARCHITECTURE_BASELINE_2026-12-21.md`, `real.md` | Architecture and project-level planning records, not implementation. |
| `FBI.MD` | Current forensic inventory and evidence report. |
| `vcpkg.json`, `vcpkg-configuration.json` | Reproducible third-party dependency manifests. |
| `.github/workflows/android-platform-readiness.yml`, `.github/workflows/manual-windows-build.yml` | Explicit automation definitions. They are not executed by repository-layout verification. |
| `cmake/GPlatformRuntimeConfig.cmake.in` | Installed CMake package-config template. |
| `cmake/VerifyDomainPublicInterfaceOwnership.cmake`, `cmake/VerifyTestOwnership.cmake`, `cmake/VerifyRepositoryLayout.cmake` | Static architecture and repository-layout guards. |

Adding a root file or directory requires updating this document and the executable allowlist together. A product system cannot be exempted by adding it to the list.

## Enforced invariants

1. No product implementation, public header, test suite or system directory may live outside its numbered Level owner.
2. A tracked file below `Levels/` must be inside exactly one `Levels/Level_<number>_<name>/` tree, except this directory's top-level Markdown ownership contract.
3. Root `src/`, `include/`, `tests/Core/` and `Config/` are retired and forbidden.
4. Build metadata cannot refer to retired source, include, test or configuration paths.
5. Public API declarations remain inside their owning system's `Public/` or `include/` directory. Stable namespaces do not justify duplicate publication trees.
6. Repository-root CMake is orchestration and policy only. Product sources are declared by their owning system CMake files.
7. System directories are immediate children of a numbered Level; duplicate system directory names across Levels are rejected by the guard. Semantic domain ownership remains governed by `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` and each system's contract.\n8. `.github/workflows/` files are inventoried as allowed automation metadata only. The guard never invokes them.

The machine-enforced contract is `cmake/VerifyRepositoryLayout.cmake`, executed during every normal CMake configure before product targets are added.
