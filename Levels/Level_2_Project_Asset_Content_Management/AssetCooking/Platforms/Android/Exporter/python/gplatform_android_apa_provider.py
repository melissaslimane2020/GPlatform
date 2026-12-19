#!/usr/bin/env python3
"""Independent Android Performance Analyzer (APA) system-analysis provider.

APA is a desktop application with a documented GUI workflow. This adapter does
not invent command-line switches: it validates the device/build/session contract,
launches APA without arguments, and binds an operator-exported Perfetto trace
and normalized metrics to the exact GPlatform deployment.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import platform
import re
import subprocess
import sys
import uuid
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

from gplatform_android_adb import AdbError, _adb, _toolchain_adb, device_details, list_devices
from gplatform_android_schema import validate_instance

SCHEMA = "gplatform.android-apa-session.v1"
METRICS_SCHEMA = "gplatform.android-apa-metrics.v1"
PACKAGE_RE = re.compile(r"^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$")
SERIAL_RE = re.compile(r"^[A-Za-z0-9._:-]{1,160}$")
HASH_RE = re.compile(r"^[0-9a-f]{64}$")
REVISION_RE = re.compile(r"^(?:[0-9a-fA-F]{40}|[0-9a-fA-F]{64})$")


class ApaError(RuntimeError):
    def __init__(self, code: str, message: str):
        super().__init__(message)
        self.code = code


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
        validate_instance(value, "gplatform-android-apa-session.v1.schema.json", "APA session")
    elif value.get("schema") == METRICS_SCHEMA:
        validate_instance(value, "gplatform-android-apa-metrics.v1.schema.json", "APA metrics")
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp-" + uuid.uuid4().hex)
    try:
        with temporary.open("w", encoding="utf-8", newline="\n") as stream:
            json.dump(value, stream, indent=2, ensure_ascii=False, allow_nan=False)
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
    finally:
        try:
            temporary.unlink()
        except FileNotFoundError:
            pass


def read_json(path: Path) -> dict[str, Any]:
    try:
        value = json.loads(path.expanduser().resolve().read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ApaError("JsonUnreadable", f"Cannot read JSON input: {exc}") from exc
    if not isinstance(value, dict):
        raise ApaError("JsonObjectRequired", "JSON input must contain an object.")
    return value


def resolve_apa(explicit_path: Path) -> dict[str, Any]:
    if platform.system() not in ("Windows", "Darwin", "Linux"):
        raise ApaError("UnsupportedHost", "Android Performance Analyzer supports Windows, macOS and Linux hosts.")
    executable = explicit_path.expanduser().resolve()
    if executable.is_dir() and platform.system() == "Darwin" and executable.suffix.lower() == ".app":
        macos_directory = executable / "Contents" / "MacOS"
        candidates = sorted(path for path in macos_directory.iterdir()
                            if path.is_file() and os.access(path, os.X_OK)) if macos_directory.is_dir() else []
        if len(candidates) != 1:
            raise ApaError("ApaBundleAmbiguous", "Select the APA executable inside the .app bundle; the bundle must contain exactly one executable.")
        executable = candidates[0].resolve()
    if not executable.is_file():
        raise ApaError("ApaMissing", "Select the installed Android Performance Analyzer executable.")
    return {
        "provider": "Android Performance Analyzer",
        "providerId": "android-performance-analyzer",
        "status": "available",
        "path": str(executable),
        "executableName": executable.name,
        "sha256": sha256_file(executable),
        "sizeBytes": executable.stat().st_size,
        "version": None,
        "versionStatus": "not-reported-by-undocumented-cli",
        "host": {"os": platform.system(), "architecture": platform.machine()},
    }


def _verified_profile_build(path: Path, package: str) -> dict[str, Any]:
    report_path = path.expanduser().resolve()
    report = read_json(report_path)
    if report.get("schema") != "gplatform.android-build-report.v1" or report.get("status") != "verified":
        raise ApaError("BuildReportUnverified", "APA requires a verified GPlatform Profile build report.")
    if report.get("variant") != "profile" or report.get("artifactKind") != "apk":
        raise ApaError("ProfileBuildRequired", "APA system profiling requires the dedicated Profile APK.")
    build_id, export_id, revision = report.get("buildId"), report.get("exportId"), report.get("sourceRevision")
    if not isinstance(build_id, str) or not re.fullmatch(r"[0-9a-f]{24}", build_id):
        raise ApaError("BuildIdentityInvalid", "Profile buildId is missing or invalid.")
    if not isinstance(export_id, str) or not export_id.strip():
        raise ApaError("ExportIdentityInvalid", "Profile exportId is missing.")
    if not isinstance(revision, str) or not REVISION_RE.fullmatch(revision):
        raise ApaError("SourceRevisionInvalid", "Profile build must bind a Git source revision.")
    artifact = report.get("artifact")
    policy = artifact.get("manifestPolicy") if isinstance(artifact, dict) else None
    if not isinstance(artifact, dict) or artifact.get("kind") != "apk":
        raise ApaError("BuildArtifactMissing", "Verified Profile APK artifact is missing.")
    if (not isinstance(policy, dict) or policy.get("applicationId") != package
            or policy.get("debuggable") is not False or policy.get("profileable") is not True):
        raise ApaError("ProfilePolicyMismatch",
                       "Profile APK must match the package, be non-debuggable, and declare shell profileability in its merged manifest.")
    min_sdk, target_sdk = policy.get("minSdk"), policy.get("targetSdk")
    if (not isinstance(min_sdk, int) or isinstance(min_sdk, bool) or min_sdk < 1
            or not isinstance(target_sdk, int) or isinstance(target_sdk, bool) or target_sdk < min_sdk):
        raise ApaError("ProfileSdkPolicyInvalid", "Verified Profile APK minSdk/targetSdk policy is invalid.")
    apk = Path(str(artifact.get("path", ""))).expanduser().resolve()
    expected_hash, expected_size = artifact.get("sha256"), artifact.get("sizeBytes")
    if not apk.is_file() or not isinstance(expected_hash, str) or not HASH_RE.fullmatch(expected_hash):
        raise ApaError("ProfileArtifactMissing", "Profile APK path or SHA-256 is invalid.")
    if apk.stat().st_size != expected_size or sha256_file(apk) != expected_hash:
        raise ApaError("ProfileArtifactChanged", "Profile APK no longer matches the verified build report.")
    return {
        "buildId": build_id, "exportId": export_id, "sourceRevision": revision.lower(),
        "variant": "profile", "applicationId": package, "artifactSha256": expected_hash,
        "artifactSizeBytes": expected_size, "buildReportSha256": sha256_file(report_path),
        "minSdk": min_sdk, "targetSdk": target_sdk,
    }


def _verified_deployment(path: Path, serial: str, build: dict[str, Any]) -> dict[str, Any]:
    report_path = path.expanduser().resolve()
    report = read_json(report_path)
    if report.get("schemaVersion") != 1 or report.get("status") != "runtime-ready":
        raise ApaError("RuntimeNotReady", "Deployment report must prove the first frame and Level 6 runtime-ready marker.")
    device = report.get("device")
    serial_ref = hashlib.sha256(serial.encode()).hexdigest()[:16]
    if not isinstance(device, dict) or device.get("serialRef") != serial_ref:
        raise ApaError("DeploymentDeviceMismatch", "Deployment report belongs to a different selected ADB device.")
    stages = report.get("stages")
    required = ("deviceAuthorized", "previousProcessStopped", "artifactValidated", "installSucceeded",
                "installVerified", "launchRequested", "processObserved", "surfaceFramePresented",
                "runtimeReady", "smokeTestPassed")
    if not isinstance(stages, dict) or any(stages.get(key) is not True for key in required):
        raise ApaError("DeploymentStagesIncomplete", "Deployment report is missing successful runtime-ready stages.")
    artifact = report.get("artifact")
    provenance = artifact.get("buildProvenance") if isinstance(artifact, dict) else None
    if not isinstance(provenance, dict):
        raise ApaError("DeploymentArtifactMissing", "Deployment report has no build provenance.")
    if (report.get("buildId") != build["buildId"] or report.get("exportId") != build["exportId"]
            or provenance.get("buildId") != build["buildId"] or provenance.get("exportId") != build["exportId"]
            or artifact.get("sha256") != build["artifactSha256"]
            or provenance.get("artifactSha256") != build["artifactSha256"]
            or artifact.get("variant") != "profile" or provenance.get("variant") != "profile"):
        raise ApaError("DeploymentBuildMismatch", "Deployment APK is not the verified Profile build selected for APA.")
    metadata = artifact.get("metadata")
    if isinstance(metadata, dict) and metadata.get("packageId") not in (None, build["applicationId"]):
        raise ApaError("DeploymentPackageMismatch", "Deployment report package ID differs from the verified Profile build.")
    session_id = report.get("deploymentSessionId")
    if not isinstance(session_id, str) or not session_id:
        raise ApaError("DeploymentIdentityMissing", "Deployment report has no session identity.")
    return {"deploymentSessionId": session_id, "reportSha256": sha256_file(report_path),
            "serialRef": serial_ref, "runtimeReady": True}


def _device_snapshot(adb: Path, serial: str, package: str, output: Path, label: str) -> dict[str, Any]:
    commands = {
        "thermal": ("shell", "dumpsys", "thermalservice"),
        "battery": ("shell", "dumpsys", "battery"),
        "memory": ("shell", "dumpsys", "meminfo", package),
        "frames": ("shell", "dumpsys", "gfxinfo", package, "framestats"),
        "cpu": ("shell", "dumpsys", "cpuinfo"),
    }
    directory = output / "device-snapshots"
    directory.mkdir(parents=True, exist_ok=True)
    artifacts: dict[str, Any] = {}
    for name, args in commands.items():
        result = _adb(adb, serial, *args, timeout=35, check=False, max_output=4 * 1024 * 1024)
        data = result.stdout.encode("utf-8", "replace")
        path = directory / f"{label}-{name}.txt"
        path.write_bytes(data)
        artifacts[name] = {"path": path.relative_to(output).as_posix(), "sha256": hashlib.sha256(data).hexdigest(),
                           "sizeBytes": len(data), "exitCode": result.returncode,
                           "available": result.returncode == 0 and bool(data.strip())}
    return {"capturedAtUtc": utc_now(), "artifacts": artifacts}


def preflight(project_dir: Path | None, serial: str, package: str, apa_path: Path) -> dict[str, Any]:
    if not SERIAL_RE.fullmatch(serial or ""):
        raise ApaError("InvalidDeviceSerial", "Select one explicit ADB serial.")
    if not PACKAGE_RE.fullmatch(package or ""):
        raise ApaError("InvalidPackageId", "Android package ID is invalid.")
    adb, component = _toolchain_adb(project_dir)
    devices = [item for item in list_devices(adb) if item.get("serial") == serial]
    if len(devices) != 1:
        raise ApaError("DeviceNotFound", "The selected ADB serial is not connected.")
    if devices[0].get("state") != "device":
        raise ApaError("DeviceNotAuthorized", f"Selected device is not authorized and online: {devices[0].get('state')}.")
    device = device_details(adb, serial)
    if device.get("apiLevel", 0) < 31:
        raise ApaError("DeviceApiUnsupported", "APA system profiling requires Android 12 / API 31 or newer.")
    installed = _adb(adb, serial, "shell", "pm", "path", package, timeout=15, check=False)
    if installed.returncode != 0 or "package:" not in installed.stdout:
        raise ApaError("ApplicationNotInstalled", "The selected GPlatform package is not installed.")
    provider = resolve_apa(apa_path)
    gpu = {}
    for key in ("ro.hardware.vulkan", "ro.hardware.egl", "ro.gfx.driver.0"):
        value = _adb(adb, serial, "shell", "getprop", key, timeout=12).stdout.strip()
        gpu[key] = value or None
    device.pop("serial", None)
    return {
        "status": "preflight-passed",
        "provider": {key: value for key, value in provider.items() if key != "path"},
        "adb": {"executableName": adb.name, "version": component.get("detectedVersion") if component else None},
        "device": {**device, "gpu": gpu, "serialRef": hashlib.sha256(serial.encode()).hexdigest()[:16]},
        "application": {"packageName": package, "installed": True},
        "capabilities": {"systemTrace": True, "cpu": True, "memory": True, "power": True,
                         "gpuCounters": "device-and-vendor-dependent", "thermal": "device-and-OS-dependent"},
        "captureMethod": "APA desktop System Profiler; operator-configured recording",
    }


def begin_session(*, project_dir: Path | None, serial: str, package: str, apa_path: Path,
                  build_report: Path, deployment_report: Path, output: Path,
                  scenario_id: str, graphics_api: str, resolution: str) -> dict[str, Any]:
    if not isinstance(scenario_id, str) or not scenario_id.strip() or len(scenario_id) > 160:
        raise ApaError("InvalidScenario", "Scenario ID must contain 1..160 characters.")
    if graphics_api not in ("Vulkan", "OpenGLES"):
        raise ApaError("InvalidGraphicsApi", "Graphics API must be Vulkan or OpenGLES.")
    if not re.fullmatch(r"[1-9][0-9]{2,4}x[1-9][0-9]{2,4}", resolution or ""):
        raise ApaError("InvalidResolution", "Resolution must be an explicit widthxheight value, for example 1920x1080.")
    build = _verified_profile_build(build_report, package)
    deployment = _verified_deployment(deployment_report, serial, build)
    readiness = preflight(project_dir, serial, package, apa_path)
    if readiness["device"]["apiLevel"] < build["minSdk"]:
        raise ApaError("DeviceApiTooLow", "Selected Android device API is below the verified Profile APK minSdk.")
    adb, _ = _toolchain_adb(project_dir)
    output = output.expanduser().resolve()
    output.mkdir(parents=True, exist_ok=True)
    session_id = str(uuid.uuid4())
    session_path = output / f"apa-session-{session_id}.json"
    before = _device_snapshot(adb, serial, package, output, session_id + "-before")
    session = {
        "schema": SCHEMA, "sessionId": session_id, "status": "prepared",
        "createdAtUtc": utc_now(), "finishedAtUtc": None,
        "provider": readiness["provider"] | {"executableSha256": resolve_apa(apa_path)["sha256"]},
        "build": build, "deployment": deployment, "device": readiness["device"],
        "application": readiness["application"],
        "scenario": {"id": scenario_id.strip(), "graphicsApi": graphics_api, "resolution": resolution, "variant": "profile"},
        "capture": {"format": "Perfetto trace", "path": None, "sha256": None, "sizeBytes": None},
        "snapshots": {"before": before, "after": None},
        "metrics": {"path": None, "sha256": None},
        "analysis": {"status": "pending", "reason": "Import normalized APA metrics before comparing performance."},
        "sessionFile": session_path.name,
    }
    atomic_json(session_path, session)
    return session


def launch_apa(session_path: Path, apa_path: Path) -> dict[str, Any]:
    session_file = session_path.expanduser().resolve()
    session = read_json(session_file)
    if session.get("schema") != SCHEMA or session.get("status") != "prepared":
        raise ApaError("InvalidSessionState", "APA can only be launched for a prepared session.")
    provider = resolve_apa(apa_path)
    if provider["sha256"] != session.get("provider", {}).get("executableSha256"):
        raise ApaError("ApaExecutableChanged", "APA executable changed after session preparation.")
    if os.name != "nt" and not os.access(Path(provider["path"]), os.X_OK):
        raise ApaError("ApaNotExecutable", "The selected APA file is not executable.")
    # APA's documented workflow is GUI-driven. Do not pass invented CLI switches.
    process = subprocess.Popen([provider["path"]], cwd=str(session_file.parent),
                               stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL, close_fds=(os.name != "nt"))
    session["providerLaunch"] = {"pid": process.pid, "launchedAtUtc": utc_now(),
                                 "arguments": [], "interface": "standalone-gui"}
    atomic_json(session_file, session)
    return session


def complete_session(session_path: Path, serial: str, trace_path: Path,
                     project_dir: Path | None = None, metrics_path: Path | None = None) -> dict[str, Any]:
    session_file = session_path.expanduser().resolve()
    session = read_json(session_file)
    if session.get("schema") != SCHEMA or session.get("status") != "prepared":
        raise ApaError("InvalidSessionState", "Only a prepared APA session can be completed.")
    expected_serial_ref = hashlib.sha256(serial.encode()).hexdigest()[:16]
    if session.get("device", {}).get("serialRef") != expected_serial_ref:
        raise ApaError("SessionDeviceMismatch", "Selected ADB serial differs from the prepared APA session.")
    workspace = session_file.parent
    trace = trace_path.expanduser().resolve()
    try:
        relative = trace.relative_to(workspace)
    except ValueError as exc:
        raise ApaError("TraceOutsideWorkspace", "Perfetto trace must be stored inside the APA session workspace.") from exc
    if trace.suffix.lower() not in (".pftrace", ".perfetto-trace", ".trace"):
        raise ApaError("TraceFormatUnsupported", "APA trace must use a recognized Perfetto trace extension.")
    if not trace.is_file() or trace.stat().st_size <= 0:
        raise ApaError("TraceMissing", "A non-empty Perfetto trace exported by APA is required.")
    adb, _ = _toolchain_adb(project_dir)
    package = session["application"]["packageName"]
    after = _device_snapshot(adb, serial, package, workspace, session["sessionId"] + "-after")
    session["capture"] = {"format": "Perfetto trace", "path": relative.as_posix(),
                          "sha256": sha256_file(trace), "sizeBytes": trace.stat().st_size,
                          "completedAtUtc": utc_now()}
    session["snapshots"]["after"] = after
    if metrics_path is not None:
        metrics = metrics_path.expanduser().resolve()
        try:
            metric_relative = metrics.relative_to(workspace)
        except ValueError as exc:
            raise ApaError("MetricsOutsideWorkspace", "Normalized APA metrics must be stored inside the session workspace.") from exc
        value = validate_metrics(read_json(metrics))
        environment = value["environment"]
        device = session["device"]
        expected = {
            "deviceModel": f"{device.get('manufacturer', '')} {device.get('model', '')}".strip(),
            "apiLevel": str(device.get("apiLevel")),
            "gpu": device.get("gpu", {}).get("ro.hardware.vulkan") or device.get("hardware") or "unknown",
            "driver": device.get("gpu", {}).get("ro.gfx.driver.0") or "unknown",
            "buildId": session["build"]["buildId"],
            "scenarioId": session["scenario"]["id"],
            "graphicsApi": session["scenario"]["graphicsApi"],
            "resolution": session["scenario"]["resolution"],
        }
        if environment != expected:
            raise ApaError("MetricsSessionMismatch", "APA metrics must exactly match this session's device, GPU/driver, build, scenario, graphics API and resolution.")
        session["metrics"] = {"path": metric_relative.as_posix(), "sha256": sha256_file(metrics)}
        session["analysis"] = {"status": "metrics-imported", "metricsSchema": METRICS_SCHEMA}
    session["status"] = "trace-ready"
    session["finishedAtUtc"] = utc_now()
    atomic_json(session_file, session)
    return session


METRIC_FIELDS = ("frameTimeP50Ms", "frameTimeP95Ms", "fpsP50", "memoryPssKb", "thermalMaxC", "batteryTempC")
OPTIONAL_METRIC_FIELDS = ("gpuFrameTimeP95Ms", "gpuBusyPercent", "cpuBusyPercent", "batteryPowerMw")


def validate_metrics(value: dict[str, Any]) -> dict[str, Any]:
    validate_instance(value, "gplatform-android-apa-metrics.v1.schema.json", "APA metrics")
    if value.get("schema") != METRICS_SCHEMA:
        raise ApaError("MetricsSchemaInvalid", f"Expected {METRICS_SCHEMA}.")
    environment = value.get("environment")
    if not isinstance(environment, dict) or not all(isinstance(environment.get(k), str) and environment[k]
        for k in ("deviceModel", "apiLevel", "gpu", "driver", "buildId", "scenarioId", "graphicsApi", "resolution")):
        raise ApaError("MetricsEnvironmentMissing", "Metrics must identify device, API, GPU/driver, build, scenario, API and resolution.")
    samples = value.get("sampleCount")
    if not isinstance(samples, int) or isinstance(samples, bool) or samples < 30:
        raise ApaError("MetricsSamplesInsufficient", "At least 30 measured frames/samples are required.")
    metrics = value.get("metrics")
    if not isinstance(metrics, dict):
        raise ApaError("MetricsMissing", "Metrics object is missing.")
    for name in METRIC_FIELDS:
        number = metrics.get(name)
        if not isinstance(number, (int, float)) or isinstance(number, bool) or not math.isfinite(number):
            raise ApaError("MetricInvalid", f"Required metric {name} must be finite and numeric.")
        if name in ("frameTimeP50Ms", "frameTimeP95Ms", "fpsP50", "memoryPssKb") and number <= 0:
            raise ApaError("MetricInvalid", f"Metric {name} must be positive.")
        if name in ("thermalMaxC", "batteryTempC") and not -20 <= number <= 150:
            raise ApaError("MetricInvalid", f"Metric {name} is outside the plausible Celsius range.")
    for name in OPTIONAL_METRIC_FIELDS:
        if name not in metrics:
            continue
        number = metrics[name]
        if not isinstance(number, (int, float)) or isinstance(number, bool) or not math.isfinite(number):
            raise ApaError("MetricInvalid", f"Optional metric {name} must be finite and numeric.")
        if name.endswith("Percent") and not 0 <= number <= 100:
            raise ApaError("MetricInvalid", f"Metric {name} must be within 0..100 percent.")
        if name in ("gpuFrameTimeP95Ms", "batteryPowerMw") and number <= 0:
            raise ApaError("MetricInvalid", f"Metric {name} cannot be negative.")
    return value


def _verified_completed_session(metrics_path: Path, metrics: dict[str, Any]) -> dict[str, Any]:
    metric_file = metrics_path.expanduser().resolve()
    workspace = metric_file.parent.resolve()
    matches: list[tuple[Path, dict[str, Any]]] = []
    for session_path in workspace.glob("apa-session-*.json"):
        session = read_json(session_path)
        if session.get("schema") != SCHEMA or session.get("status") != "trace-ready":
            continue
        record = session.get("metrics")
        if not isinstance(record, dict) or not isinstance(record.get("path"), str):
            continue
        recorded_metrics = (session_path.parent / record["path"]).resolve()
        try:
            recorded_metrics.relative_to(workspace)
        except ValueError:
            raise ApaError("SessionMetricsOutsideWorkspace", "APA session metrics path escapes its session workspace.")
        if recorded_metrics == metric_file:
            matches.append((session_path, session))
    if len(matches) != 1:
        raise ApaError("CompletedSessionNotUnique", "Each APA metrics file must be bound by exactly one completed apa-session sidecar in its workspace.")
    session_path, session = matches[0]
    metric_record = session["metrics"]
    if metric_record.get("sha256") != sha256_file(metric_file):
        raise ApaError("SessionMetricsHashMismatch", "Normalized metrics changed after APA session completion.")
    capture = session.get("capture")
    if not isinstance(capture, dict) or not isinstance(capture.get("path"), str):
        raise ApaError("SessionTraceMissing", "Completed APA session has no Perfetto trace reference.")
    trace = (session_path.parent / capture["path"]).resolve()
    try:
        trace.relative_to(workspace)
    except ValueError as exc:
        raise ApaError("SessionTraceOutsideWorkspace", "APA session trace path escapes its session workspace.") from exc
    if (not trace.is_file() or capture.get("sha256") != sha256_file(trace)
            or capture.get("sizeBytes") != trace.stat().st_size):
        raise ApaError("SessionTraceHashMismatch", "Perfetto trace is missing or changed after APA session completion.")
    environment = metrics["environment"]
    device = session.get("device")
    scenario = session.get("scenario")
    build = session.get("build")
    provider = session.get("provider")
    if (not isinstance(device, dict) or not isinstance(scenario, dict)
            or not isinstance(build, dict) or not isinstance(provider, dict)
            or not isinstance(device.get("gpu"), dict)
            or not isinstance(device.get("serialRef"), str)
            or not re.fullmatch(r"[a-f0-9]{16}", device["serialRef"])
            or not isinstance(build.get("buildId"), str)
            or not isinstance(scenario.get("id"), str)):
        raise ApaError("SessionProvenanceInvalid", "Completed APA session is missing verified device, build, scenario or provider identity.")
    expected = {
        "deviceModel": f"{device.get('manufacturer', '')} {device.get('model', '')}".strip(),
        "apiLevel": str(device.get("apiLevel")),
        "gpu": device.get("gpu", {}).get("ro.hardware.vulkan") or device.get("hardware") or "unknown",
        "driver": device.get("gpu", {}).get("ro.gfx.driver.0") or "unknown",
        "buildId": build.get("buildId"),
        "scenarioId": scenario.get("id"),
        "graphicsApi": scenario.get("graphicsApi"),
        "resolution": scenario.get("resolution"),
    }
    if environment != expected:
        raise ApaError("SessionMetricsMismatch", "Metrics environment does not match its completed APA session's device, build, scenario and display.")
    if provider.get("providerId") != "android-performance-analyzer":
        raise ApaError("SessionProviderMismatch", "Metrics session was not captured by the independent APA provider.")
    return {
        "sessionSha256": sha256_file(session_path),
        "traceSha256": capture["sha256"],
        "serialRef": device.get("serialRef"),
        "buildId": build.get("buildId"),
        "sessionId": session.get("sessionId"),
    }


def compare_metrics(baseline_path: Path, candidate_path: Path,
                    frame_regression: float = 0.05, memory_regression: float = 0.10,
                    thermal_delta_c: float = 2.0, power_regression: float = 0.10,
                    require_session_provenance: bool = False) -> dict[str, Any]:
    baseline, candidate = validate_metrics(read_json(baseline_path)), validate_metrics(read_json(candidate_path))
    baseline_environment = baseline["environment"]
    candidate_environment = candidate["environment"]
    # A/B optimization necessarily changes the build ID. All hardware and workload
    # dimensions must match; the two independently verified build IDs are reported.
    comparable_fields = ("deviceModel", "apiLevel", "gpu", "driver", "scenarioId", "graphicsApi", "resolution")
    if any(baseline_environment.get(key) != candidate_environment.get(key) for key in comparable_fields):
        raise ApaError("EnvironmentMismatch", "Baseline and candidate must use the identical device, GPU/driver, scenario, graphics API and resolution.")
    if baseline_environment.get("buildId") == candidate_environment.get("buildId"):
        raise ApaError("BuildIdentityNotChanged", "A/B comparison requires distinct verified build IDs.")
    baseline_session = candidate_session = None
    if require_session_provenance:
        baseline_session = _verified_completed_session(baseline_path, baseline)
        candidate_session = _verified_completed_session(candidate_path, candidate)
        if baseline_session["serialRef"] != candidate_session["serialRef"]:
            raise ApaError("SessionDeviceMismatch", "Baseline and candidate APA sessions must use the same physical device serial.")
        if baseline_session["buildId"] == candidate_session["buildId"]:
            raise ApaError("SessionBuildIdentityMismatch", "Baseline and candidate sessions must bind distinct verified build IDs.")
    b, c = baseline["metrics"], candidate["metrics"]
    changes = {
        "frameTimeP50Ratio": c["frameTimeP50Ms"] / b["frameTimeP50Ms"] - 1.0,
        "frameTimeP95Ratio": c["frameTimeP95Ms"] / b["frameTimeP95Ms"] - 1.0,
        "fpsP50Ratio": c["fpsP50"] / b["fpsP50"] - 1.0,
        "memoryPssRatio": c["memoryPssKb"] / b["memoryPssKb"] - 1.0,
        "thermalMaxDeltaC": c["thermalMaxC"] - b["thermalMaxC"],
        "batteryTempDeltaC": c["batteryTempC"] - b["batteryTempC"],
    }
    optional_changes = {}
    for metric in OPTIONAL_METRIC_FIELDS:
        if metric in b and metric in c:
            if metric.endswith("Percent"):
                optional_changes[metric + "DeltaPercentPoints"] = c[metric] - b[metric]
            elif b[metric] > 0:
                optional_changes[metric + "Ratio"] = c[metric] / b[metric] - 1.0
            else:
                optional_changes[metric + "Delta"] = c[metric] - b[metric]
    reasons = []
    if changes["frameTimeP50Ratio"] > frame_regression or changes["frameTimeP95Ratio"] > frame_regression:
        reasons.append("median or p95 frame time regressed beyond threshold")
    if changes["fpsP50Ratio"] < -frame_regression:
        reasons.append("median FPS regressed beyond threshold")
    if changes["memoryPssRatio"] > memory_regression:
        reasons.append("PSS memory regressed beyond threshold")
    if changes["thermalMaxDeltaC"] > thermal_delta_c or changes["batteryTempDeltaC"] > thermal_delta_c:
        reasons.append("thermal/battery temperature regressed beyond threshold")
    if optional_changes.get("gpuFrameTimeP95MsRatio", 0.0) > frame_regression:
        reasons.append("GPU frame time regressed beyond threshold")
    if optional_changes.get("batteryPowerMwRatio", 0.0) > power_regression:
        reasons.append("battery power regressed beyond threshold")
    optional_uncompared = [metric for metric in OPTIONAL_METRIC_FIELDS
                           if (metric in b) != (metric in c)]
    optional_unavailable = [metric for metric in OPTIONAL_METRIC_FIELDS
                            if metric not in b and metric not in c]
    status = "regression" if reasons else (
        "incomplete-coverage" if optional_uncompared or optional_unavailable else "no-regression-detected")
    return {
        "schema": "gplatform.android-apa-comparison.v1",
        "status": status,
        "baselineSamples": baseline["sampleCount"], "candidateSamples": candidate["sampleCount"],
        "baselineMetricsSha256": sha256_file(baseline_path.expanduser().resolve()),
        "candidateMetricsSha256": sha256_file(candidate_path.expanduser().resolve()),
        "sessionProvenance": ({"status": "verified", "baseline": baseline_session, "candidate": candidate_session}
                              if baseline_session and candidate_session else {"status": "not-required"}),
        "environment": {key: baseline_environment[key] for key in comparable_fields},
        "baselineBuildId": baseline_environment["buildId"], "candidateBuildId": candidate_environment["buildId"],
        "changes": changes, "optionalChanges": optional_changes,
        "optionalMetricsNotComparable": optional_uncompared,
        "optionalMetricsUnavailable": optional_unavailable, "reasons": reasons,
        "thresholds": {"frameRegressionRatio": frame_regression, "memoryRegressionRatio": memory_regression,
                       "thermalDeltaC": thermal_delta_c, "powerRegressionRatio": power_regression},
        "limitations": ["No-regression applies only to supplied normalized APA metrics; visual correctness requires a separate image/golden comparison.",
                        "Thermal results are valid only when both runs use the same ambient conditions, battery state and sustained workload."],
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Independent Android Performance Analyzer provider for GPlatform.")
    parser.add_argument("--project-dir", type=Path)
    sub = parser.add_subparsers(dest="command", required=True)
    doctor = sub.add_parser("doctor")
    doctor.add_argument("--serial", required=True); doctor.add_argument("--package", required=True)
    doctor.add_argument("--apa", type=Path, required=True)
    begin = sub.add_parser("begin")
    begin.add_argument("--serial", required=True); begin.add_argument("--package", required=True)
    begin.add_argument("--scenario-id", required=True)
    begin.add_argument("--apa", type=Path, required=True)
    begin.add_argument("--build-report", type=Path, required=True)
    begin.add_argument("--deployment-report", type=Path, required=True)
    begin.add_argument("--output", type=Path, required=True)
    begin.add_argument("--graphics-api", choices=("Vulkan", "OpenGLES"), required=True)
    begin.add_argument("--resolution", required=True)
    launch = sub.add_parser("launch")
    launch.add_argument("--session", type=Path, required=True); launch.add_argument("--apa", type=Path, required=True)
    complete = sub.add_parser("complete")
    complete.add_argument("--session", type=Path, required=True); complete.add_argument("--serial", required=True)
    complete.add_argument("--trace", type=Path, required=True); complete.add_argument("--metrics", type=Path)
    compare = sub.add_parser("compare")
    compare.add_argument("--baseline", type=Path, required=True); compare.add_argument("--candidate", type=Path, required=True)
    compare.add_argument("--require-session-provenance", action="store_true")
    compare.add_argument("--output", type=Path, help="Optional atomic JSON comparison report path.")
    args = parser.parse_args(argv)
    try:
        if args.command == "doctor":
            result = preflight(args.project_dir, args.serial, args.package, args.apa)
        elif args.command == "begin":
            result = begin_session(project_dir=args.project_dir, serial=args.serial, package=args.package,
                apa_path=args.apa, build_report=args.build_report, deployment_report=args.deployment_report,
                output=args.output, scenario_id=args.scenario_id, graphics_api=args.graphics_api, resolution=args.resolution)
        elif args.command == "launch":
            result = launch_apa(args.session, args.apa)
        elif args.command == "complete":
            result = complete_session(args.session, args.serial, args.trace, args.project_dir, args.metrics)
        else:
            result = compare_metrics(args.baseline, args.candidate,
                                     require_session_provenance=args.require_session_provenance)
            if args.output:
                atomic_json(args.output, result)
        print(json.dumps(result, indent=2, ensure_ascii=False, allow_nan=False))
        return 0
    except (AdbError, ApaError, OSError, ValueError, KeyError, TypeError) as exc:
        print(json.dumps({"error": {"code": getattr(exc, "code", "ApaFailed"), "message": str(exc)}}, ensure_ascii=False), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
