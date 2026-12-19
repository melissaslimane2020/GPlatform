#!/usr/bin/env python3
"""Host-side Android GPU profiling session orchestration for GPlatform.

AGI remains an optional developer workstation tool. This module never embeds
AGI in an APK, assumes undocumented AGI command-line flags, or treats ADB
visibility as proof that a GPU driver is capture-compatible.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import uuid
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

from gplatform_android_schema import validate_instance
from gplatform_android_adb import (
    AdbError, _adb, _toolchain_adb, device_details, list_devices, PACKAGE_RE,
)

SCHEMA = "gplatform.android-gpu-profile-session.v1"
SETTING_KEYS = (
    "enable_gpu_debug_layers",
    "gpu_debug_app",
    "gpu_debug_layer_app",
    "gpu_debug_layers",
)
AGI_ABI_PACKAGE = "com.google.android.gapid"
MAX_SETTINGS_VALUE = 512


class ProfilingError(RuntimeError):
    def __init__(self, code: str, message: str, stage: str = "profiling"):
        super().__init__(message)
        self.code, self.stage = code, stage


def utc_now() -> str:
    return datetime.now(timezone.utc).isoformat()


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def atomic_json(path: Path, value: dict[str, Any]) -> None:
    if value.get("schema") == SCHEMA:
        validate_instance(value, "gplatform-android-gpu-profile-session.v1.schema.json", "Android GPU profile session")
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp-" + uuid.uuid4().hex)
    try:
        with temporary.open("w", encoding="utf-8", newline="\n") as stream:
            json.dump(value, stream, indent=2, ensure_ascii=False)
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
    finally:
        try:
            temporary.unlink()
        except FileNotFoundError:
            pass


def load_session(path: Path) -> dict[str, Any]:
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ProfilingError("SessionUnreadable", f"Cannot read profiling session: {exc}") from exc
    if not isinstance(value, dict) or value.get("schema") != SCHEMA:
        raise ProfilingError("SessionSchemaInvalid", "Unsupported GPU profiling session schema.")
    return value


def resolve_agi(explicit_path: Path | None, supplied_version: str | None = None) -> dict[str, Any]:
    host_os = platform.system()
    if host_os not in ("Windows", "Darwin", "Linux"):
        return {"status": "UnsupportedHost", "path": None, "version": None,
                "versionStatus": "unknown", "sha256": None,
                "host": {"os": host_os, "architecture": platform.machine()},
                "remediation": "AGI host support is limited to Windows, macOS and Linux."}
    candidates: list[Path] = []
    if explicit_path is not None:
        candidates.append(explicit_path.expanduser())
    else:
        names = ("agi.exe", "agi", "gapid.exe", "gapid") if os.name == "nt" else ("agi", "gapid")
        for name in names:
            found = shutil.which(name)
            if found:
                candidates.append(Path(found))
        if platform.system() == "Darwin":
            candidates.extend((
                Path("/Applications/AndroidGPUInspector.app/Contents/MacOS/agi"),
                Path("/Applications/AndroidGPUInspector.app/Contents/MacOS/gapid"),
            ))
    executable = next((p.resolve() for p in candidates if p.is_file()), None)
    if executable is None:
        return {
            "status": "ToolMissing", "path": None, "version": None,
            "versionStatus": "unknown", "sha256": None,
            "host": {"os": platform.system(), "architecture": platform.machine()},
            "remediation": "Install Android GPU Inspector from the official Android developer site, then provide its executable path.",
        }
    if os.name != "nt" and not os.access(executable, os.X_OK):
        return {
            "status": "PermissionDenied", "path": str(executable), "version": None,
            "versionStatus": "unknown", "sha256": None,
            "host": {"os": platform.system(), "architecture": platform.machine()},
            "remediation": "Grant execute permission to the AGI application without changing global PATH or system policy.",
        }
    if supplied_version and (len(supplied_version) > 80 or not re.fullmatch(r"[A-Za-z0-9._+ -]+", supplied_version)):
        raise ProfilingError("InvalidAgVersion", "AGI version must be a short, printable package/build identifier.")
    return {
        "status": "Available", "path": str(executable),
        "version": supplied_version, "versionStatus": "developer-supplied" if supplied_version else "VersionUnknown",
        "sha256": sha256_file(executable),
        "sizeBytes": executable.stat().st_size,
        "host": {"os": platform.system(), "architecture": platform.machine()},
        "provenance": "explicit-path" if explicit_path else "host-path-discovery",
    }


def _read_setting(adb: Path, serial: str, key: str) -> str | None:
    result = _adb(adb, serial, "shell", "settings", "get", "global", key, timeout=12)
    value = result.stdout.strip()
    if value in ("", "null"):
        return None
    if len(value) > MAX_SETTINGS_VALUE:
        raise ProfilingError("DeviceSettingTooLarge", f"Device setting {key} exceeds the safety limit.")
    return value


def _write_setting(adb: Path, serial: str, key: str, value: str | None) -> None:
    if value is None:
        _adb(adb, serial, "shell", "settings", "delete", "global", key, timeout=12)
    else:
        if len(value) > MAX_SETTINGS_VALUE or any(c in value for c in "\r\n\0"):
            raise ProfilingError("InvalidDeviceSetting", f"Unsafe value for device setting {key}.")
        _adb(adb, serial, "shell", "settings", "put", "global", key, value, timeout=12)


def restore_owned_settings(adb: Path, serial: str, session: dict[str, Any]) -> dict[str, str]:
    """Restore only values still equal to those written by this session."""
    restored: dict[str, str] = {}
    conflicts: dict[str, str] = {}
    for key, record in session.get("deviceSettings", {}).items():
        current = _read_setting(adb, serial, key)
        if current != record.get("written"):
            conflicts[key] = "changed-after-session; left untouched"
            continue
        _write_setting(adb, serial, key, record.get("previous"))
        restored[key] = "restored"
    session["cleanup"] = {
        "finishedAtUtc": utc_now(), "restored": restored, "conflicts": conflicts,
        "status": "complete" if not conflicts else "partial-conflict",
    }
    return {**restored, **conflicts}


def _device_gpu_metadata(adb: Path, serial: str) -> dict[str, str | None]:
    keys = (
        "ro.hardware.vulkan", "ro.hardware.egl", "ro.gfx.driver.0",
        "ro.product.board", "ro.board.platform", "ro.hardware",
    )
    values: dict[str, str | None] = {}
    for key in keys:
        value = _adb(adb, serial, "shell", "getprop", key, timeout=12).stdout.strip()
        values[key] = value or None
    try:
        surface = _adb(adb, serial, "shell", "dumpsys", "SurfaceFlinger", timeout=25,
                       check=False, max_output=2 * 1024 * 1024)
        renderer = re.search(r"(?im)^\s*GLES:\s*(.+)$", surface.stdout)
        values["surfaceFlingerGles"] = renderer.group(1).strip()[:512] if renderer else None
    except AdbError:
        values["surfaceFlingerGles"] = None
    return values


def preflight(project_dir: Path | None, serial: str, package: str,
              agi_path: Path | None, agi_version: str | None = None,
              expected_min_sdk: int | None = None) -> dict[str, Any]:
    if not re.fullmatch(r"[A-Za-z0-9._:-]{1,160}", serial or ""):
        raise ProfilingError("InvalidDeviceSerial", "A single explicit ADB serial is required.", "preflight")
    if not PACKAGE_RE.fullmatch(package or ""):
        raise ProfilingError("InvalidPackageId", "Android application ID is invalid.", "preflight")
    adb, adb_component = _toolchain_adb(project_dir)
    inventory = list_devices(adb)
    matches = [item for item in inventory if item["serial"] == serial]
    if len(matches) != 1:
        raise ProfilingError("DeviceNotFound", "The explicitly selected serial is not present in adb devices -l.", "preflight")
    if matches[0].get("state") != "device":
        state = matches[0].get("state")
        code = "DeviceUnauthorized" if state == "unauthorized" else "DeviceOffline"
        raise ProfilingError(code, f"Selected device is not authorized and online (state={state}).", "preflight")
    device = device_details(adb, serial)
    if device["apiLevel"] < 30:
        raise ProfilingError("DeviceApiUnsupported", "AGI profiling requires Android 11 / API 30 or newer.", "preflight")
    if expected_min_sdk is not None and device["apiLevel"] < expected_min_sdk:
        raise ProfilingError("DeviceApiTooLow", f"Device API {device['apiLevel']} is below Profile APK minSdk {expected_min_sdk}.", "preflight")
    package_path = _adb(adb, serial, "shell", "pm", "path", package, timeout=15, check=False)
    if package_path.returncode != 0 or "package:" not in package_path.stdout:
        raise ProfilingError("ApplicationNotInstalled", f"Package {package} is not installed on the selected device.", "preflight")
    debuggable = _adb(adb, serial, "shell", "run-as", package, "id", timeout=15, check=False)
    if debuggable.returncode != 0 or "uid=" not in debuggable.stdout:
        raise ProfilingError("ProfileBuildNotDebuggable", "AGI profiling requires an installed debuggable Profile build; run-as could not enter the selected package.", "preflight")
    agi = resolve_agi(agi_path, agi_version)
    if agi["status"] != "Available":
        raise ProfilingError(agi["status"], agi["remediation"], "resolving-agi")
    gpu = _device_gpu_metadata(adb, serial)
    device.pop("serial", None)  # Keep raw USB identifiers out of the shareable session manifest.
    return {
        "status": "PreflightPassedDriverValidationPending",
        "adb": {"path": str(adb), "version": adb_component.get("detectedVersion") if adb_component else None},
        "device": {**device, "gpu": gpu, "serialRef": hashlib.sha256(serial.encode()).hexdigest()[:16]},
        "application": {"packageName": package, "installed": True},
        "agi": agi,
        "driverValidation": {
            "status": "not-performed",
            "reason": "AGI's device/driver compatibility validation must be completed in the AGI UI; ADB metadata is not proof of capture support.",
        },
        "captureReady": False,
    }


def _load_profile_build_report(path: Path, package: str) -> dict[str, Any]:
    report_path = path.expanduser().resolve()
    try:
        report = json.loads(report_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ProfilingError("BuildReportUnreadable", f"Cannot read verified Profile build report: {exc}") from exc
    if not isinstance(report, dict) or report.get("schema") != "gplatform.android-build-report.v1" or report.get("status") != "verified":
        raise ProfilingError("BuildReportUnverified", "A verified GPlatform Android build report is required.")
    if report.get("variant") != "profile" or report.get("artifactKind") != "apk":
        raise ProfilingError("ProfileBuildRequired", "Profiling requires a verified Profile APK build report.")
    build_id, export_id = report.get("buildId"), report.get("exportId")
    revision = report.get("sourceRevision")
    if not isinstance(build_id, str) or not re.fullmatch(r"[0-9a-f]{24}", build_id):
        raise ProfilingError("BuildIdentityInvalid", "Profile build report has no valid buildId.")
    if not isinstance(export_id, str) or not export_id.strip():
        raise ProfilingError("ExportIdentityInvalid", "Profile build report has no exportId.")
    if not isinstance(revision, str) or not re.fullmatch(r"[0-9a-fA-F]{40}|[0-9a-fA-F]{64}", revision):
        raise ProfilingError("SourceRevisionInvalid", "Profile build report must bind a 40- or 64-character Git revision.")
    artifact = report.get("artifact")
    if not isinstance(artifact, dict) or artifact.get("kind") != "apk":
        raise ProfilingError("BuildReportArtifactMissing", "Profile build report has no APK artifact.")
    policy = artifact.get("manifestPolicy")
    if not isinstance(policy, dict) or policy.get("applicationId") != package or policy.get("debuggable") is not True:
        raise ProfilingError("ProfileManifestPolicyMismatch", "Profile APK package ID must match and its final manifest must be debuggable.")
    min_sdk, target_sdk = policy.get("minSdk"), policy.get("targetSdk")
    if not isinstance(min_sdk, int) or not isinstance(target_sdk, int) or min_sdk < 1 or target_sdk < min_sdk:
        raise ProfilingError("ProfileSdkPolicyInvalid", "Profile APK minSdk/targetSdk policy is invalid.")
    artifact_path = Path(str(artifact.get("path", ""))).expanduser().resolve()
    expected_hash = artifact.get("sha256")
    expected_size = artifact.get("sizeBytes")
    if not artifact_path.is_file() or not isinstance(expected_hash, str) or not re.fullmatch(r"[0-9a-f]{64}", expected_hash):
        raise ProfilingError("ProfileArtifactMissing", "Profile APK path or SHA-256 is invalid.")
    if sha256_file(artifact_path) != expected_hash or artifact_path.stat().st_size != expected_size:
        raise ProfilingError("ProfileArtifactIntegrityMismatch", "Profile APK no longer matches the verified build report hash/size.")
    return {
        "buildId": build_id, "exportId": export_id, "sourceRevision": revision.lower(),
        "artifactSha256": expected_hash, "artifactSizeBytes": expected_size,
        "buildReportSha256": sha256_file(report_path), "minSdk": min_sdk, "targetSdk": target_sdk, "applicationId": package,
    }


def _load_deployment_report(path: Path, serial: str, package: str,
                            build_identity: dict[str, Any]) -> dict[str, Any]:
    report_path = path.expanduser().resolve()
    try:
        report = json.loads(report_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ProfilingError("DeploymentReportUnreadable", f"Cannot read Android deployment report: {exc}") from exc
    if not isinstance(report, dict) or report.get("schemaVersion") != 1:
        raise ProfilingError("DeploymentReportInvalid", "Unsupported Android deployment report schema.")
    if report.get("status") != "runtime-ready":
        raise ProfilingError("RuntimeNotReady", "Deployment report must prove the Profile app emitted first-frame and runtime-ready markers.")
    expected_serial_ref = hashlib.sha256(serial.encode()).hexdigest()[:16]
    device = report.get("device")
    if not isinstance(device, dict) or device.get("serialRef") != expected_serial_ref:
        raise ProfilingError("DeploymentDeviceMismatch", "Deployment report belongs to a different ADB serial.")
    stages = report.get("stages")
    if not isinstance(stages, dict):
        raise ProfilingError("DeploymentStagesIncomplete", "Deployment report has no stage inventory.")
    required_stages = ("deviceAuthorized", "previousProcessStopped", "artifactValidated", "installSucceeded",
                       "installVerified", "launchRequested", "processObserved",
                       "surfaceFramePresented", "runtimeReady", "smokeTestPassed")
    if any(stages.get(stage) is not True for stage in required_stages):
        raise ProfilingError("DeploymentStagesIncomplete", "Deployment report is missing one or more successful install/first-frame/runtime-ready stages.")
    artifact = report.get("artifact")
    provenance = artifact.get("buildProvenance") if isinstance(artifact, dict) else None
    if not isinstance(artifact, dict) or not isinstance(provenance, dict):
        raise ProfilingError("DeploymentArtifactMissing", "Deployment report has no verified build provenance.")
    if (report.get("buildId") != build_identity["buildId"]
            or report.get("exportId") != build_identity["exportId"]
            or provenance.get("buildId") != build_identity["buildId"]
            or provenance.get("exportId") != build_identity["exportId"]
            or provenance.get("variant") != "profile"
            or artifact.get("variant") != "profile"
            or artifact.get("sha256") != build_identity["artifactSha256"]
            or provenance.get("artifactSha256") != build_identity["artifactSha256"]):
        raise ProfilingError("DeploymentBuildMismatch", "Installed Profile APK does not match the verified Profile build report.")
    metadata = artifact.get("metadata")
    if isinstance(metadata, dict) and metadata.get("packageId") not in (None, package):
        raise ProfilingError("DeploymentPackageMismatch", "Deployment report package ID differs from the requested application.")
    deployment_session_id = report.get("deploymentSessionId")
    if not isinstance(deployment_session_id, str) or not deployment_session_id:
        raise ProfilingError("DeploymentSessionIdentityMissing", "Deployment report has no session identity.")
    return {
        "deploymentSessionId": deployment_session_id,
        "deploymentReportSha256": sha256_file(report_path),
        "artifactSha256": build_identity["artifactSha256"],
        "runtimeReady": True,
        "deviceSerialRef": expected_serial_ref,
    }


def begin_session(*, project_dir: Path | None, serial: str, package: str,
                  agi_path: Path | None, output: Path, build_report: Path, deployment_report: Path,
                  backend: str, scenario_id: str, variant: str,
                  agi_version: str | None = None,
                  configure_validation_layer: bool = False,
                  agi_layer_abi: str = "arm64v8a") -> dict[str, Any]:
    if variant != "profile":
        raise ProfilingError("ProfileVariantRequired", "GPU profiling sessions must use the dedicated profile variant.")
    if backend not in ("Vulkan", "OpenGLES"):
        raise ProfilingError("UnsupportedGraphicsBackend", "Backend must be Vulkan or OpenGLES.")
    if agi_layer_abi not in ("arm64v8a", "armeabi-v7a", "x86", "x86_64"):
        raise ProfilingError("InvalidAgLayerAbi", "Unsupported AGI layer ABI.")
    if not isinstance(scenario_id, str) or not scenario_id.strip() or len(scenario_id) > 160:
        raise ProfilingError("InvalidSessionIdentity", "scenarioId must be a non-empty identifier of at most 160 characters.")
    build_identity = _load_profile_build_report(build_report, package)
    deployment_identity = _load_deployment_report(deployment_report, serial, package, build_identity)
    report = preflight(project_dir, serial, package, agi_path, agi_version, build_identity["minSdk"])
    adb, _ = _toolchain_adb(project_dir)
    session_id = str(uuid.uuid4())
    output = output.expanduser().resolve()
    output.mkdir(parents=True, exist_ok=True)
    session_path = output / f"agi-session-{session_id}.json"
    session: dict[str, Any] = {
        "schema": SCHEMA, "sessionId": session_id, "status": "prepared",
        "createdAtUtc": utc_now(), "finishedAtUtc": None,
        "application": {"packageName": package, "buildId": build_identity["buildId"], "exportId": build_identity["exportId"],
                        "gitRevision": build_identity["sourceRevision"], "variant": variant},
        "build": build_identity,
        "deployment": deployment_identity,
        "capture": {"graphicsApi": backend, "type": "frame", "scenarioId": scenario_id,
                    "frameIndex": None, "capturePath": "manual-in-AGI"},
        "device": report["device"],
        "tool": {key: value for key, value in report["agi"].items() if key != "path"} | {"executableName": Path(report["agi"]["path"]).name},
        "adb": {"executableName": Path(report["adb"]["path"]).name, "version": report["adb"]["version"]},
        "driverValidation": report["driverValidation"],
        "deviceSettings": {}, "artifacts": {}, "cleanup": {"status": "not-required"},
        "captureReady": False,
        "sessionFile": session_path.name,
    }
    atomic_json(session_path, session)
    if configure_validation_layer:
        desired = {
            "enable_gpu_debug_layers": "1",
            "gpu_debug_app": package,
            "gpu_debug_layer_app": f"{AGI_ABI_PACKAGE}.{agi_layer_abi}",
            "gpu_debug_layers": "VK_LAYER_KHRONOS_validation",
        }
        try:
            previous = {key: _read_setting(adb, serial, key) for key in SETTING_KEYS}
            session["deviceSettings"] = {
                key: {"previous": previous[key], "written": value}
                for key, value in desired.items()
            }
            session["cleanup"] = {"status": "required"}
            atomic_json(session_path, session)
            for key, value in desired.items():
                _write_setting(adb, serial, key, value)
            session["deviceSettingsAppliedAtUtc"] = utc_now()
        except Exception:
            # Restore only settings whose current value still matches our write.
            restore_owned_settings(adb, serial, session)
            atomic_json(session_path, session)
            raise
    atomic_json(session_path, session)
    return session


def record_driver_validation(session_path: Path, result: str, notes: str) -> dict[str, Any]:
    session = load_session(session_path)
    if session.get("status") != "prepared":
        raise ProfilingError("InvalidDriverValidationTransition", "Driver validation can only be recorded for a prepared session.")
    if result not in ("passed", "failed"):
        raise ProfilingError("InvalidDriverValidationResult", "Driver validation result must be passed or failed.")
    if not isinstance(notes, str) or not notes.strip() or len(notes) > 1000:
        raise ProfilingError("DriverValidationEvidenceRequired", "Record concise operator notes from the AGI device-validation result (1..1000 characters).")
    session["driverValidation"] = {
        "status": result, "reason": "Operator-recorded result from the AGI device/driver validation UI.",
        "method": "operator-attested-in-AGI", "notes": notes.strip(), "validatedAtUtc": utc_now(),
    }
    session["captureReady"] = result == "passed"
    session["status"] = "ready" if result == "passed" else "failed"
    atomic_json(session_path, session)
    return session


def complete_session(session_path: Path, trace_path: Path, frame_index: int | None = None) -> dict[str, Any]:
    session = load_session(session_path)
    if session.get("driverValidation", {}).get("status") != "passed" or session.get("captureReady") is not True:
        raise ProfilingError("DriverValidationRequired", "AGI device/driver validation must be explicitly recorded as passed before a trace can be accepted.")
    if session.get("status") != "ready":
        raise ProfilingError("InvalidSessionState", "Only a ready, not-yet-completed profiling session can accept a trace.")
    workspace = session_path.expanduser().resolve().parent
    trace = trace_path.expanduser().resolve()
    try:
        relative_trace = trace.relative_to(workspace)
    except ValueError as exc:
        raise ProfilingError("TraceOutsideWorkspace", "Trace must be stored inside the profiling workspace to keep the sidecar portable.") from exc
    if not trace.is_file() or trace.stat().st_size <= 0:
        raise ProfilingError("TraceMissing", "A non-empty AGI trace file is required to complete the session.")
    if frame_index is not None and frame_index < 0:
        raise ProfilingError("InvalidFrameIndex", "Frame index cannot be negative.")
    session["capture"]["frameIndex"] = frame_index
    session["capture"]["completedAtUtc"] = utc_now()
    session["artifacts"]["trace"] = {
        "path": relative_trace.as_posix(), "fileName": trace.name,
        "sizeBytes": trace.stat().st_size, "sha256": sha256_file(trace),
    }
    session["status"] = "trace-ready"
    session["finishedAtUtc"] = utc_now()
    atomic_json(session_path, session)
    return session


def open_agi(session_path: Path, agi_path: Path) -> dict[str, Any]:
    session = load_session(session_path)
    resolved = resolve_agi(agi_path)
    if resolved.get("status") != "Available":
        raise ProfilingError("AgExecutableMissing", "The supplied AGI executable is unavailable or not executable.")
    if resolved.get("sha256") != session.get("tool", {}).get("sha256"):
        raise ProfilingError("AgExecutableChanged", "AGI executable SHA-256 differs from the executable recorded at preflight.")
    executable = Path(resolved["path"])
    try:
        process = subprocess.Popen([str(executable)], cwd=str(executable.parent),
                                   stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                   stderr=subprocess.DEVNULL, shell=False)
    except OSError as exc:
        raise ProfilingError("AgLaunchFailed", f"Could not launch AGI: {exc}") from exc
    session["agiLaunch"] = {"startedAtUtc": utc_now(), "pid": process.pid,
                            "mode": "GUI-only; no undocumented command-line arguments"}
    atomic_json(session_path, session)
    return session


def cleanup_session(project_dir: Path | None, serial: str, session_path: Path) -> dict[str, Any]:
    session = load_session(session_path)
    if session.get("application", {}).get("packageName") is None:
        raise ProfilingError("SessionApplicationMissing", "Session has no application identity.")
    expected_serial_ref = session.get("device", {}).get("serialRef")
    actual_serial_ref = hashlib.sha256(serial.encode()).hexdigest()[:16]
    if not expected_serial_ref or actual_serial_ref != expected_serial_ref:
        raise ProfilingError("DeviceSerialMismatch", "Cleanup serial does not match the device that created this session.")
    adb, _ = _toolchain_adb(project_dir)
    result = restore_owned_settings(adb, serial, session)
    atomic_json(session_path, session)
    return {"sessionId": session["sessionId"], "cleanup": session["cleanup"], "settings": result}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="GPlatform host-side Android GPU profiling session manager.")
    parser.add_argument("--project-dir", type=Path, help="Generated Android project used for locked SDK/ADB discovery.")
    sub = parser.add_subparsers(dest="command", required=True)
    doctor = sub.add_parser("doctor", help="Validate AGI, one explicit ADB device, package installation and GPU metadata.")
    doctor.add_argument("--serial", required=True)
    doctor.add_argument("--package", required=True)
    doctor.add_argument("--agi", type=Path)
    doctor.add_argument("--agi-version")
    begin = sub.add_parser("begin", help="Create a profile session; optional Vulkan validation-layer settings are journaled.")
    for name in ("serial", "package", "output", "build-report", "deployment-report", "backend", "scenario-id"):
        begin.add_argument("--" + name, required=True)
    begin.add_argument("--agi", type=Path)
    begin.add_argument("--agi-version")
    begin.add_argument("--variant", choices=("debug", "profile", "release"), default="profile")
    begin.add_argument("--configure-validation-layer", action="store_true")
    begin.add_argument("--agi-layer-abi", default="arm64v8a")
    validation = sub.add_parser("driver-validation", help="Record the result of AGI UI device/driver validation.")
    validation.add_argument("--session", type=Path, required=True)
    validation.add_argument("--result", choices=("passed", "failed"), required=True)
    validation.add_argument("--notes", required=True)
    complete = sub.add_parser("complete", help="Hash and bind an AGI trace to its profiling session.")
    complete.add_argument("--session", type=Path, required=True)
    complete.add_argument("--trace", type=Path, required=True)
    complete.add_argument("--frame-index", type=int)
    launch = sub.add_parser("open", help="Launch AGI GUI without undocumented command-line flags.")
    launch.add_argument("--session", type=Path, required=True)
    launch.add_argument("--agi", type=Path, required=True)
    cleanup = sub.add_parser("cleanup", help="Restore only device settings still owned by this session.")
    cleanup.add_argument("--serial", required=True)
    cleanup.add_argument("--session", type=Path, required=True)
    args = parser.parse_args(argv)
    try:
        if args.command == "doctor":
            result = preflight(args.project_dir, args.serial, args.package, args.agi, args.agi_version)
        elif args.command == "begin":
            result = begin_session(
                project_dir=args.project_dir, serial=args.serial, package=args.package,
                agi_path=args.agi, output=args.output, build_report=args.build_report,
                deployment_report=args.deployment_report, backend=args.backend, scenario_id=args.scenario_id, variant=args.variant,
                agi_version=args.agi_version,
                configure_validation_layer=args.configure_validation_layer,
                agi_layer_abi=args.agi_layer_abi)
        elif args.command == "driver-validation":
            result = record_driver_validation(args.session, args.result, args.notes)
        elif args.command == "complete":
            result = complete_session(args.session, args.trace, args.frame_index)
        elif args.command == "open":
            result = open_agi(args.session, args.agi)
        else:
            result = cleanup_session(args.project_dir, args.serial, args.session)
        print(json.dumps(result, indent=2, ensure_ascii=False))
        return 0
    except (AdbError, ProfilingError, OSError, ValueError, KeyError, TypeError) as exc:
        code = getattr(exc, "code", "ProfilingFailed")
        stage = getattr(exc, "stage", "profiling")
        print(json.dumps({"error": {"code": code, "stage": stage, "message": str(exc)}}, ensure_ascii=False), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
