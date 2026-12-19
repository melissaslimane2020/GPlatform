#!/usr/bin/env python3
"""Prepare and close evidence-bound Android Studio Profiler capture sessions.

Android Studio Profiler remains the capture UI. This module binds imported traces
and optional exported metrics to the exact GPlatform build, device and scenario.
It does not claim that an imported trace proves app-exclusive power consumption.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from datetime import datetime, timezone
from pathlib import Path

import gplatform_android_adb as adb
from gplatform_android_schema import validate_instance

SCHEMA = "gplatform.android-studio-profiler-session.v1"
TRACE_SUFFIXES = {".trace", ".pftrace", ".perfetto-trace"}
MAX_TRACE_BYTES = 2 * 1024 * 1024 * 1024
MAX_METRICS_BYTES = 16 * 1024 * 1024


class ProfilerError(RuntimeError):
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


def read_json(path: Path, label: str) -> dict:
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ProfilerError("InputUnreadable", f"Cannot read {label}: {exc}") from exc
    if not isinstance(value, dict):
        raise ProfilerError("InputInvalid", f"{label} must contain a JSON object.")
    return value


def atomic_json(path: Path, value: dict) -> None:
    if value.get("schema") == SCHEMA:
        validate_instance(value, "gplatform-android-studio-profiler-session.v1.schema.json", "Android Studio Profiler session")
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_suffix(path.suffix + ".tmp")
    temp.write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    temp.replace(path)


def load_scenario(scenario_id: str) -> dict:
    catalog_path = Path(__file__).resolve().parent.parent / "profiles" / "android-studio-profiler-scenarios.v1.json"
    catalog = read_json(catalog_path, "Android Studio Profiler scenario catalog")
    if catalog.get("schema") != "gplatform.android-studio-profiler-scenarios.v1":
        raise ProfilerError("ProfilerScenarioCatalogInvalid", "Unsupported Profiler scenario catalog schema.")
    scenarios = catalog.get("scenarios")
    if not isinstance(scenarios, list):
        raise ProfilerError("ProfilerScenarioCatalogInvalid", "Profiler scenario catalog has no scenarios array.")
    matches = [item for item in scenarios if isinstance(item, dict) and item.get("id") == scenario_id]
    if len(matches) != 1:
        raise ProfilerError("UnknownProfilerScenario",
            f"Unknown scenario ID {scenario_id!r}; use a scenario defined in the versioned Android Profiler catalog.")
    scenario = matches[0]
    warmup = scenario.get("warmupSeconds")
    capture = scenario.get("captureSeconds")
    repeats = scenario.get("repeatCount")
    focus = scenario.get("measurementFocus")
    steps = scenario.get("steps")
    if (type(warmup) is not int or warmup < 0
            or type(capture) is not int or capture < 1
            or type(repeats) is not int or repeats < 1
            or not isinstance(focus, list) or not focus
            or any(not isinstance(item, str) or not item.strip() for item in focus)
            or not isinstance(steps, list) or not steps
            or any(not isinstance(item, str) or not item.strip() for item in steps)):
        raise ProfilerError("ProfilerScenarioCatalogInvalid",
            "Scenario durations, repeat count, measurement focus and operator steps must be valid and non-empty.")
    return scenario


def verified_build(report_path: Path, package: str) -> dict:
    report = read_json(report_path, "verified Android build report")
    artifact = report.get("artifact")
    policy = artifact.get("manifestPolicy") if isinstance(artifact, dict) else None
    if (report.get("schema") != "gplatform.android-build-report.v1"
            or report.get("status") != "verified" or report.get("variant") != "profile"
            or report.get("artifactKind") != "apk" or not isinstance(artifact, dict)
            or artifact.get("kind") != "apk" or not isinstance(policy, dict)):
        raise ProfilerError("ProfilerBuildRequired",
            "Representative Android Studio Profiler capture requires a verified Profile APK build report.")
    expected_debuggable = False
    expected_profileable = True
    if policy.get("debuggable") is not expected_debuggable:
        raise ProfilerError("ProfilerDebuggableMismatch",
            "Profile APK manifest must be non-debuggable.")
    if policy.get("profileable") is not expected_profileable:
        raise ProfilerError("ProfilerProfileableMismatch",
            "Profile APK manifest must declare shell profileability.")
    if policy.get("applicationId") != package:
        raise ProfilerError("ProfilerPackageMismatch",
            "Selected package does not match the verified APK applicationId.")
    apk = Path(str(artifact.get("path", ""))).expanduser().resolve()
    if not apk.is_file() or apk.suffix.lower() != ".apk":
        raise ProfilerError("ProfilerApkMissing", "Verified APK path is missing or is not an APK.")
    expected_hash = artifact.get("sha256")
    if not isinstance(expected_hash, str) or not re.fullmatch(r"[0-9a-f]{64}", expected_hash):
        raise ProfilerError("ProfilerBuildHashMissing", "Build report does not contain a valid APK SHA-256.")
    actual_hash = sha256_file(apk)
    if actual_hash != expected_hash:
        raise ProfilerError("ProfilerBuildHashMismatch", "APK SHA-256 differs from the verified build report.")
    revision = report.get("sourceRevision")
    if not isinstance(revision, str) or not re.fullmatch(r"(?:[0-9a-f]{40}|[0-9a-f]{64})", revision):
        raise ProfilerError("ProfilerSourceRevisionMissing",
            "Build report must bind the capture to a full Git source revision.")
    build_id, export_id = report.get("buildId"), report.get("exportId")
    if not isinstance(build_id, str) or not build_id or not isinstance(export_id, str) or not export_id:
        raise ProfilerError("ProfilerBuildIdentityMissing", "Build and export IDs are required.")
    native_symbols = report.get("nativeSymbols")
    symbol_info = native_symbols.get("symbolManifest") if isinstance(native_symbols, dict) else None
    if (not isinstance(native_symbols, dict)
            or native_symbols.get("status") not in ("symbols-from-staged-unstripped-libraries", "archive-found")
            or not isinstance(symbol_info, dict)
            or symbol_info.get("status") != "build-id-and-dwarf-verified"):
        raise ProfilerError("ProfilerSymbolsMissing",
            "Profile build report must include a verified native symbol manifest paired with the APK.")
    symbol_path = Path(str(symbol_info.get("manifestPath", ""))).expanduser().resolve()
    symbol_hash = symbol_info.get("manifestSha256")
    if (not symbol_path.is_file() or not isinstance(symbol_hash, str)
            or not re.fullmatch(r"[0-9a-f]{64}", symbol_hash)
            or sha256_file(symbol_path) != symbol_hash):
        raise ProfilerError("ProfilerSymbolManifestMismatch",
            "Native symbol manifest is missing or its SHA-256 differs from the verified build report.")
    symbol_manifest = read_json(symbol_path, "native symbol manifest")
    if (symbol_manifest.get("schema") != "gplatform.android-native-symbol-manifest.v1"
            or symbol_manifest.get("variant") != "profile"
            or symbol_manifest.get("sourceRevision") != revision
            or symbol_manifest.get("exportId") != export_id
            or symbol_manifest.get("artifactSha256") != actual_hash
            or symbol_manifest.get("integrity") != "sha256-and-elf-build-id-matched"
            or not isinstance(symbol_manifest.get("nativeArtifacts"), list)
            or not symbol_manifest["nativeArtifacts"]):
        raise ProfilerError("ProfilerSymbolIdentityMismatch",
            "Native symbol manifest is not bound to this Profile build, source revision and APK.")
    return {
        "variant": report["variant"], "buildId": build_id, "exportId": export_id,
        "sourceRevision": revision, "applicationId": package,
        "apk": {"fileName": apk.name, "sha256": actual_hash, "sizeBytes": apk.stat().st_size},
        "manifestPolicy": {"debuggable": expected_debuggable, "profileable": expected_profileable},
        "nativeSymbols": {"manifestSha256": symbol_hash,
                          "nativeArtifactCount": len(symbol_manifest["nativeArtifacts"]),
                          "abiInventory": symbol_manifest.get("abiInventory", [])},
        "signingCertificateSha256": (artifact.get("signature") or {}).get("certificateSha256"),
    }


def prepare_session(*, project_dir: Path, build_report: Path, serial: str,
                    package: str, scenario_id: str, output: Path) -> dict:
    if not re.fullmatch(r"[A-Za-z0-9._:-]{1,160}", scenario_id or ""):
        raise ProfilerError("InvalidScenarioId", "Scenario ID must be 1..160 safe printable characters.")
    scenario_definition = load_scenario(scenario_id)
    build = verified_build(build_report.resolve(strict=True), package)
    try:
        adb_path, _ = adb._toolchain_adb(project_dir.resolve(strict=True))
        device = adb.device_details(adb_path, serial)
    except adb.AdbError as exc:
        raise ProfilerError(exc.code, str(exc)) from exc
    if device["apiLevel"] < 29:
        raise ProfilerError("ProfileableApiUnsupported",
            "The selected Android device is below API 29 and cannot use the required shell-profileable workflow.")
    device["serialSha256"] = hashlib.sha256(serial.encode("utf-8")).hexdigest()
    device.pop("serial", None)
    installed = adb._adb(adb_path, serial, "shell", "pm", "path", package, timeout=15, check=False)
    if installed.returncode != 0 or not installed.stdout.strip().startswith("package:"):
        raise ProfilerError("ProfilerPackageNotInstalled",
            "The exact verified applicationId is not installed on the selected device.")
    powerstats = adb._adb(adb_path, serial, "shell", "dumpsys", "powerstats",
                          timeout=15, check=False)
    thermal = adb._adb(adb_path, serial, "shell", "dumpsys", "thermalservice",
                       timeout=15, check=False)
    session = {
        "schema": SCHEMA, "status": "prepared", "createdAtUtc": utc_now(),
        "captureTool": "Android Studio Profiler",
        "build": build,
        "device": device,
        "scenario": {
            **scenario_definition,
            "repeatability": "operator-guided",
            "instructions": scenario_definition["steps"]
        },
        "capabilities": {
            "cpu": {"status": "not-verified", "captureMode": "sampling-recommended"},
            "memory": {"status": "not-verified",
                       "scopeNote": "Interpret Java/Kotlin heap, native heap, RSS/PSS and GPU allocations separately."},
            "systemTrace": {"status": "not-verified"},
            "powerRails": {
                "status": "not-verified",
                "probe": "dumpsys powerstats",
                "probeResponded": powerstats.returncode == 0 and bool(powerstats.stdout.strip()),
                "thermalServiceResponded": thermal.returncode == 0 and bool(thermal.stdout.strip()),
                "attribution": "device-level",
                "appExclusivePowerClaim": False,
                "note": "A PowerStats service response does not prove ODPM rail availability or app-exclusive energy attribution. Record only what the device and Profiler UI actually expose."
            }
        },
        "privacy": {
            "automaticUpload": False,
            "heapDumpExport": "not-included",
            "externalTraceSharingRequiresConsent": True,
            "sensitiveDevicePathsStored": False
        },
        "artifacts": {"trace": None, "metrics": None},
        "sessionNotes": ""
    }
    atomic_json(output, session)
    return {"status": "prepared", "sessionFile": str(output.resolve()),
            "buildId": build["buildId"], "device": device["model"], "scenarioId": scenario_id}


def validate_prepared_session(session: dict) -> None:
    if session.get("schema") != SCHEMA or session.get("status") != "prepared":
        raise ProfilerError("ProfilerSessionStateInvalid",
            "Only a prepared GPlatform Android Studio Profiler session can be completed.")
    build = session.get("build")
    device = session.get("device")
    scenario = session.get("scenario")
    capabilities = session.get("capabilities")
    privacy = session.get("privacy")
    artifacts = session.get("artifacts")
    if not all(isinstance(value, dict) for value in
               (build, device, scenario, capabilities, privacy, artifacts)):
        raise ProfilerError("ProfilerSessionStateInvalid",
            "Prepared session is missing a required evidence object.")
    apk = build.get("apk")
    manifest_policy = build.get("manifestPolicy")
    symbols = build.get("nativeSymbols")
    if (build.get("variant") != "profile"
            or not all(isinstance(build.get(key), str) and build[key]
                       for key in ("buildId", "exportId", "sourceRevision", "applicationId"))
            or not isinstance(apk, dict)
            or not isinstance(apk.get("fileName"), str) or not apk["fileName"]
            or not isinstance(apk.get("sha256"), str)
            or not re.fullmatch(r"[0-9a-f]{64}", apk["sha256"])
            or type(apk.get("sizeBytes")) is not int or apk["sizeBytes"] < 1
            or not isinstance(manifest_policy, dict)
            or manifest_policy.get("debuggable") is not False
            or manifest_policy.get("profileable") is not True
            or not isinstance(symbols, dict)
            or not isinstance(symbols.get("manifestSha256"), str)
            or not re.fullmatch(r"[0-9a-f]{64}", symbols["manifestSha256"])
            or type(symbols.get("nativeArtifactCount")) is not int or symbols["nativeArtifactCount"] < 1
            or not isinstance(symbols.get("abiInventory"), list) or not symbols["abiInventory"]):
        raise ProfilerError("ProfilerSessionBuildInvalid",
            "Prepared session must retain a verified non-debuggable, shell-profileable Profile build and native symbols.")
    if (not isinstance(device.get("serialSha256"), str)
            or not re.fullmatch(r"[0-9a-f]{64}", device["serialSha256"])
            or "serial" in device or device.get("state") != "device"
            or not isinstance(device.get("manufacturer"), str) or not device["manufacturer"]
            or not isinstance(device.get("model"), str) or not device["model"]
            or type(device.get("apiLevel")) is not int or device["apiLevel"] < 29
            or not isinstance(device.get("abis"), list) or not device["abis"]):
        raise ProfilerError("ProfilerSessionDeviceInvalid",
            "Prepared session must identify an authorized supported device without storing its raw serial.")
    if (not isinstance(scenario.get("id"), str) or not scenario["id"]
            or type(scenario.get("warmupSeconds")) is not int or scenario["warmupSeconds"] < 0
            or type(scenario.get("captureSeconds")) is not int or scenario["captureSeconds"] < 1
            or type(scenario.get("repeatCount")) is not int or scenario["repeatCount"] < 1
            or not isinstance(scenario.get("measurementFocus"), list) or not scenario["measurementFocus"]
            or not isinstance(scenario.get("steps"), list) or not scenario["steps"]
            or scenario.get("repeatability") != "operator-guided"
            or not isinstance(scenario.get("instructions"), list) or not scenario["instructions"]):
        raise ProfilerError("ProfilerSessionScenarioInvalid",
            "Prepared session must contain a complete repeatable scenario definition.")
    if (not all(isinstance(capabilities.get(key), dict)
                    for key in ("cpu", "memory", "systemTrace", "powerRails"))
            or capabilities["powerRails"].get("status") not in ("available", "unsupported", "not-verified")
            or capabilities["powerRails"].get("attribution") not in ("device-level", "unknown")
            or capabilities["powerRails"].get("appExclusivePowerClaim") is not False):
        raise ProfilerError("ProfilerSessionCapabilitiesInvalid",
            "Prepared session must retain CPU, memory, system-trace and honest power capability records.")
    if (privacy.get("automaticUpload") is not False
            or privacy.get("heapDumpExport") != "not-included"
            or privacy.get("externalTraceSharingRequiresConsent") is not True
            or privacy.get("sensitiveDevicePathsStored") is not False):
        raise ProfilerError("ProfilerSessionPrivacyInvalid",
            "Prepared session does not satisfy the required trace and device privacy policy.")
    if ("trace" not in artifacts or "metrics" not in artifacts
            or artifacts.get("trace") is not None or artifacts.get("metrics") is not None):
        raise ProfilerError("ProfilerSessionArtifactsInvalid",
            "A prepared session must not already contain imported trace or metrics artifacts.")


def complete_session(*, session_path: Path, trace_path: Path, output: Path,
                     metrics_path: Path | None = None, odpm_status: str = "not-verified",
                     odpm_scope: str = "unknown") -> dict:
    # Reject unsafe evidence types and false power-attribution claims before
    # inspecting session completeness. A heap dump must never be treated as a
    # trace merely because the accompanying session document is malformed.
    trace = trace_path.resolve(strict=True)
    if trace.suffix.lower() not in TRACE_SUFFIXES or trace.suffix.lower() in (".hprof", ".heapdump"):
        raise ProfilerError("ProfilerTraceTypeInvalid",
            "Import a supported Android Studio/Perfetto trace file; heap dumps are not accepted as trace artifacts.")
    if odpm_status not in ("available", "unsupported", "not-verified"):
        raise ProfilerError("OdpmStatusInvalid", "ODPM status must be available, unsupported or not-verified.")
    if odpm_status == "available" and odpm_scope != "device":
        raise ProfilerError("OdpmScopeInvalid",
            "Power-rail readings must be labelled device-level; app-exclusive attribution is not accepted.")
    session = read_json(session_path.resolve(strict=True), "Profiler session")
    validate_prepared_session(session)
    if not trace.is_file() or trace.stat().st_size <= 0 or trace.stat().st_size > MAX_TRACE_BYTES:
        raise ProfilerError("ProfilerTraceSizeInvalid", "Trace must be a non-empty file no larger than 2 GiB.")
    trace_record = {"fileName": trace.name, "format": trace.suffix.lower().lstrip("."),
                    "sizeBytes": trace.stat().st_size, "sha256": sha256_file(trace)}
    metrics_record = None
    if metrics_path is not None:
        metrics = metrics_path.resolve(strict=True)
        if not metrics.is_file() or metrics.stat().st_size <= 0 or metrics.stat().st_size > MAX_METRICS_BYTES:
            raise ProfilerError("ProfilerMetricsSizeInvalid", "Metrics export must be a non-empty JSON file no larger than 16 MiB.")
        if metrics.suffix.lower() != ".json":
            raise ProfilerError("ProfilerMetricsTypeInvalid", "Metrics evidence must be a JSON export.")
        read_json(metrics, "Profiler metrics export")
        metrics_record = {"fileName": metrics.name, "sizeBytes": metrics.stat().st_size,
                          "sha256": sha256_file(metrics)}
    session["status"] = "trace-imported"
    session["completedAtUtc"] = utc_now()
    session["artifacts"] = {"trace": trace_record, "metrics": metrics_record}
    session["capabilities"]["powerRails"]["status"] = odpm_status
    session["capabilities"]["powerRails"]["attribution"] = "device-level" if odpm_status == "available" else "unknown"
    session["capabilities"]["powerRails"]["appExclusivePowerClaim"] = False
    session["analysisStatus"] = "pending-review"
    atomic_json(output, session)
    return {"status": "trace-imported", "sessionFile": str(output.resolve()),
            "traceSha256": trace_record["sha256"], "metricsImported": metrics_record is not None,
            "analysisStatus": "pending-review"}


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="Evidence-bound Android Studio Profiler session workflow.")
    parser.add_argument("--project-dir", type=Path, required=True)
    sub = parser.add_subparsers(dest="command", required=True)
    prepare = sub.add_parser("prepare")
    prepare.add_argument("--build-report", type=Path, required=True)
    prepare.add_argument("--serial", required=True)
    prepare.add_argument("--package", required=True)
    prepare.add_argument("--scenario-id", required=True)
    prepare.add_argument("--output", type=Path, required=True)
    complete = sub.add_parser("complete")
    complete.add_argument("--session", type=Path, required=True)
    complete.add_argument("--trace", type=Path, required=True)
    complete.add_argument("--metrics", type=Path)
    complete.add_argument("--odpm-status", choices=("available", "unsupported", "not-verified"), default="not-verified")
    complete.add_argument("--odpm-scope", choices=("device", "unknown"), default="unknown")
    complete.add_argument("--output", type=Path, required=True)
    args = parser.parse_args(argv)
    try:
        if args.command == "prepare":
            result = prepare_session(project_dir=args.project_dir, build_report=args.build_report,
                serial=args.serial, package=args.package, scenario_id=args.scenario_id, output=args.output)
        else:
            result = complete_session(session_path=args.session, trace_path=args.trace,
                output=args.output, metrics_path=args.metrics,
                odpm_status=args.odpm_status, odpm_scope=args.odpm_scope)
        print(json.dumps(result, indent=2, ensure_ascii=False))
        return 0
    except (ProfilerError, adb.AdbError, OSError, ValueError) as exc:
        print(json.dumps({"schema": SCHEMA, "status": "failed",
            "errorCode": getattr(exc, "code", "ProfilerWorkflowFailed"), "error": str(exc)},
            ensure_ascii=False), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
