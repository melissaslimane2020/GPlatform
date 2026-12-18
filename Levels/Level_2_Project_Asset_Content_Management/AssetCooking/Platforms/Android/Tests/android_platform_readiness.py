#!/usr/bin/env python3
"""Evidence-based Android platform gap report. Static checks never imply device readiness."""
import argparse
import hashlib
import json
import os
from pathlib import Path


def action_status(value):
    """Normalize GitHub Actions step outcomes for the readiness report."""
    return {
        "SUCCESS": "PASS",
        "FAILURE": "FAIL",
        "CANCELLED": "NOT RUN",
        "SKIPPED": "NOT RUN",
    }.get(str(value).upper(), str(value).upper())


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--repo-root", type=Path, default=Path.cwd())
    p.add_argument("--output-dir", type=Path, required=True)
    p.add_argument("--sdk-setup-status", default="NOT RUN")
    p.add_argument("--sdk-packages-status", default="NOT RUN")
    p.add_argument("--tests-status", default="NOT RUN")
    p.add_argument("--native-build-status", default="NOT RUN")
    p.add_argument("--android-build-status", default="NOT RUN")
    p.add_argument("--device-smoke-status", default="NOT RUN")
    p.add_argument("--miniaudio-include", type=Path, help="Verified include directory supplied by the dependency manager.")
    p.add_argument("--toolchain-report", type=Path)
    a = p.parse_args()
    root, out = a.repo_root.resolve(), a.output_dir.resolve()
    out.mkdir(parents=True, exist_ok=True)
    rows = []

    def add(area, name, status, evidence, fix=""):
        rows.append(dict(area=area, name=name, status=status.upper(), evidence=evidence, remediation=fix))

    add("SDK bootstrap", "Android SDK command-line tools setup", action_status(a.sdk_setup_status),
        f"GitHub Actions step outcome: {a.sdk_setup_status}.",
        "Repair Android SDK command-line tools setup; verify the action no longer requests the removed legacy tools package."
        if action_status(a.sdk_setup_status) == "FAIL" else "")
    add("SDK bootstrap", "Locked Android SDK package installation", action_status(a.sdk_packages_status),
        f"GitHub Actions step outcome: {a.sdk_packages_status}.",
        "Install the locked platform, build-tools, NDK and CMake packages with sdkmanager."
        if action_status(a.sdk_packages_status) == "FAIL" else "")

    lock_path = "Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/toolchain/android-toolchain.lock.json"
    try:
        lock = json.loads((root / lock_path).read_text(encoding="utf-8"))
        add("Toolchain contract", "Version lock", "PASS",
            f"JDK {lock['jdk']['version']}; Gradle {lock['gradle']['version']}; AGP {lock['agp']['version']}; NDK {lock['ndk']['version']}; CMake {lock['cmake']['version']}.")
    except (OSError, ValueError, KeyError, TypeError) as exc:
        lock = {}
        add("Toolchain contract", "Version lock", "FAIL", str(exc), "Repair the version lock and its schema.")

    if a.toolchain_report and a.toolchain_report.is_file():
        try:
            report = json.loads(a.toolchain_report.read_text(encoding="utf-8"))
            for c in report.get("components", []):
                add("Installed toolchain", c.get("name", "unknown"), c.get("status", "NOT RUN"),
                    f"Required={c.get('requiredVersion')}; detected={c.get('detectedVersion')}; path={c.get('resolvedPath') or 'unresolved'}.",
                    c.get("remediation", ""))
        except (OSError, ValueError) as exc:
            add("Installed toolchain", "Resolver report", "FAIL", str(exc))
    else:
        add("Installed toolchain", "Resolver report", "NOT RUN", "No resolver JSON was supplied.")

    add("Automated tests", "Android Python test suite", a.tests_status,
        "Status captured from unittest discovery; test source files are not execution evidence.",
        "Fix failing tests and rerun the manual workflow." if a.tests_status.upper() == "FAIL" else "")
    add("Native build", "NDK native target build", a.native_build_status,
        "Only currently declared native targets are tested; this does not establish a complete game runtime.",
        "Supply the approved miniaudio.h dependency and resolve NDK/CMake errors." if a.native_build_status.upper() in ("FAIL", "BLOCKED") else "")

    cmake_path = "Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/CMakeLists.txt"
    cmake = (root / cmake_path).read_text(encoding="utf-8", errors="replace") if (root / cmake_path).is_file() else ""
    add("Game runtime", "Concrete Level 6 game-session runtime",
        "BLOCKED" if "add_library(GPlatformAndroidHostCoordinator INTERFACE)" in cmake else "NOT RUN",
        "Current Android native graph exposes HostCoordinator as an interface contract and does not declare libgplatform_runtime.so.",
        "Implement a concrete Level 6 session adapter, scene startup path and runtime shared library.")

    renderer_path = "Levels/Level_5_Rendering_and_3D_Engine/VulkanBackend/AndroidGraphicsBackend.cpp"
    renderer = (root / renderer_path).read_text(encoding="utf-8", errors="replace") if (root / renderer_path).is_file() else ""
    symbols = ("vkCreateGraphicsPipelines", "vkCmdDraw", "vkCreateRenderPass", "vkCmdBeginRendering", "vkCreateImageView")
    missing = [s for s in symbols if s not in renderer]
    add("Rendering", "Vulkan 3D draw pipeline", "BLOCKED" if missing else "NOT RUN",
        "Missing implementation markers: " + ", ".join(missing) if missing else "Static markers exist; rendered output has not been verified.",
        "Implement graphics pipelines, render targets, mesh/material/texture binding and draw submission; add device image tests." if missing else "Verify real scene rendering on emulator and physical devices.")

    input_path = root / "include/GPlatform/Input/InputSystem.hpp"
    input_text = input_path.read_text(encoding="utf-8", errors="replace") if input_path.is_file() else ""
    input_hits = [s for s in ("Windows.h", "WM_KEYDOWN", "WM_MOUSE") if s in input_text]
    add("Input", "Android input reaches game input system", "BLOCKED" if input_hits else "NOT RUN",
        "Windows-only markers remain: " + ", ".join(input_hits) if input_hits else "No known Win32 marker found by limited scan.",
        "Separate platform-neutral input events from Win32 adapters and route Android key/touch events into the game input system.")

    scene_path = root / "Levels/Level_3_3D_World_and_Scenes/WorldPersistence/src/Scene/SceneSerializer.cpp"
    scene_text = scene_path.read_text(encoding="utf-8", errors="replace") if scene_path.is_file() else ""
    scene_hits = [s for s in ("Windows.h", "WideCharToMultiByte", "MultiByteToWideChar", "MoveFileExW") if s in scene_text]
    add("Scene and assets", "Android-portable scene serializer", "BLOCKED" if scene_hits else "NOT RUN",
        "Windows API dependencies remain: " + ", ".join(scene_hits) if scene_hits else "No known Windows API marker found by limited scan.",
        "Move path, file and encoding operations behind portable interfaces; implement Android storage-backed scene loading.")

    template = root / "Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate"
    wrapper = template / "gradle/wrapper/gradle-wrapper.jar"
    add("Gradle project", "Gradle Wrapper JAR in source template", "PASS" if wrapper.is_file() else "NOT RUN",
        "Wrapper JAR is committed." if wrapper.is_file() else "Template intentionally omits the binary JAR; exporter bootstraps it from the official pinned URL or verified cache.",
        "Generate a real export and verify the bootstrapped Wrapper with gradlew --version, Gradle sync and build." if not wrapper.is_file() else "")
    add("Packaging", "Generated Android APK build", a.android_build_status,
        "Status captured from the real Gradle assembleDebug task in the explicitly selected exported Android project.",
        "Provide a complete generated Android project and resolve Gradle, manifest, native-library and packaging errors."
        if a.android_build_status.upper() != "PASS" else "")

    studio = [
        "Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/AndroidExportProcessBridge.cpp",
        "Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/AndroidPerformanceWindow.cpp",
        "Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/AndroidShaderCompilerWindow.cpp",
    ]
    missing_studio = [s for s in studio if not (root / s).is_file()]
    add("Studio integration", "Level 10 Android integration sources", "FAIL" if missing_studio else "PASS",
        "Missing: " + ", ".join(missing_studio) if missing_studio else "Expected editor integration source files exist; interactive end-to-end operation is not proven.",
        "Restore missing sources and verify CMake registration and real editor actions.")

    miniaudio_header = (a.miniaudio_include.expanduser().resolve() / "miniaudio.h") if a.miniaudio_include else None
    if miniaudio_header is None or not miniaudio_header.is_file():
        repository_candidates = list(root.rglob("miniaudio.h"))
        miniaudio_header = repository_candidates[0] if repository_candidates else None
    if miniaudio_header and miniaudio_header.is_file():
        miniaudio_digest = hashlib.sha256(miniaudio_header.read_bytes()).hexdigest()
        miniaudio_evidence = f"Verified header: {miniaudio_header}; sizeBytes={miniaudio_header.stat().st_size}; sha256={miniaudio_digest}."
        miniaudio_status = "PASS"
    else:
        miniaudio_evidence = "No miniaudio.h was found in the repository or the dependency-manager include directory."
        miniaudio_status = "BLOCKED"
    add("Native dependencies", "miniaudio.h", miniaudio_status, miniaudio_evidence,
        "Install the repository-declared miniaudio dependency and pass its verified include directory; do not download an unpinned single-header copy."
        if miniaudio_status == "BLOCKED" else "")
    add("Device validation", "Android emulator install/launch/runtime smoke test", a.device_smoke_status,
        "Status captured only after installing the real APK on an Android emulator and observing both the first presented surface frame and the Level 6 runtime-ready marker.",
        "A real exported APK containing libgplatform_runtime.so is required; then resolve install, launch, lifecycle, rendering and runtime initialization failures."
        if a.device_smoke_status.upper() != "PASS" else "")
    add("Performance", "CPU/GPU/RAM/thermal profiling", "NOT RUN",
        "No Android Studio Profiler or GPU profiling session was captured.",
        "Capture repeatable profiler sessions on representative physical devices.")
    add("Release", "APK/AAB publication readiness", "BLOCKED",
        "A complete game runtime and device smoke test are not established.",
        "Do not publish until runtime, rendering, input, assets, audio, signing, symbols and device acceptance pass.")

    counts = {}
    for row in rows:
        counts[row["status"]] = counts.get(row["status"], 0) + 1
    result = {
        "schema": "gplatform.android-platform-readiness.v1",
        "sourceRevision": os.environ.get("GITHUB_SHA", "local"),
        "workflowRun": os.environ.get("GITHUB_RUN_ID"),
        "summary": counts, "records": rows,
        "policy": {"diagnosticOnly": True, "automaticTriggers": False,
                   "deviceReadinessClaimed": False, "releaseReadinessClaimed": False}
    }
    (out / "android-platform-readiness.json").write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    lines = ["# GPlatform Android Platform Readiness", "",
             f"- Source revision: {result['sourceRevision']}",
             "- Scope: diagnostic only; not a playable-game or release certification.",
             "- Summary: " + ", ".join(f"{k}={v}" for k, v in sorted(counts.items())), "",
             "| Area | Check | Status | Evidence | Remediation |",
             "|---|---|---|---|---|"]
    for row in rows:
        values = [str(row[k]).replace("|", "\\|").replace("\n", " ") for k in ("area", "name", "status", "evidence", "remediation")]
        lines.append("| " + " | ".join(values) + " |")
    lines += ["", "PASS applies only to the named check. BLOCKED means a known prerequisite or implementation gap prevents acceptance. NOT RUN is not a pass.",
              "This workflow does not create placeholder runtimes, manifests, scenes or APKs to make checks appear green.", ""]
    (out / "android-platform-readiness.md").write_text("\n".join(lines), encoding="utf-8")
    print(json.dumps({"summary": counts, "report": str(out / "android-platform-readiness.md")}, indent=2))
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
