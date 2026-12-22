# GPlatform Repository Map — Agent Bootstrap

## Canonical repository

- Repository: `melissaslimane2020/GPlatform`
- Default branch: `main`
- Canonical architecture root: `Levels/`
- This document is a bootstrap map, not a substitute for a fresh recursive tree inspection.

## Initial observed baseline

- Baseline commit inspected during agent bootstrap: `4c3c42b2c05c856db535a8e0939676bffbcd80a8`
- Baseline date reported by GitHub commit metadata: 2026-12-22T19:58:04Z
- The repository is private and the connected GitHub identity matching its owner has administrative/push permissions.
- Root entries observed include `.github/`, `Levels/`, `CMakeLists.txt`, `README.md`, `cmake/`, `vcpkg.json`, and `vcpkg-configuration.json`.
- The recursive Git tree contained 2,669 entries at this baseline and was not marked truncated.
- No existing `AGENTS.md`, Copilot instruction file, or `.gplatform-agent/` path was found in that recursive tree before this bootstrap package was added.

These are historical baseline observations. Re-check current main before using them as present facts.

## Official architecture levels observed

| Level | Directory |
|---|---|
| 1 | `Levels/Level_1_Foundation/` |
| 2 | `Levels/Level_2_Project_Asset_Content_Management/` |
| 3 | `Levels/Level_3_3D_World_and_Scenes/` |
| 4 | `Levels/Level_4_3D_Content_Creation_and_Editing/` |
| 5 | `Levels/Level_5_Rendering_and_3D_Engine/` |
| 6 | `Levels/Level_6_Game_Runtime_and_Execution/` |
| 7 | `Levels/Level_7_Audio_Engine_and_Audio_Workstation/` |
| 8 | `Levels/Level_8_Video_Editing_Studio/` |
| 9 | `Levels/Level_9_Screen_Recording_and_Content_Creation/` |
| 10 | `Levels/Level_10_Studio_Interface_and_User_Experience/` |
| 11 | `Levels/Level_11_Control_Commands_and_Automation/` |

## Architecture governance documents

Read these before modifying level ownership, dependencies, or test placement:

- `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md`
- `Levels/TEST_OWNERSHIP.md`
- `Levels/CMake.md`

## Root build and dependency entry points

Inspect current contents before relying on them:

- `CMakeLists.txt`
- `vcpkg.json`
- `vcpkg-configuration.json`
- `cmake/`
- `.github/workflows/`

## Initial workflow inventory

Two workflow files were observed under `.github/workflows/` at the bootstrap baseline:

- `android-platform-readiness.yml`
- `manual-windows-build.yml`

Both inspected workflow definitions declared `workflow_dispatch` as their trigger. No push trigger was observed in those two files at the baseline. This does not guarantee future workflows or edits remain manual-only. Re-list and inspect every workflow before each push. Never invoke an Actions API or tool.

## Fresh inventory procedure

At the start of every task:
1. Read `refs/heads/main` and record its commit SHA.
2. Fetch the recursive Git tree for that SHA; check whether the result is truncated.
3. Enumerate all 11 level directories and their direct system directories.
4. Read ownership, runtime contract, test ownership, and build documents relevant to the task.
5. Locate actual public headers, implementations, tests, CMake targets, and consumers.
6. Search for duplicate implementations and stale paths before adding new files.
7. Re-read changed files and the remote head after delivery.

Do not maintain a hard-coded system count here. Derive it from the current tree and record the query/commit used.

## Domain-specific context to preserve

- Level 1 foundation systems provide lower-level capabilities to higher levels; inspect actual ownership contracts before introducing dependencies.
- Core runtime ownership must remain singular; avoid parallel runtime implementations.
- Memory/resource allocation must respect the authoritative resource governance and lifetime contracts.
- Event delivery, retry, journaling, replay, and distributed state must be integrated through real paths, not just named components.
- Creator Studio and Audio Mixer are separate visual workspaces. Service calls may cross the boundary, but UI composition and accidental shared state are forbidden.
- Audio/video pipelines must preserve timeline semantics, synchronization, and actual codec/muxer behavior; never claim export success without validating produced media.

## Map freshness

This file intentionally records only a verified bootstrap snapshot. It is not an always-current index. Update it only when a new inventory is actually performed and cite the exact main SHA used.
