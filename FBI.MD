# FBI.MD
# GPlatform repository forensic inventory and external ownership baseline

**Repository:** https://github.com/melissaslimane2020/GPlatform  
**Branch:** main  
**Inventory snapshot HEAD:** 495b511b8bef668f574ccb129b465eed58659cf4  
**Inventory snapshot Tree SHA:** dcde7124e7ca3b6416db82d3a4e7b72ea2a43386  
**Snapshot date:** 2026-12-21  
**Method:** complete recursive Git tree (truncated=false), full root CMake inspection, RuntimeBuild CMake inspection, root guard/package-template inspection, and review of root documentation, workflow and dependency manifests.

## 1. Immutable inventory

| Metric | Result |
|---|---:|
| Recursive tree entries | 2,180 |
| Tracked files | 1,389 |
| Files under Levels/ | 1,373 |
| Files outside Levels/ | 16 |
| CMakeLists/CMake script files | 118 |
| Root CMake add_subdirectory declarations | 42 |
| Root CMake add_executable declarations | 59 |
| Root CMake add_library declarations | 4 |
| Root CMake add_test registrations | 63 |
| Root CMake literal Level source references | 64 |

The recursive tree response was not truncated. The 16 external files are the entire tracked outside-Levels inventory at the snapshot. .git/ is Git metadata and is not a tracked tree entry.

## 2. Complete outside-Levels inventory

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

Every file above has a row in ARCHITECTURE_BASELINE_2026-12-21.md identifying its current role, final owner, consumers, target/test/document links and migration decision. There are no unclassified outside-Levels files in the tracked snapshot.

## 3. Findings

### 3.1 Root paths

- Tracked root directories outside Levels are only .github/ and cmake/.
- Retired root product trees src/, include/, tests/Core/ and Config/ are absent.
- Root allowlist and executable guard exist, but the map confirms that the root build file still owns declarations that should be owned by Level CMake files.

### 3.2 Build metadata ownership debt

The root CMakeLists.txt is not yet a pure coordinator:

- 59 add_executable() declarations and 63 add_test() registrations remain in the root file, although the test sources are physically under Levels.
- 4 add_library() declarations remain there. In particular, GPlatformLevel1DependencyGraphAdapters is a Level 1 DependencyGraph target and GPlatformSceneCommandProcessorTestSupport is Level 3 SceneManager test support; their declarations should move to those owners.
- 42 Level subdirectory inclusions and 64 literal Level source references were recorded.
- Runtime aggregate wiring and package install/export are distinct from system source ownership. Level 6 RuntimeBuild/CMakeLists.txt owns runtime object aggregation and GPlatformRuntime package install/export generation; it consumes cmake/GPlatformRuntimeConfig.cmake.in.

### 3.3 Directly established dependency edges

- Root CMake invokes cmake/VerifyRepositoryLayout.cmake during configure.
- Root CMake registers cmake/VerifyDomainPublicInterfaceOwnership.cmake and cmake/VerifyTestOwnership.cmake as CTest checks.
- Root CMake includes Level targets and links Level-owned targets into the aggregate runtime; it also declares system test executables using Level-owned sources.
- Level 6 RuntimeBuild includes Level-owned runtime components, declares runtime tests, installs public headers and exports GPlatformRuntimeTargets.cmake; it configures the installed package from cmake/GPlatformRuntimeConfig.cmake.in.
- The two manual workflow files consume root build/dependency configuration and Level-owned Windows/Android inputs. Neither was executed.
- REPOSITORY_ROOT_ALLOWLIST.md documents the same exact root-path exception contract enforced by cmake/VerifyRepositoryLayout.cmake.

## 4. Ownership status

**Outside-file ownership classification:** complete for the 16 tracked files at this snapshot. No external file has unknown structural ownership.

**Product ownership:** no product implementation source or public header was found in the 16-file external inventory. However, root CMake currently owns build declarations for Level-owned test and support targets. The final owners are their source-owning systems, as detailed in the architecture baseline.

**Semantic uniqueness:** not proven merely by this path inventory. Duplicate behavior or public APIs inside Levels require separate system-by-system contract and symbol review.

## 5. Include and documentation reference coverage

Inspected in this audit:
- the complete root CMakeLists.txt (all 928 lines);
- Level 6 RuntimeBuild/CMakeLists.txt;
- VerifyRepositoryLayout.cmake, VerifyDomainPublicInterfaceOwnership.cmake, VerifyTestOwnership.cmake;
- the runtime package config template;
- both workflow YAML files, both vcpkg manifests, root allowlist, README, architecture baseline and migration plan.

This proves the listed direct CMake/target/package/workflow/document dependencies. It does not prove a lexical scan of every C/C++ #include directive across all 1,389 files or every path mention in all Level documentation/examples/scripts. The current connector session did not provide a local checkout or bulk blob-reading facility for that full scan. Those scans remain open and must be completed before any file with an unresolved reference is moved or deleted.

## 6. Build/test baseline

No local CMake configure, build or CTest baseline could be executed: no local checkout or configured Windows/MSVC toolchain is mounted in this session. No GitHub Actions or other workflow was triggered. This is a static Git/CMake ownership baseline, not a successful build report.

## 7. Migration gate

No product file, public interface, test, system directory or compatibility file was moved or deleted for this baseline. The next phase must:

1. Move each root-declared test/support target into its owning system CMake file without changing test behavior.
2. Extract repository-wide C/C++ include references and documentation/example/script path references.
3. Verify every CMake source path and target link against the snapshot tree.
4. Establish configure/build/CTest evidence in the supported Windows/MSVC environment.
5. Only then remove or relocate files whose complete consumer map and replacement coverage are proven.

Do not treat the 16-file allowlist pass as proof that all target declarations or semantic system ownership are already correct.
