#!/usr/bin/env python3
"""Safe, auditable Android device deployment orchestration for GPlatform.

ADB is a host-side transport. This module never installs an ADB daemon in the
application, never accepts an arbitrary shell command, and never equates process
start with game/runtime readiness.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import shutil
import signal
import subprocess
import sys
import time
import uuid
import threading
from collections import deque
import zipfile
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

from gplatform_android_toolchain import resolve_toolchain, ToolchainError

PACKAGE_RE = re.compile(r"^[A-Za-z][A-Za-z0-9_]*(?:\.[A-Za-z][A-Za-z0-9_]*)+$")
SERIAL_RE = re.compile(r"^[A-Za-z0-9._:-]{1,160}$")
ABI_SET = {"arm64-v8a", "armeabi-v7a", "x86", "x86_64"}
MAX_CAPTURE_BYTES = 8 * 1024 * 1024


class AdbError(RuntimeError):
    def __init__(self, code: str, message: str, *, stage: str = "adb"):
        super().__init__(message)
        self.code, self.stage = code, stage


def _utc() -> str:
    return datetime.now(timezone.utc).isoformat()


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def _filter_logcat(data: bytes, package: str) -> bytes:
    lines = data.decode("utf-8", "replace").splitlines()
    system_markers = ("androidruntime", "activitytaskmanager", "activitymanager",
                      "fatal exception", " tombstoned", "crash_dump", "libc",
                      "linker", "vulkan", "opengles", "openglrenderer",
                      "audiotrack", "gameactivity", "gplatform", "debug:")
    selected = []
    continuation = 0
    for line in lines:
        lower = line.lower()
        if continuation:
            is_stack_line = (package.lower() in lower
                             or any(marker in lower for marker in system_markers)
                             or line.startswith((" ", "\t")))
            if is_stack_line:
                selected.append(line)
                continuation -= 1
                continue
            continuation = 0
        if package.lower() in lower or any(marker in lower for marker in system_markers):
            selected.append(line)
            if any(marker in lower for marker in ("fatal exception", "signal ", "tombstone", "crash_dump")):
                continuation = 40
    return ("\n".join(selected) + ("\n" if selected else "")).encode("utf-8")


def _redact_logcat(data: bytes) -> tuple[bytes, int]:
    text = data.decode("utf-8", "replace")
    patterns = [
        re.compile(r"(?i)\b(password|passwd|token|access_token|refresh_token|authorization|cookie|secret|pairing.?code)\b\s*[:=]\s*([^\s,;]+)"),
        re.compile(r"(?i)\bBearer\s+[A-Za-z0-9._~+/-]+=*"),
        re.compile(r"\b[A-Z0-9._%+-]+@[A-Z0-9.-]+\.[A-Z]{2,}\b", re.I),
    ]
    count = 0
    for pattern in patterns:
        text, changed = pattern.subn(lambda m: (m.group(1) + "=<redacted>" if m.lastindex else "<redacted>"), text)
        count += changed
    return text.encode("utf-8"), count


def _atomic_json(path: Path, value: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_suffix(path.suffix + ".tmp")
    temp.write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    os.replace(temp, path)


def _toolchain_adb(project_dir: Path | None = None) -> tuple[Path, dict]:
    try:
        report = resolve_toolchain(project_dir=project_dir)
    except (OSError, ValueError, ToolchainError) as exc:
        raise AdbError("ToolchainResolutionFailed", str(exc), stage="ResolvingAdb") from exc
    component = next((x for x in report.get("components", [])
                      if x.get("name") == "android-platform-tools"), None)
    raw = component.get("resolvedPath") if component else None
    if not raw:
        raise AdbError("AdbNotFound", "Android SDK Platform-Tools adb was not resolved. Configure sdk.dir or ANDROID_SDK_ROOT.", stage="ResolvingAdb")
    adb = Path(raw)
    if not adb.is_file():
        raise AdbError("AdbNotFound", f"Resolved adb executable does not exist: {adb}", stage="ResolvingAdb")
    if os.name != "nt" and not os.access(adb, os.X_OK):
        raise AdbError("AdbPermissionDenied", f"Resolved adb is not executable: {adb}", stage="ResolvingAdb")
    return adb, component


def _run(command: list[str], *, timeout: int = 30, max_output: int = MAX_CAPTURE_BYTES,
         check: bool = True) -> subprocess.CompletedProcess:
    try:
        result = subprocess.run(command, capture_output=True, text=True, errors="replace",
                                timeout=timeout, shell=False)
    except subprocess.TimeoutExpired as exc:
        raise AdbError("CommandTimeout", f"ADB command timed out after {timeout}s: {Path(command[0]).name}", stage="Transport") from exc
    except OSError as exc:
        raise AdbError("AdbExecutionFailed", f"Cannot execute ADB: {exc}", stage="Transport") from exc
    output_size = len(result.stdout.encode("utf-8", "replace")) + len(result.stderr.encode("utf-8", "replace"))
    if output_size > max_output:
        raise AdbError("OutputLimitExceeded", f"ADB output exceeded {max_output} bytes", stage="Transport")
    if check and result.returncode:
        detail = (result.stderr or result.stdout)[-4000:].strip()
        code = "DeviceUnauthorized" if "unauthorized" in detail.lower() else "AdbCommandFailed"
        raise AdbError(code, detail or f"ADB exited with code {result.returncode}", stage="Transport")
    return result


def _adb(adb: Path, serial: str | None, *args: str, timeout: int = 30,
         check: bool = True, max_output: int = MAX_CAPTURE_BYTES) -> subprocess.CompletedProcess:
    command = [str(adb)]
    if serial is not None:
        if not SERIAL_RE.fullmatch(serial):
            raise AdbError("InvalidDeviceSerial", "Device serial contains unsupported characters.", stage="ValidatingDevice")
        command += ["-s", serial]
    command.extend(args)
    return _run(command, timeout=timeout, max_output=max_output, check=check)


def capture_screenshot(adb: Path, serial: str, output: Path, scenario_id: str) -> dict:
    if not SERIAL_RE.fullmatch(serial or ""):
        raise AdbError("InvalidDeviceSerial", "Select one explicit ADB serial.", stage="ValidatingDevice")
    if (not isinstance(scenario_id, str) or not scenario_id.strip() or len(scenario_id) > 160
            or any(ord(character) < 32 for character in scenario_id)):
        raise AdbError("InvalidScenario", "Screenshot scenario ID must contain 1..160 printable characters.", stage="ValidatingScreenshot")
    device = device_details(adb, serial)
    display_dump = _adb(adb, serial, "shell", "dumpsys", "display", timeout=20, check=False).stdout
    rotation_match = re.search(r"\bmCurrentOrientation=(\d+)", display_dump)
    if not rotation_match:
        rotation_result = _adb(adb, serial, "shell", "settings", "get", "system", "user_rotation", timeout=12, check=False)
        rotation_match = re.fullmatch(r"\s*([0-3])\s*", rotation_result.stdout)
    auto_rotation = _adb(adb, serial, "shell", "settings", "get", "system", "accelerometer_rotation",
                          timeout=12, check=False).stdout.strip()
    wm_size = _adb(adb, serial, "shell", "wm", "size", timeout=12, check=False).stdout.strip()
    wm_density = _adb(adb, serial, "shell", "wm", "density", timeout=12, check=False).stdout.strip()
    rotation = int(rotation_match.group(1)) if rotation_match else None
    if (rotation not in (0, 1, 2, 3) or auto_rotation not in ("0", "1")
            or not wm_size or not wm_density
            or any(not isinstance(device.get(key), str) or not device[key].strip()
                   for key in ("manufacturer", "model", "androidRelease", "hardware"))):
        raise AdbError("ScreenshotDisplayProvenanceUnavailable",
            "Device identity, display rotation, auto-rotation, logical size and density must be readable before a visual baseline can be accepted.",
            stage="ValidatingScreenshot")
    display = {
        "rotation": rotation, "accelerometerRotation": auto_rotation,
        "wmSize": wm_size, "wmDensity": wm_density,
    }
    command = [str(adb), "-s", serial, "exec-out", "screencap", "-p"]
    try:
        result = subprocess.run(command, capture_output=True, timeout=35, shell=False)
    except subprocess.TimeoutExpired as exc:
        raise AdbError("ScreenshotTimeout", "Android screenshot capture exceeded 35 seconds.", stage="CapturingScreenshot") from exc
    except OSError as exc:
        raise AdbError("ScreenshotCaptureFailed", f"Cannot execute ADB screenshot capture: {exc}", stage="CapturingScreenshot") from exc
    if result.returncode != 0:
        detail = result.stderr.decode("utf-8", "replace")[-2000:].strip()
        raise AdbError("ScreenshotCaptureFailed", detail or "ADB screencap failed.", stage="CapturingScreenshot")
    data = result.stdout
    if len(data) < 33 or len(data) > 64 * 1024 * 1024 or data[:8] != b"\x89PNG\r\n\x1a\n":
        raise AdbError("ScreenshotInvalidPng", "ADB did not return a bounded PNG screenshot.", stage="ValidatingScreenshot")
    width, height = int.from_bytes(data[16:20], "big"), int.from_bytes(data[20:24], "big")
    if data[12:16] != b"IHDR" or not (1 <= width <= 16384 and 1 <= height <= 16384):
        raise AdbError("ScreenshotInvalidDimensions", "ADB screenshot PNG dimensions are invalid.", stage="ValidatingScreenshot")
    if output.suffix.lower() != ".png":
        raise AdbError("ScreenshotOutputExtensionInvalid", "Screenshot destination must use a .png extension.", stage="ValidatingScreenshot")
    destination = output.expanduser().resolve()
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = destination.with_name(destination.name + ".capture.tmp")
    try:
        with temporary.open("wb") as stream:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, destination)
    finally:
        try:
            temporary.unlink()
        except FileNotFoundError:
            pass
    image_hash = hashlib.sha256(data).hexdigest()
    serial_ref = hashlib.sha256(serial.encode()).hexdigest()[:16]
    captured_at = _utc()
    sidecar = {
        "schema": "gplatform.android-screenshot.v1",
        "image": {"path": destination.name, "sha256": image_hash, "sizeBytes": len(data),
                  "width": width, "height": height},
        "device": {key: value for key, value in device.items() if key != "serial"},
        "serialRef": serial_ref, "scenarioId": scenario_id.strip(),
        "display": display, "capturedAtUtc": captured_at,
    }
    sidecar_path = destination.with_name(destination.name + ".capture.json")
    sidecar_temporary = sidecar_path.with_name(sidecar_path.name + ".tmp")
    try:
        with sidecar_temporary.open("w", encoding="utf-8", newline="\n") as stream:
            json.dump(sidecar, stream, indent=2, ensure_ascii=False, allow_nan=False)
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(sidecar_temporary, sidecar_path)
    finally:
        try:
            sidecar_temporary.unlink()
        except FileNotFoundError:
            pass
    return {"path": str(destination), "sha256": image_hash, "sidecar": str(sidecar_path),
            "sizeBytes": len(data), "width": width, "height": height,
            "serialRef": serial_ref, "device": sidecar["device"],
            "scenarioId": scenario_id.strip(), "display": display,
            "capturedAtUtc": captured_at, "deviceLogsCleared": False}


def list_devices(adb: Path) -> list[dict]:
    version = _run([str(adb), "version"], timeout=12)
    if not re.search(r"Android Debug Bridge version\s+[0-9.]+", version.stdout + version.stderr, re.I):
        raise AdbError("AdbVersionUnrecognized", "adb version output is not recognized.", stage="ResolvingAdb")
    result = _run([str(adb), "devices", "-l"], timeout=20)
    devices = []
    for line in result.stdout.splitlines():
        line = line.strip()
        if not line or line.lower().startswith("list of devices"):
            continue
        parts = line.split()
        if len(parts) < 2:
            continue
        serial, state = parts[0], parts[1]
        attrs = {}
        for item in parts[2:]:
            if ":" in item:
                key, value = item.split(":", 1)
                attrs[key] = value
        devices.append({
            "serial": serial, "state": state,
            "transport": "emulator" if serial.startswith("emulator-") else ("tcp" if ":" in serial else "usb"),
            "model": attrs.get("model"), "product": attrs.get("product"),
            "device": attrs.get("device"),
            "authorized": state == "device",
            "selectable": state == "device" and bool(SERIAL_RE.fullmatch(serial))
        })
    return devices


def device_details(adb: Path, serial: str) -> dict:
    state = _adb(adb, serial, "get-state", timeout=12).stdout.strip()
    if state != "device":
        code = "DeviceUnauthorized" if state == "unauthorized" else "DeviceOffline"
        raise AdbError(code, f"Device {serial} is not authorized and online (state={state}).", stage="ValidatingDevice")
    props = {}
    for key in ("ro.product.manufacturer", "ro.product.model", "ro.build.version.release",
                "ro.build.version.sdk", "ro.product.cpu.abilist", "ro.hardware"):
        value = _adb(adb, serial, "shell", "getprop", key, timeout=12).stdout.strip()
        props[key] = value
    try:
        api = int(props["ro.build.version.sdk"])
    except ValueError as exc:
        raise AdbError("DeviceApiUnavailable", "Device API level is missing or invalid.", stage="ValidatingDevice") from exc
    abis = [x.strip() for x in props["ro.product.cpu.abilist"].split(",") if x.strip()]
    if not abis:
        raise AdbError("DeviceAbiUnavailable", "Device ABI inventory is empty.", stage="ValidatingDevice")
    return {
        "serial": serial, "state": state,
        "transport": "emulator" if serial.startswith("emulator-") else ("tcp" if ":" in serial else "usb"),
        "manufacturer": props["ro.product.manufacturer"],
        "model": props["ro.product.model"], "androidRelease": props["ro.build.version.release"],
        "apiLevel": api, "abis": abis, "hardware": props["ro.hardware"]
    }


def inspect_apk(apk: Path, *, expected_sha256: str, expected_package: str,
                expected_min_sdk: int | None = None) -> dict:
    if apk.suffix.lower() != ".apk":
        raise AdbError("UnsupportedArtifactType", "Only a validated APK can be installed. AAB files must first be converted to a device-specific APK set with the approved bundletool workflow.", stage="ValidatingArtifact")
    if not apk.is_file() or apk.stat().st_size <= 0:
        raise AdbError("ArtifactMissing", "APK is missing or empty.", stage="ValidatingArtifact")
    actual_hash = _sha256(apk)
    if not re.fullmatch(r"[0-9a-f]{64}", expected_sha256 or "") or actual_hash != expected_sha256:
        raise AdbError("ArtifactHashMismatch", "APK SHA-256 does not match the caller's export/build manifest.", stage="ValidatingArtifact")
    if not PACKAGE_RE.fullmatch(expected_package or ""):
        raise AdbError("InvalidPackageId", "Expected applicationId is invalid.", stage="ValidatingArtifact")
    try:
        with zipfile.ZipFile(apk) as archive:
            bad = archive.testzip()
            if bad:
                raise AdbError("CorruptApk", f"APK ZIP integrity failed at {bad}.", stage="ValidatingArtifact")
            names = archive.namelist()
            abis = sorted({m.group(1) for name in names
                           if (m := re.match(r"^lib/([^/]+)/[^/]+\.so$", name)) and m.group(1) in ABI_SET})
            if "AndroidManifest.xml" not in names:
                raise AdbError("ApkManifestMissing", "APK has no AndroidManifest.xml.", stage="ValidatingArtifact")
            if not abis:
                raise AdbError("NativeLibrariesMissing", "APK contains no supported ABI-scoped native GPlatform libraries.", stage="ValidatingArtifact")
    except zipfile.BadZipFile as exc:
        raise AdbError("CorruptApk", "APK is not a valid ZIP container.", stage="ValidatingArtifact") from exc
    return {"path": str(apk.resolve()), "sha256": actual_hash, "sizeBytes": apk.stat().st_size,
            "packageId": expected_package, "abis": abis, "manifestPresent": True,
            "metadataVerification": "package-and-minSdk-must-be-verified-by-aapt2-before-deploy"}


def verify_apk_metadata(apk: Path, aapt2: Path, expected_package: str,
                        expected_min_sdk: int | None = None) -> dict:
    result = _run([str(aapt2), "dump", "badging", str(apk)], timeout=30)
    text = result.stdout
    package = re.search(r"^package: name='([^']+)' versionCode='([^']*)' versionName='([^']*)'", text, re.M)
    sdk = re.search(r"^sdkVersion:'(\d+)'", text, re.M)
    target_sdk = re.search(r"^targetSdkVersion:'(\d+)'", text, re.M)
    launchable = re.search(r"^launchable-activity: name='([^']+)'", text, re.M)
    if not package:
        raise AdbError("ApkMetadataUnreadable", "aapt2 could not read APK package metadata.", stage="ValidatingArtifact")
    if package.group(1) != expected_package:
        raise AdbError("PackageIdMismatch", f"APK package {package.group(1)} differs from expected {expected_package}.", stage="ValidatingArtifact")
    if not package.group(2).isdigit() or int(package.group(2)) <= 0 or not package.group(3):
        raise AdbError("ApkVersionInvalid", "APK versionCode must be positive and versionName must be non-empty.", stage="ValidatingArtifact")
    if not sdk or not target_sdk:
        raise AdbError("ApkSdkMetadataUnavailable", "aapt2 did not report both APK minSdk and targetSdk.", stage="ValidatingArtifact")
    min_sdk = int(sdk.group(1))
    target_sdk_value = int(target_sdk.group(1))
    if expected_min_sdk is not None and min_sdk != expected_min_sdk:
        raise AdbError("MinSdkMismatch", f"APK minSdk {min_sdk} differs from export manifest {expected_min_sdk}.", stage="ValidatingArtifact")
    return {"packageId": package.group(1), "versionCode": package.group(2),
            "versionName": package.group(3), "minSdk": min_sdk,
            "targetSdk": target_sdk_value,
            "launchableActivity": launchable.group(1) if launchable else None}


def verify_signature(apk: Path, apksigner: Path, java: Path | None = None) -> dict:
    command = ([str(java), "-jar", str(apksigner)] if apksigner.suffix.lower() == ".jar" and java
               else [str(apksigner)])
    if apksigner.suffix.lower() == ".jar" and java is None:
        raise AdbError("JdkUnavailable", "Windows apksigner.jar requires the locked JDK Java launcher.", stage="ValidatingArtifact")
    result = _run(command + ["verify", "--verbose", "--print-certs", str(apk)], timeout=45)
    output = result.stdout + result.stderr
    match = re.search(r"certificate SHA-256 digest:\s*([0-9a-f]{64})", output, re.I)
    if not match:
        raise AdbError("SignatureFingerprintUnavailable", "apksigner did not return the signing certificate SHA-256.", stage="ValidatingArtifact")
    return {"verified": True, "certificateSha256": match.group(1).lower()}


def _validate_build_report(report_path: Path, apk: Path, *, expected_sha256: str,
                           package: str, metadata: dict, variant: str,
                           signature: dict, export_id: str | None,
                           build_id: str | None,
                           expected_cert_sha256: str | None) -> dict:
    if not report_path.is_file():
        raise AdbError("BuildReportMissing", "The Level 2 Android build report is required and must exist.", stage="ValidatingArtifact")
    try:
        report = json.loads(report_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise AdbError("BuildReportUnreadable", f"Cannot read Android build report: {exc}", stage="ValidatingArtifact") from exc
    if not isinstance(report, dict) or report.get("schema") != "gplatform.android-build-report.v1" or report.get("status") != "verified":
        raise AdbError("BuildReportUnverified", "Build report schema/status is not a verified GPlatform Android build.", stage="ValidatingArtifact")
    artifact = report.get("artifact")
    if not isinstance(artifact, dict):
        raise AdbError("BuildReportArtifactMissing", "Verified build report has no artifact object.", stage="ValidatingArtifact")
    policy = artifact.get("manifestPolicy")
    report_signature = artifact.get("signature")
    if not isinstance(policy, dict) or not isinstance(report_signature, dict):
        raise AdbError("BuildReportPolicyMissing", "Build report lacks APK manifest policy or signature evidence.", stage="ValidatingArtifact")
    if not isinstance(report.get("buildId"), str) or not report["buildId"] or not isinstance(report.get("exportId"), str) or not report["exportId"]:
        raise AdbError("BuildReportIdentityMissing", "Build report must contain non-empty buildId and exportId.", stage="ValidatingArtifact")
    if report.get("artifactKind") != "apk" or artifact.get("kind") != "apk":
        raise AdbError("BuildReportArtifactTypeMismatch", "ADB deploy requires the APK artifact from a verified APK build report.", stage="ValidatingArtifact")
    if report.get("variant") != variant:
        raise AdbError("BuildReportVariantMismatch", "Build report variant differs from the selected deployment variant.", stage="ValidatingArtifact")
    if Path(str(artifact.get("path", ""))).resolve() != apk.resolve():
        raise AdbError("BuildReportArtifactPathMismatch", "Selected APK path is not the exact artifact recorded in the build report.", stage="ValidatingArtifact")
    if artifact.get("sha256") != expected_sha256 or _sha256(apk) != expected_sha256:
        raise AdbError("BuildReportArtifactHashMismatch", "APK SHA-256 does not match the verified build report.", stage="ValidatingArtifact")
    expected_debuggable = variant == "debug"
    if policy.get("debuggable") is not expected_debuggable:
        raise AdbError("BuildReportDebuggableMismatch",
                       "APK debuggable manifest policy does not match the selected Debug/Profile/Release variant.",
                       stage="ValidatingArtifact")
    expected_profileable = variant == "profile"
    if policy.get("profileable") is not expected_profileable:
        raise AdbError("BuildReportProfileableMismatch",
                       "APK profileable manifest policy does not match the selected Debug/Profile/Release variant.",
                       stage="ValidatingArtifact")
    if (policy.get("applicationId") != package
            or policy.get("versionCode") != int(metadata["versionCode"])
            or policy.get("versionName") != metadata["versionName"]):
        raise AdbError("BuildReportPackageMismatch", "APK package/version metadata differs from the verified build report.", stage="ValidatingArtifact")
    if policy.get("minSdk") != metadata["minSdk"]:
        raise AdbError("BuildReportMinSdkMismatch", "APK minSdk differs from the verified build report.", stage="ValidatingArtifact")
    if policy.get("targetSdk") != metadata["targetSdk"]:
        raise AdbError("BuildReportTargetSdkMismatch", "APK targetSdk differs from the verified build report.", stage="ValidatingArtifact")
    if report.get("exportId") != export_id and export_id is not None:
        raise AdbError("BuildReportExportMismatch", "Supplied exportId differs from the build report.", stage="ValidatingArtifact")
    if report.get("buildId") != build_id and build_id is not None:
        raise AdbError("BuildReportIdMismatch", "Supplied buildId differs from the build report.", stage="ValidatingArtifact")
    if report_signature.get("certificateSha256") != signature.get("certificateSha256"):
        raise AdbError("BuildReportSignerMismatch", "APK signer differs from the signer recorded by the build report.", stage="ValidatingArtifact")
    if variant == "release":
        if report_signature.get("approvedCertificatePin") != "matched":
            raise AdbError("BuildReportReleasePinUnverified", "Release build report does not prove its manifest signing-certificate pin matched.", stage="ValidatingArtifact")
        if not expected_cert_sha256:
            raise AdbError("SigningCertificatePinRequired", "Release deployment requires the approved manifest certificate SHA-256.", stage="ValidatingArtifact")
    if expected_cert_sha256 is not None:
        if not re.fullmatch(r"[0-9a-fA-F]{64}", expected_cert_sha256):
            raise AdbError("InvalidSigningCertificatePin", "Expected signing certificate pin must be 64 hexadecimal characters.", stage="ValidatingArtifact")
        if signature["certificateSha256"] != expected_cert_sha256.lower():
            raise AdbError("SigningCertificateMismatch", "APK signer does not match the expected manifest certificate SHA-256.", stage="ValidatingArtifact")
    return {
        "path": str(report_path.resolve()), "sha256": _sha256(report_path),
        "buildId": report["buildId"], "exportId": report["exportId"],
        "variant": report["variant"], "artifactSha256": artifact["sha256"],
        "signingCertificatePin": "matched" if expected_cert_sha256 else "build-report-signer-matched"
    }


def _device_compatible(device: dict, artifact: dict, metadata: dict) -> None:
    if metadata.get("minSdk") is not None and device["apiLevel"] < metadata["minSdk"]:
        raise AdbError("DeviceApiTooLow", f"Device API {device['apiLevel']} is below APK minSdk {metadata['minSdk']}.", stage="ValidatingDevice")
    if artifact["abis"] and not set(device["abis"]).intersection(artifact["abis"]):
        raise AdbError("NoMatchingAbi", "APK native ABIs do not intersect the selected device ABI list.", stage="ValidatingDevice")


def _verify_installed(adb: Path, serial: str, package: str,
                      expected_version_code: str | None = None) -> dict:
    paths = _adb(adb, serial, "shell", "pm", "path", package, timeout=20).stdout.splitlines()
    clean = [line.partition(":")[2].strip() for line in paths if line.startswith("package:")]
    if not clean:
        raise AdbError("InstallVerificationFailed", f"Package Manager cannot find installed package {package}.", stage="VerifyingInstall")
    dump = _adb(adb, serial, "shell", "dumpsys", "package", package, timeout=25, max_output=2 * 1024 * 1024).stdout
    version = re.search(r"\bversionCode=(\d+)", dump)
    installed_version = version.group(1) if version else None
    if expected_version_code is not None and installed_version != str(expected_version_code):
        raise AdbError("InstalledVersionMismatch",
                       f"Installed versionCode {installed_version} differs from APK versionCode {expected_version_code}.",
                       stage="VerifyingInstall")
    return {"verified": True, "packagePaths": clean, "versionCode": installed_version}



def _qualified_activity(package: str, activity: str) -> str:
    if activity.startswith("."):
        # Resolve the short activity against the exported application namespace.
        return package.rsplit(".", 1)[0] + activity
    if activity.startswith(package + "."):
        return activity
    raise AdbError("InvalidLaunchComponent", "Activity must be package-relative or fully qualified within the expected package.", stage="ValidatingArtifact")


def _launch_component(package: str, component: str) -> str:
    if not PACKAGE_RE.fullmatch(package):
        raise AdbError("InvalidPackageId", "Invalid applicationId.", stage="ValidatingArtifact")
    if not component or len(component) > 512 or any(c.isspace() for c in component) or component.startswith("-"):
        raise AdbError("InvalidLaunchComponent", "Launch component must be an explicit package/activity component.", stage="ValidatingArtifact")
    if "/" in component:
        left, right = component.split("/", 1)
        if left != package or not right:
            raise AdbError("InvalidLaunchComponent", "Launch component package must match the expected applicationId.", stage="ValidatingArtifact")
        activity = right
    else:
        activity = component
    if not re.fullmatch(r"(?:\.[A-Za-z_][A-Za-z0-9_.$]*|[A-Za-z_][A-Za-z0-9_.$]*)", activity):
        raise AdbError("InvalidLaunchComponent", "Launch activity contains unsupported characters.", stage="ValidatingArtifact")
    return package + "/" + _qualified_activity(package, activity)


def _runtime_readiness_marker_pids(log_data: bytes) -> dict[str, set[str]]:
    markers = {"surfaceFramePresented": set(), "runtimeReady": set()}
    for line in log_data.decode("utf-8", "replace").splitlines():
        match = re.match(r"^\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d+\s+(\d+)\s+\d+\s+[VDIWEF]\s+", line)
        if not match:
            continue
        pid = match.group(1)
        if "GPLATFORM_ANDROID_SURFACE_FRAME_PRESENTED" in line:
            markers["surfaceFramePresented"].add(pid)
        if "GPLATFORM_ANDROID_RUNTIME_READY" in line:
            markers["runtimeReady"].add(pid)
    return markers


def _pid(adb: Path, serial: str, package: str) -> str | None:
    result = _adb(adb, serial, "shell", "pidof", package, timeout=8, check=False)
    value = result.stdout.strip()
    return value if result.returncode == 0 and re.fullmatch(r"[0-9 ]+", value) else None


def deploy(apk: Path, *, serial: str, package: str, component: str,
           expected_sha256: str, output: Path, build_report: Path,
           project_dir: Path | None = None,
           min_sdk: int | None = None, export_id: str | None = None,
           build_id: str | None = None, variant: str,
           expected_cert_sha256: str | None = None, replace: bool = True,
           log_capture: bool = True, require_runtime_ready: bool = False,
           timeout: int = 180) -> dict:
    session = str(uuid.uuid4())
    started = _utc()
    report: dict[str, Any] = {
        "schemaVersion": 1, "deploymentSessionId": session, "startedAtUtc": started,
        "projectId": None, "exportId": export_id, "buildId": build_id,
        "artifact": None, "adb": None, "device": {"serialRef": hashlib.sha256(serial.encode()).hexdigest()[:16]},
        "stages": {"deviceAuthorized": False, "previousProcessStopped": False, "artifactValidated": False, "installSucceeded": False,
                   "installVerified": False, "launchRequested": False, "processObserved": False,
                   "activityResumed": "not-checked", "nativeRuntimeInitialized": "not-verified",
                   "surfaceFramePresented": False, "runtimeReady": False, "smokeTestPassed": False},
        "logs": {"status": "not-started"}, "cleanup": {"status": "not-required"},
        "status": "created", "error": None
    }
    log_process = None
    log_chunks = deque()
    log_size = [0]
    log_markers = {"surfaceFramePresented": set(), "runtimeReady": set()}
    log_reader = None
    started_monotonic = time.monotonic()
    try:
        if require_runtime_ready and not log_capture:
            raise AdbError("RuntimeReadinessRequiresLogcat", "Runtime-ready deployment requires package-scoped Logcat capture.", stage="ValidatingDevice")
        adb, adb_record = _toolchain_adb(project_dir)
        version = _run([str(adb), "version"], timeout=12)
        version_output = version.stdout + version.stderr
        platform_tools_version = re.search(r"^Version\s+([0-9.]+)", version_output, re.M | re.I)
        protocol_version = re.search(r"Android Debug Bridge version\s+([0-9.]+)", version_output, re.I)
        if not protocol_version:
            raise AdbError("AdbVersionUnrecognized", "SDK-selected adb returned an unrecognized version string.", stage="ResolvingAdb")
        report["adb"] = {"path": str(adb),
                         "platformToolsVersion": platform_tools_version.group(1) if platform_tools_version else None,
                         "protocolVersion": protocol_version.group(1)}
        report["status"] = "discovering-device"
        devices = list_devices(adb)
        match = next((d for d in devices if d["serial"] == serial), None)
        if not match:
            raise AdbError("DeviceNotFound", f"Selected device {serial} is not present. No fallback device will be selected.", stage="ValidatingDevice")
        if not match["selectable"]:
            code = "DeviceUnauthorized" if match["state"] == "unauthorized" else "DeviceOffline"
            raise AdbError(code, f"Selected device state is {match['state']}; deployment requires authorized state=device.", stage="ValidatingDevice")
        device = device_details(adb, serial)
        report["device"].update({k: v for k, v in device.items() if k != "serial"})
        report["stages"]["deviceAuthorized"] = True
        report["status"] = "validating-artifact"
        artifact = inspect_apk(apk, expected_sha256=expected_sha256, expected_package=package)
        sdk = Path(project_dir).resolve() if project_dir else None
        # Reuse the resolver's exact SDK Build-Tools paths; no global PATH lookup.
        toolchain = resolve_toolchain(project_dir=project_dir)
        bt = next((x for x in toolchain["components"] if x.get("name") == "android-sdk-build-tools"), {})
        paths = bt.get("executablePaths", {})
        aapt2 = Path(paths["aapt2"]) if paths.get("aapt2") else None
        apksigner = Path(paths["apksigner"]) if paths.get("apksigner") else None
        jdk = next((x for x in toolchain["components"] if x.get("name") == "gradle-jdk"), {})
        java = Path(jdk["resolvedPath"]) if jdk.get("resolvedPath") else None
        if not aapt2 or not aapt2.is_file() or not apksigner or not apksigner.is_file():
            raise AdbError("BuildToolsUnavailable", "Locked SDK Build-Tools aapt2/apksigner are required for APK metadata and signature validation.", stage="ValidatingArtifact")
        metadata = verify_apk_metadata(apk, aapt2, package, min_sdk)
        requested_component = _launch_component(package, component)
        if not metadata.get("launchableActivity"):
            raise AdbError("LaunchActivityMissing", "APK manifest exposes no launchable Activity; deployment requires a generated launcher Activity contract.", stage="ValidatingArtifact")
        manifest_component = _launch_component(package, metadata["launchableActivity"])
        if requested_component != manifest_component:
            raise AdbError("LaunchComponentMismatch", f"Requested Activity {requested_component} differs from manifest launcher {manifest_component}.", stage="ValidatingArtifact")
        signature = verify_signature(apk, apksigner, java)
        if variant not in ("debug", "profile", "release"):
            raise AdbError("InvalidBuildVariant", "Build variant must be debug, profile or release.", stage="ValidatingArtifact")
        build_provenance = _validate_build_report(
            build_report, apk, expected_sha256=expected_sha256, package=package,
            metadata=metadata, variant=variant, signature=signature,
            export_id=export_id, build_id=build_id,
            expected_cert_sha256=expected_cert_sha256)
        report["exportId"] = build_provenance["exportId"]
        report["buildId"] = build_provenance["buildId"]
        signature["approvedCertificatePin"] = build_provenance["signingCertificatePin"]
        artifact["metadata"] = metadata
        artifact["variant"] = variant
        artifact["signature"] = signature
        artifact["buildProvenance"] = build_provenance
        _device_compatible(device, artifact, metadata)
        report["artifact"] = artifact
        report["stages"]["artifactValidated"] = True
        report["status"] = "installing"
        if require_runtime_ready:
            existing_package = _adb(adb, serial, "shell", "pm", "path", package,
                                    timeout=15, check=False)
            if existing_package.returncode == 0 and "package:" in existing_package.stdout:
                _adb(adb, serial, "shell", "am", "force-stop", package, timeout=20)
            # If not installed yet, there is no pre-existing process to contaminate the capture.
            report["stages"]["previousProcessStopped"] = True
        if log_capture:
            # Capture begins before installation/launch; no global log buffer is cleared.
            log_process = subprocess.Popen([str(adb), "-s", serial, "logcat", "-v", "threadtime", "-T", "1"],
                                           stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                           bufsize=0, shell=False)
            def drain_logcat():
                pending_line = b""
                while True:
                    chunk = log_process.stdout.read(65536)
                    if not chunk:
                        break
                    pending_line += chunk
                    lines = pending_line.split(b"\n")
                    pending_line = lines.pop()
                    if len(pending_line) > 16384:
                        pending_line = b""
                    for line in lines:
                        detected_markers = _runtime_readiness_marker_pids(line)
                        for marker_name, pids in detected_markers.items():
                            log_markers[marker_name].update(pids)
                    log_chunks.append(chunk)
                    log_size[0] += len(chunk)
                    while log_size[0] > MAX_CAPTURE_BYTES and log_chunks:
                        removed = log_chunks.popleft()
                        log_size[0] -= len(removed)
                if pending_line:
                    detected_markers = _runtime_readiness_marker_pids(pending_line)
                    for marker_name, pids in detected_markers.items():
                        log_markers[marker_name].update(pids)
            log_reader = threading.Thread(target=drain_logcat, name="gplatform-adb-logcat", daemon=True)
            log_reader.start()
        install_args = ["install"]
        if replace:
            install_args.append("-r")
        install_args.append(str(apk.resolve()))
        installed = _adb(adb, serial, *install_args, timeout=timeout)
        if "success" not in (installed.stdout + installed.stderr).lower():
            raise AdbError("InstallUnconfirmed", "ADB install returned success exit code without Package Manager Success confirmation.", stage="Installing")
        report["stages"]["installSucceeded"] = True
        report["install"] = {"exitCode": installed.returncode, "message": (installed.stdout + installed.stderr).strip()[-2000:], "replace": replace}
        report["status"] = "verifying-install"
        report["installVerification"] = _verify_installed(
            adb, serial, package, metadata["versionCode"])
        report["stages"]["installVerified"] = True
        report["status"] = "launching"
        launch = requested_component
        launch_result = _adb(adb, serial, "shell", "am", "start", "-W", "-n", launch, timeout=45)
        report["stages"]["launchRequested"] = True
        report["launch"] = {"component": launch, "exitCode": launch_result.returncode,
                            "output": launch_result.stdout[-3000:]}
        if ("Error:" in launch_result.stdout or "Exception" in launch_result.stdout
                or not re.search(r"^Status:\s*ok\s*$", launch_result.stdout, re.M | re.I)):
            raise AdbError("LaunchRejected", launch_result.stdout[-2000:] or "Activity Manager did not confirm Status: ok.", stage="Launching")
        report["status"] = "waiting-for-process"
        deadline = time.monotonic() + min(max(timeout, 10), 90)
        process_id = None
        while time.monotonic() < deadline:
            process_id = _pid(adb, serial, package)
            if process_id:
                break
            time.sleep(1)
        if process_id:
            report["stages"]["processObserved"] = True
            report["process"] = {"pid": process_id}
            report["status"] = "process-observed-runtime-unverified"
        else:
            raise AdbError("ProcessNotObserved", f"Package {package} did not expose a running PID before timeout.", stage="WaitingForProcess")
        report["stages"]["activityResumed"] = "not-verified"
        report["stages"]["nativeRuntimeInitialized"] = "not-verified"
        report["stages"]["runtimeReady"] = False
        report["stages"]["smokeTestPassed"] = False
        if require_runtime_ready:
            readiness_deadline = time.monotonic() + min(max(timeout, 10), 90)
            while time.monotonic() < readiness_deadline:
                surface_presented = process_id in log_markers["surfaceFramePresented"]
                runtime_ready = process_id in log_markers["runtimeReady"]
                report["stages"]["surfaceFramePresented"] = surface_presented
                report["stages"]["runtimeReady"] = runtime_ready
                if surface_presented and runtime_ready:
                    report["stages"]["nativeRuntimeInitialized"] = "ready-marker-observed"
                    report["stages"]["activityResumed"] = "inferred-from-first-frame"
                    report["stages"]["smokeTestPassed"] = True
                    report["status"] = "runtime-ready"
                    break
                time.sleep(0.25)
            if not report["stages"]["smokeTestPassed"]:
                raise AdbError("RuntimeReadyTimeout",
                    "Process started, but the host did not emit both first-surface-frame and runtime-ready markers.",
                    stage="WaitingForRuntimeReady")
        else:
            report["status"] = "process_started_runtime_unverified"
    except AdbError as exc:
        report["status"] = "failed"
        report["error"] = {"code": exc.code, "stage": exc.stage, "message": str(exc)}
    except (OSError, ValueError, KeyError, TypeError) as exc:
        report["status"] = "failed"
        report["error"] = {"code": "DeploymentInternalError", "stage": "Orchestrating", "message": str(exc)}
    finally:
        if log_process is not None:
            try:
                log_process.terminate()
                log_process.wait(timeout=8)
                if log_reader is not None:
                    log_reader.join(timeout=3)
                data = b"".join(log_chunks)
                truncated = log_size[0] >= MAX_CAPTURE_BYTES
                data = _filter_logcat(data, package)
                data, redacted_count = _redact_logcat(data)
                log_path = output.with_name(output.stem + "-logcat.txt")
                log_path.parent.mkdir(parents=True, exist_ok=True)
                log_path.write_bytes(data)
                report["logs"] = {"status": "captured", "path": str(log_path),
                                  "sha256": hashlib.sha256(data).hexdigest(),
                                  "bytes": len(data), "truncated": truncated,
                                  "redactedMatches": redacted_count,
                                  "filter": "selected-package-and-Android-runtime/graphics/audio/crash-tags",
                                  "captureStartedBeforeInstall": True}
            except (OSError, subprocess.TimeoutExpired) as exc:
                try:
                    log_process.kill()
                except OSError:
                    pass
                report["logs"] = {"status": "capture-failed", "error": str(exc)}
        report["finishedAtUtc"] = _utc()
        report["durationSeconds"] = round(time.monotonic() - started_monotonic, 3)
        _atomic_json(output, report)
    return report


def stop_application(adb: Path, serial: str, package: str) -> dict:
    if not PACKAGE_RE.fullmatch(package):
        raise AdbError("InvalidPackageId", "Invalid applicationId.", stage="ValidatingArtifact")
    result = _adb(adb, serial, "shell", "am", "force-stop", package, timeout=20)
    return {"serialRef": hashlib.sha256(serial.encode()).hexdigest()[:16],
            "packageId": package, "exitCode": result.returncode,
            "semantics": "force-stop; not a substitute for pause/resume lifecycle testing"}


def transfer(adb: Path, serial: str, operation: str, local: Path, device_path: str,
             expected_sha256: str | None = None) -> dict:
    if operation not in ("push", "pull"):
        raise AdbError("UnsupportedTransfer", "Only push/pull are supported.", stage="Transfer")
    if not device_path.startswith("/sdcard/Android/data/") and not device_path.startswith("/data/local/tmp/gplatform-test/"):
        raise AdbError("DevicePathNotAllowed", "Transfers are limited to app-scoped external storage or the GPlatform test-fixture directory.", stage="Transfer")
    if not re.fullmatch(r"/[A-Za-z0-9._/-]+", device_path) or ".." in Path(device_path).parts:
        raise AdbError("UnsafeDevicePath", "Device path contains unsupported characters or traversal.", stage="Transfer")
    if operation == "push":
        if not local.is_file():
            raise AdbError("TransferFileMissing", "Local push file does not exist.", stage="Transfer")
        result = _adb(adb, serial, "push", str(local.resolve()), device_path, timeout=180)
        return {"operation": "push", "exitCode": result.returncode, "sha256": _sha256(local)}
    local.parent.mkdir(parents=True, exist_ok=True)
    result = _adb(adb, serial, "pull", device_path, str(local.resolve()), timeout=180)
    if not local.is_file():
        raise AdbError("TransferOutputMissing", "ADB pull completed without creating the requested local file.", stage="Transfer")
    digest = _sha256(local)
    if expected_sha256 and digest != expected_sha256:
        raise AdbError("TransferHashMismatch", "Pulled file SHA-256 differs from expected value.", stage="Transfer")
    return {"operation": "pull", "exitCode": result.returncode, "sha256": digest, "sizeBytes": local.stat().st_size}


def port_mapping(adb: Path, serial: str, operation: str, action: str,
                 host_port: int, device_port: int) -> dict:
    if operation not in ("forward", "reverse") or action not in ("add", "remove"):
        raise AdbError("InvalidPortMapping", "Unsupported port mapping operation.", stage="PortMapping")
    if not (1024 <= host_port <= 65535 and 1024 <= device_port <= 65535):
        raise AdbError("InvalidPort", "Only unprivileged TCP ports 1024..65535 are allowed.", stage="PortMapping")
    mapping = f"tcp:{host_port}"
    target = f"tcp:{device_port}"
    if operation == "forward":
        args = ["forward", "--remove", mapping] if action == "remove" else ["forward", "--no-rebind", mapping, target]
    else:
        args = ["reverse", "--remove", target] if action == "remove" else ["reverse", "--no-rebind", target, mapping]
    result = _adb(adb, serial, *args, timeout=20)
    return {"operation": operation, "action": action, "hostPort": host_port,
            "devicePort": device_port, "exitCode": result.returncode}


def deploy_profile_build_report(build_report: Path, *, serial: str, output: Path,
                                project_dir: Path | None = None, timeout: int = 180,
                                replace: bool = True) -> dict:
    report_path = build_report.expanduser().resolve()
    try:
        report = json.loads(report_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise AdbError("BuildReportUnreadable", f"Cannot read verified Profile build report: {exc}", stage="ValidatingArtifact") from exc
    if not isinstance(report, dict):
        raise AdbError("BuildReportUnverified", "Verified build report must be a JSON object.", stage="ValidatingArtifact")
    artifact = report.get("artifact")
    policy = artifact.get("manifestPolicy") if isinstance(artifact, dict) else None
    if (report.get("schema") != "gplatform.android-build-report.v1"
            or report.get("status") != "verified" or report.get("variant") != "profile"
            or report.get("artifactKind") != "apk" or not isinstance(artifact, dict)
            or artifact.get("kind") != "apk" or not isinstance(policy, dict)):
        raise AdbError("ProfileBuildReportRequired", "Deploy from Studio requires a verified Profile APK build report with manifest policy.", stage="ValidatingArtifact")
    apk = Path(str(artifact.get("path", ""))).expanduser().resolve()
    package = policy.get("applicationId")
    expected_hash = artifact.get("sha256")
    min_sdk = policy.get("minSdk")
    if policy.get("debuggable") is not False:
        raise AdbError("ProfileBuildDebuggable", "Profile deployment requires a non-debuggable APK.", stage="ValidatingArtifact")
    if policy.get("profileable") is not True:
        raise AdbError("ProfileBuildNotProfileable", "Profile deployment requires android:profileable android:shell=true in the merged APK manifest.", stage="ValidatingArtifact")
    if not isinstance(package, str) or not PACKAGE_RE.fullmatch(package):
        raise AdbError("BuildReportPackageInvalid", "Verified build report has no valid applicationId.", stage="ValidatingArtifact")
    if not isinstance(expected_hash, str) or not re.fullmatch(r"[0-9a-f]{64}", expected_hash):
        raise AdbError("BuildReportHashInvalid", "Verified build report has no valid APK SHA-256.", stage="ValidatingArtifact")
    if not isinstance(min_sdk, int) or isinstance(min_sdk, bool) or min_sdk < 1:
        raise AdbError("BuildReportMinSdkInvalid", "Verified build report has no valid minSdk.", stage="ValidatingArtifact")
    toolchain = resolve_toolchain(project_dir=project_dir)
    build_tools = next((item for item in toolchain.get("components", [])
                        if item.get("name") == "android-sdk-build-tools"), {})
    aapt2_raw = build_tools.get("executablePaths", {}).get("aapt2")
    if not aapt2_raw or not Path(aapt2_raw).is_file():
        raise AdbError("Aapt2Unavailable", "SDK-selected Android Build-Tools aapt2 is required to resolve the exact APK launcher Activity.", stage="ValidatingArtifact")
    metadata = verify_apk_metadata(apk, Path(aapt2_raw), package, min_sdk)
    component = metadata.get("launchableActivity")
    if not isinstance(component, str) or not component:
        raise AdbError("LaunchActivityMissing", "Verified Profile APK has no explicit launchable Activity.", stage="ValidatingArtifact")
    return deploy(apk, serial=serial, package=package, component=f"{package}/{component}",
        expected_sha256=expected_hash, output=output, build_report=report_path,
        project_dir=project_dir, min_sdk=min_sdk, export_id=report.get("exportId"),
        build_id=report.get("buildId"), variant="profile", replace=replace,
        log_capture=True, require_runtime_ready=True, timeout=timeout)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="GPlatform Android ADB device/deployment orchestrator.")
    parser.add_argument("--project-dir", type=Path, help="Generated Android project used for SDK discovery.")
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("devices", help="List authorized and unauthorized devices without selecting one.")
    screenshot_p = sub.add_parser("screenshot", help="Capture one explicit device's current display as a verified PNG.")
    screenshot_p.add_argument("--serial", required=True)
    screenshot_p.add_argument("--output", type=Path, required=True)
    screenshot_p.add_argument("--scenario-id", required=True)
    details = sub.add_parser("device", help="Inspect one explicitly selected device.")
    details.add_argument("--serial", required=True)
    profile_deploy = sub.add_parser("deploy-profile", help="Deploy the exact APK from a verified Profile build report and require runtime-ready proof.")
    profile_deploy.add_argument("--serial", required=True)
    profile_deploy.add_argument("--build-report", type=Path, required=True)
    profile_deploy.add_argument("--report", type=Path, required=True)
    profile_deploy.add_argument("--timeout", type=int, default=180)
    profile_deploy.add_argument("--no-replace", action="store_true")
    deploy_p = sub.add_parser("deploy", help="Validate, install and launch one APK on one explicit device.")
    deploy_p.add_argument("--serial", required=True)
    deploy_p.add_argument("--apk", type=Path, required=True)
    deploy_p.add_argument("--sha256", required=True)
    deploy_p.add_argument("--build-report", type=Path, required=True)
    deploy_p.add_argument("--package", required=True)
    deploy_p.add_argument("--activity", required=True)
    deploy_p.add_argument("--min-sdk", type=int)
    deploy_p.add_argument("--export-id")
    deploy_p.add_argument("--build-id")
    deploy_p.add_argument("--variant", choices=("debug", "profile", "release"), required=True)
    deploy_p.add_argument("--expected-cert-sha256")
    deploy_p.add_argument("--report", type=Path, required=True)
    deploy_p.add_argument("--no-replace", action="store_true")
    deploy_p.add_argument("--no-logcat", action="store_true")
    deploy_p.add_argument("--require-runtime-ready", action="store_true", help="Wait for the GPlatform first-frame and runtime-ready Logcat markers.")
    deploy_p.add_argument("--timeout", type=int, default=180)
    stop_p = sub.add_parser("stop", help="Force-stop a named package on one explicit device.")
    stop_p.add_argument("--serial", required=True)
    stop_p.add_argument("--package", required=True)
    logs_p = sub.add_parser("logs", help="Collect a bounded Logcat snapshot without clearing device logs.")
    logs_p.add_argument("--serial", required=True)
    logs_p.add_argument("--output", type=Path, required=True)
    transfer_p = sub.add_parser("transfer", help="Push/pull one explicitly named approved fixture file.")
    transfer_p.add_argument("--serial", required=True)
    transfer_p.add_argument("--operation", choices=("push", "pull"), required=True)
    transfer_p.add_argument("--local", type=Path, required=True)
    transfer_p.add_argument("--device-path", required=True)
    transfer_p.add_argument("--sha256")
    port_p = sub.add_parser("port", help="Create/remove a bounded TCP forward/reverse mapping.")
    port_p.add_argument("--serial", required=True)
    port_p.add_argument("--operation", choices=("forward", "reverse"), required=True)
    port_p.add_argument("--action", choices=("add", "remove"), required=True)
    port_p.add_argument("--host-port", type=int, required=True)
    port_p.add_argument("--device-port", type=int, required=True)
    args = parser.parse_args(argv)
    try:
        adb, _ = _toolchain_adb(args.project_dir)
        if args.command == "devices":
            result = {"adbPath": str(adb), "devices": list_devices(adb)}
        elif args.command == "screenshot":
            result = capture_screenshot(adb, args.serial, args.output, args.scenario_id)
        elif args.command == "device":
            result = device_details(adb, args.serial)
        elif args.command == "deploy-profile":
            result = deploy_profile_build_report(args.build_report, serial=args.serial,
                output=args.report, project_dir=args.project_dir, timeout=args.timeout,
                replace=not args.no_replace)
            print(json.dumps(result, indent=2, ensure_ascii=False))
            return 0 if result["status"] == "runtime-ready" else 2
        elif args.command == "deploy":
            result = deploy(args.apk, serial=args.serial, package=args.package,
                            component=args.activity, expected_sha256=args.sha256,
                            output=args.report, build_report=args.build_report,
                            project_dir=args.project_dir,
                            min_sdk=args.min_sdk, export_id=args.export_id, build_id=args.build_id,
                            variant=args.variant, expected_cert_sha256=args.expected_cert_sha256,
                            replace=not args.no_replace, log_capture=not args.no_logcat,
                            require_runtime_ready=args.require_runtime_ready, timeout=args.timeout)
            print(json.dumps(result, indent=2, ensure_ascii=False))
            return 0 if result["status"] in ("process_started_runtime_unverified", "runtime-ready") else 2
        elif args.command == "stop":
            result = stop_application(adb, args.serial, args.package)
        elif args.command == "logs":
            capture = _adb(adb, args.serial, "logcat", "-d", "-v", "threadtime", timeout=45, max_output=MAX_CAPTURE_BYTES)
            data = capture.stdout.encode("utf-8", "replace")[-MAX_CAPTURE_BYTES:]
            args.output.parent.mkdir(parents=True, exist_ok=True)
            args.output.write_bytes(data)
            result = {"path": str(args.output), "sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data), "deviceLogsCleared": False}
        elif args.command == "transfer":
            result = transfer(adb, args.serial, args.operation, args.local, args.device_path, args.sha256)
        else:
            result = port_mapping(adb, args.serial, args.operation, args.action, args.host_port, args.device_port)
        print(json.dumps(result, indent=2, ensure_ascii=False))
        return 0
    except AdbError as exc:
        print(json.dumps({"error": {"code": exc.code, "stage": exc.stage, "message": str(exc)}}, ensure_ascii=False), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
