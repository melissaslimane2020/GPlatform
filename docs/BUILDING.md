# Building GPlatform

## Requirements

- Windows 10 x64 or Windows 11 x64.
- Visual Studio 2022 with the **Desktop development with C++** workload.
- MSVC x64 compiler and linker.
- Windows 10/11 SDK (Direct3D 11 headers and libraries are provided by the SDK).
- CMake 3.25 or newer.

## Graphics backend

The editor viewport uses Direct3D 11. It creates a hardware D3D11 device first and falls back to the WARP software device if hardware device creation fails. The current renderer draws the active scene's ECS entities as a built-in colored cube mesh, applies each entity's Transform position/rotation/scale, and renders a world grid with colored X/Z axes, and supports left-drag orbit plus mouse-wheel zoom. The current implementation is a renderer foundation, not yet a complete production renderer: mesh import, materials, dynamic lighting, selection highlighting, and advanced render passes remain future work.

## Local configure and build

Run from a Visual Studio Developer PowerShell:

```powershell
cmake -S . -B build -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel --verbose
```

The application target is a native Windows GUI executable named `GPlatform.exe`. Because the target is declared in `src/CMakeLists.txt`, the Visual Studio multi-configuration generator places it at `build/src/Release/GPlatform.exe` or `build/src/Debug/GPlatform.exe`.

The target explicitly uses the static MSVC runtime (`/MT` for Release and `/MTd` for Debug). This avoids requiring the Visual C++ Redistributable on the destination computer. Windows system DLLs remain operating-system dependencies; they are supplied by supported Windows 10/11 installations and must not be copied from the build machine.

## Manual GitHub Actions build

The repository provides `.github/workflows/manual-windows-build.yml`. It is deliberately triggered only by `workflow_dispatch`; pushes and pull requests do not start it.

1. Open the repository on GitHub and select **Actions**.
2. Select **Manual Windows Build** and choose **Run workflow**.
3. Select `Release` for normal use (or `Debug` for debugging), and optionally enable warnings-as-errors.
4. Start the workflow manually and open its run after it finishes.
5. On success, download the `GPlatform-Portable-x64-Release` artifact. It contains `GPlatform-Portable-x64-Release.zip`; extract the ZIP and keep the complete `GPlatform-Portable-x64` folder together.
6. Run `Launch-GPlatform.cmd` or `GPlatform.exe` from the extracted folder. No installer or Visual C++ Redistributable installation is required.

The portable ZIP contains:
- `GPlatform.exe`: the editor executable, built with the static MSVC runtime.
- `Launch-GPlatform.cmd`: starts the editor with the portable folder as its working directory.
- `README.txt`: extraction and launch instructions.
- `DEPENDENCIES.txt`: runtime deployment notes.

The packaging stage inspects the executable imports with `dumpbin /dependents` and fails if a Visual C++ runtime DLL is still required. It also opens the generated ZIP and verifies that every required portable file is present before uploading the artifact. This ensures the uploaded artifact is a structured portable folder rather than a renamed standalone executable. It does not bundle Windows system DLLs, which are part of the operating system.

The workflow builds on a Windows Server 2022 runner with Visual Studio 2022 and CMake. The checkout step explicitly sets `GIT_DEFAULT_HASH=sha256` because the repository's Git server advertises SHA-256 object IDs; without a matching local object format, Git fails before checkout with `fatal: mismatched algorithms: client sha1; server sha256`. This setting is scoped to the workflow job and does not alter repository history. After checkout, `microsoft/setup-msbuild@v2` locates Visual Studio 2022 and adds MSBuild to the job's PATH. The diagnostic step probes tools safely and records missing optional executables rather than aborting before CMake can configure. It also locates `VsDevCmd.bat` to capture the MSVC compiler version in the x64 developer environment. Diagnostic initialization runs even when checkout or Visual Studio setup fails, and the final failure report identifies checkout, configuration, build, packaging, and upload stages. The packaging step uses the actual CMake target output location under `build/src/<Configuration>/GPlatform.exe` and records discovered executable paths if the expected output is missing. It does not create a branch, publish a GitHub Release, or run automatically on repository changes.

## Build diagnostics

The `GPlatform-build-diagnostics` artifact is uploaded even when checkout, configuration, compilation, or packaging fails. It includes the CMake configure/build console logs, verbose MSBuild output, an MSBuild binary log (`msbuild.binlog`), CMake cache and available CMake error/output logs, compiler/MSBuild/CMake version output, runner information, a build-file inventory, and the executable dependency report. Download and retain this artifact when reporting a failure; the binary log can be opened with MSBuild Structured Log Viewer.

The workflow also reports which stage failed (checkout, Visual Studio setup, configure, build, packaging, or upload). Compiler errors and warnings are retained in the logs with file paths and line numbers whenever the toolchain emits them.

## Configuration profiles

The engine loads one required profile from `Config/Profiles` in the application's working directory before applying the user's persisted configuration. The portable package includes all four profile files. The default is `Editor`; set the `GPLATFORM_PROFILE` environment variable to `Development`, `Production`, `Editor`, or `Player` to select another profile. Unknown names and missing or malformed profile files stop engine initialization instead of silently falling back.

The precedence is: engine defaults -> selected environment profile -> persisted user configuration. User configuration therefore overrides profile defaults without modifying the shipped profile file.

## Configuration migration

Persisted `Project.cfg` and the user configuration file are migrated before either layer is loaded. The migration marker is `configuration.version`; files without a marker are treated as version 1, and the current format is version 2. The built-in 1-to-2 migration renames the legacy renderer VSync, editor auto-save, auto-save interval, and worker-count keys while retaining unknown/plugin keys. If both a legacy key and its replacement exist, both values are retained rather than silently discarding either.

Each migration step is schema-validated before any file replacement. A successful migration first creates a non-overwriting `.pre-migration-v1.bak` backup (a numbered suffix is used if that backup already exists), writes a temporary file, and then replaces the original. A replacement failure triggers restoration from the backup. Malformed files, missing migration steps, invalid version markers, schema-invalid results, and files from a newer engine version stop initialization with diagnostics; they are not silently reset or downgraded. Reopening a file already at the current version is a no-op.

## Configuration security

Sensitive configuration keys are protected automatically when persisted. Keys containing
`secret`, `password`, `passwd`, `token`, `api_key`, `api-key`, `apikey`,
`access_key`, `private_key`, `credential`, or `connection_string` are encrypted
with Windows DPAPI for the current Windows user. The in-memory configuration API still
returns the plaintext value to the engine after a successful load; the on-disk value uses
a versioned `dpapi:v1:` envelope. A DPAPI value that cannot be decrypted for the current
Windows user causes the load to fail rather than being treated as plaintext.

Legacy plaintext secrets are upgraded to DPAPI envelopes on their first successful load.
The atomic rolling backup and named pre-migration backup encrypt sensitive values too.
Configuration snapshots and their rolling backups receive protected Windows DACLs granting
full access only to the current user, LocalSystem, and the local Administrators group;
the engine stops loading an existing configuration if it cannot apply the private ACL.
Validation diagnostics redact values for keys classified as sensitive.

This automatic classification is key-name based. New secret-bearing settings should use
descriptive names containing one of the markers above; do not put credentials in ordinary
keys or log values returned by `Configuration::Get`. DPAPI protection is scoped to the
Windows user profile and is not a cross-machine secret synchronization mechanism.

## Runtime logs

The editor logger writes to:

`%LOCALAPPDATA%\\GPlatform\\Logs\\editor.log`

If the log directory cannot be created, the application still starts and emits diagnostics through the Windows debugger output stream.

## Verification status

Run `48780926514` successfully checked out the repository, configured CMake, and compiled the Release executable with **0 warnings and 0 errors**. Packaging then failed only because the workflow looked in `build/Release/GPlatform.exe` instead of the actual target output path `build/src/Release/GPlatform.exe`. That path was corrected.

The latest changes now statically link the MSVC runtime, create a portable folder with a launcher and dependency notes, inspect imported runtime dependencies, and validate the ZIP contents before upload. These changes have been committed to `main`, but they have **not yet been verified by a new Windows workflow run**. Your next manual Release run is required to produce and validate the new portable ZIP artifact.


## Core tests

To build and run the opt-in core tests with Visual Studio 2022 and CMake:

```powershell
cmake -S . -B build -A x64 -DGPLATFORM_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The `GPlatform.JobSystem` test covers job results, queued-work draining, rejection after shutdown, restart, and exception propagation. The `GPlatform.CoreSystems` test covers typed event delivery/unsubscription, ECS entity/component notifications, scene activation/save/close events and serialization, arena and pool allocation, AssetRegistry-to-ResourceManager file loading and caching, asset type/size/timestamp discovery, OBJ triangulation, MTL material import, WIC bitmap decoding, typed texture loading and MTL diffuse texture dependencies, resource load/unload events, configuration save/load with default preservation, and Modeling Geometry Core primitive generation, topology validation, selection, transforms, and undo/redo.


The Core Systems test suite includes a scene save/load round-trip for a GUID-backed `ModelComponent`. The renderer's Direct3D 11 GPU path is Windows-only and is not exercised by the core test executable.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
