#!/usr/bin/env python3
"""Pinned Android Vulkan validation-layer verification and per-app ADB sessions."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import zipfile
from datetime import datetime, timezone
from pathlib import Path, PurePosixPath

from gplatform_android_toolchain import resolve_toolchain, ToolchainError
from gplatform_android_adb import _adb, _toolchain_adb, device_details, AdbError

SCHEMA = "gplatform.android-vulkan-validation-lock.v1"
LAYER_NAME = "VK_LAYER_KHRONOS_validation"
LAYER_LIBRARY = "libVkLayer_khronos_validation.so"
ABI_MACHINES = {"arm64-v8a": 183, "x86_64": 62}
PACKAGE_RE = re.compile(r"^[A-Za-z][A-Za-z0-9_]*(?:\.[A-Za-z][A-Za-z0-9_]*)+$")
SETTINGS = (
    "enable_gpu_debug_layers",
    "gpu_debug_app",
    "gpu_debug_layers",
    "gpu_debug_layer_app",
)


class ValidationError(RuntimeError):
    pass


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ValidationError(message)


def _utc() -> str:
    return datetime.now(timezone.utc).isoformat()


def _sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def _atomic_json(path: Path, value: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    try:
        with temporary.open("w", encoding="utf-8", newline="\n") as stream:
            json.dump(value, stream, indent=2, ensure_ascii=False, allow_nan=False)
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
        if os.name != "nt":
            path.chmod(0o600)
    finally:
        temporary.unlink(missing_ok=True)


def _run(command: list[str], *, timeout: int = 45) -> subprocess.CompletedProcess:
    try:
        result = subprocess.run(command, capture_output=True, text=True,
                                errors="replace", timeout=timeout, shell=False)
    except subprocess.TimeoutExpired as exc:
        raise ValidationError(f"Command timed out after {timeout}s: {command[0]}") from exc
    except OSError as exc:
        raise ValidationError(f"Cannot execute {command[0]}: {exc}") from exc
    if len(result.stdout.encode("utf-8", "replace")) + len(result.stderr.encode("utf-8", "replace")) > 2 * 1024 * 1024:
        raise ValidationError("Validation tool output exceeded the 2 MiB safety limit")
    return result


def load_lock(path: Path) -> dict:
    try:
        lock = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ValidationError(f"Cannot read Vulkan validation lock: {exc}") from exc
    require(isinstance(lock, dict) and lock.get("schema") == SCHEMA,
            f"Unsupported Vulkan validation lock schema; expected {SCHEMA}")
    release = lock.get("release")
    require(isinstance(release, str) and release.strip()
            and release.lower() != "latest" and "<" not in release and ">" not in release,
            "Validation layer release must be an immutable, reviewed upstream tag (never 'latest')")
    upstream = lock.get("upstream")
    require(upstream == "https://github.com/KhronosGroup/Vulkan-ValidationLayers",
            "Validation layer upstream must be the official Khronos repository")
    asset_url = lock.get("assetUrl")
    require(isinstance(asset_url, str)
            and asset_url.startswith(f"https://github.com/KhronosGroup/Vulkan-ValidationLayers/releases/download/{release}/")
            and asset_url.lower().endswith(".apk") and "?" not in asset_url,
            "assetUrl must identify an immutable APK asset under the pinned official Khronos release")
    package = lock.get("package")
    require(isinstance(package, dict) and PACKAGE_RE.fullmatch(str(package.get("name", ""))),
            "Lock must pin the external layer APK package name")
    require(isinstance(package.get("versionCode"), int) and package["versionCode"] > 0,
            "Lock must pin the positive Android layer APK versionCode")
    require(re.fullmatch(r"[0-9a-f]{64}", str(package.get("sha256", ""))) is not None,
            "Lock must pin the full layer APK SHA-256")
    require(re.fullmatch(r"[0-9a-f]{64}", str(package.get("certificateSha256", ""))) is not None,
            "Lock must pin the layer APK signing-certificate SHA-256")
    license_info = lock.get("license")
    require(isinstance(license_info, dict) and license_info.get("spdxId") == "Apache-2.0"
            and isinstance(license_info.get("archivePath"), str)
            and not PurePosixPath(license_info["archivePath"]).is_absolute()
            and ".." not in PurePosixPath(license_info["archivePath"]).parts,
            "Lock must record a safe archive path for the upstream Apache-2.0 license notice")
    artifacts = lock.get("artifacts")
    require(isinstance(artifacts, dict) and artifacts
            and set(artifacts) <= set(ABI_MACHINES),
            f"Lock must contain ABI-scoped artifacts for supported ABIs {sorted(ABI_MACHINES)}")
    for abi, record in artifacts.items():
        require(isinstance(record, dict)
                and record.get("path") == f"lib/{abi}/{LAYER_LIBRARY}"
                and record.get("elfMachine") == ABI_MACHINES[abi]
                and re.fullmatch(r"[0-9a-f]{64}", str(record.get("sha256", ""))) is not None,
                f"Invalid pinned validation layer binary record for {abi}")
    return lock


def _elf_machine(data: bytes) -> int:
    require(len(data) >= 64 and data[:4] == b"\x7fELF" and data[4] == 2 and data[5] == 1,
            "Validation layer library must be a little-endian ELF64 shared object")
    require(int.from_bytes(data[16:18], "little") == 3,
            "Validation layer ELF object is not ET_DYN")
    return int.from_bytes(data[18:20], "little")


def _tools(project_dir: Path) -> tuple[Path, Path, Path | None]:
    report = resolve_toolchain(project_dir=project_dir)
    require(report.get("ready") is True, "Locked Android toolchain is not ready")
    records = {item.get("name"): item for item in report.get("components", [])}
    build_tools = records.get("android-sdk-build-tools", {})
    java = records.get("gradle-jdk", {})
    raw_root = build_tools.get("resolvedPath")
    require(isinstance(raw_root, str) and raw_root, "Locked Android SDK Build-Tools path is unresolved")
    root = Path(raw_root)
    require(root.is_dir(), "Locked Android SDK Build-Tools directory is unavailable")
    aapt2 = root / ("aapt2.exe" if os.name == "nt" else "aapt2")
    apksigner = root / ("lib/apksigner.jar" if os.name == "nt" else "apksigner")
    require(aapt2.is_file() and apksigner.is_file(), "Locked aapt2/apksigner executables are missing")
    java_raw = java.get("resolvedPath")
    java_root = Path(java_raw) if isinstance(java_raw, str) and java_raw else Path(".")
    java_path = java_root / ("bin/java.exe" if os.name == "nt" else "bin/java")
    return aapt2, apksigner, java_path if java_path.is_file() else None


def verify_package(layer_apk: Path, lock_path: Path, project_dir: Path) -> dict:
    lock = load_lock(lock_path)
    require(layer_apk.is_file() and zipfile.is_zipfile(layer_apk),
            "External validation layer APK is missing or is not a valid ZIP archive")
    package_lock = lock["package"]
    package_hash = _sha256(layer_apk)
    require(package_hash == package_lock["sha256"],
            "Validation layer APK SHA-256 differs from the reviewed lock")
    aapt2, apksigner, java = _tools(project_dir)
    badging = _run([str(aapt2), "dump", "badging", str(layer_apk)])
    output = badging.stdout + badging.stderr
    require(badging.returncode == 0, "aapt2 cannot read validation layer APK metadata: " + output[-3000:])
    match = re.search(r"^package: name='([^']+)' versionCode='([0-9]+)'", output, re.MULTILINE)
    require(match is not None and match.group(1) == package_lock["name"]
            and int(match.group(2)) == package_lock["versionCode"],
            "Validation layer APK package/version differs from the reviewed lock")
    signer_command = ([str(java), "-jar", str(apksigner)] if apksigner.suffix.lower() == ".jar" and java
                      else [str(apksigner)])
    require(apksigner.suffix.lower() != ".jar" or java is not None,
            "Locked JDK Java launcher is required for apksigner.jar on Windows")
    signature = _run(signer_command + ["verify", "--verbose", "--print-certs", str(layer_apk)])
    signature_output = signature.stdout + signature.stderr
    require(signature.returncode == 0, "Validation layer APK signature verification failed")
    signer = re.search(r"certificate SHA-256 digest:\s*([0-9a-f]{64})", signature_output, re.I)
    require(signer is not None and signer.group(1).lower() == package_lock["certificateSha256"],
            "Validation layer APK signer does not match the reviewed certificate fingerprint")
    checked = {}
    with zipfile.ZipFile(layer_apk) as archive:
        bad_entry = archive.testzip()
        require(bad_entry is None, f"Validation layer APK ZIP integrity failed at {bad_entry}")
        names = set(archive.namelist())
        for abi, record in lock["artifacts"].items():
            entry = record["path"]
            require(entry in names, f"Validation layer APK is missing {entry}")
            binary = archive.read(entry)
            require(_sha256_bytes(binary) == record["sha256"],
                    f"Validation layer binary SHA-256 mismatch for {abi}")
            require(_elf_machine(binary) == record["elfMachine"],
                    f"Validation layer ELF architecture mismatch for {abi}")
            checked[abi] = {"path": entry, "sha256": record["sha256"],
                            "elfMachine": record["elfMachine"]}
        manifests = [name for name in names
                     if PurePosixPath(name).name.lower() == "vklayer_khronos_validation.json"]
        require(len(manifests) == 1,
                "External layer APK must contain exactly one VkLayer_khronos_validation.json manifest")
        try:
            manifest = json.loads(archive.read(manifests[0]).decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            raise ValidationError(f"Validation layer manifest is invalid JSON: {exc}") from exc
        layer_record = manifest.get("layer", manifest)
        require(isinstance(layer_record, dict) and layer_record.get("name") == LAYER_NAME,
                "Validation layer manifest does not identify VK_LAYER_KHRONOS_validation")
        library = layer_record.get("library_path") or layer_record.get("libraryPath")
        require(isinstance(library, str) and not PurePosixPath(library).is_absolute()
                and ".." not in PurePosixPath(library).parts
                and PurePosixPath(library).name == LAYER_LIBRARY,
                "Validation layer manifest does not reference the expected Khronos library safely")
        license_path = lock["license"]["archivePath"]
        require(license_path in names, "Validation layer APK is missing the locked license notice")
        license_text = archive.read(license_path).decode("utf-8", "replace")
        require("Apache License" in license_text and "Version 2.0" in license_text,
                "Validation layer APK license notice does not match the locked Apache-2.0 declaration")
    return {
        "status": "verified",
        "release": lock["release"],
        "upstream": lock["upstream"],
        "assetUrl": lock["assetUrl"],
        "layerName": LAYER_NAME,
        "package": package_lock["name"],
        "packageVersionCode": package_lock["versionCode"],
        "packageSha256": package_hash,
        "certificateSha256": signer.group(1).lower(),
        "license": lock["license"]["spdxId"],
        "artifacts": checked,
        "manifestPath": manifests[0],
    }


def _snapshot_settings(adb: Path, serial: str) -> dict:
    values = {}
    for key in SETTINGS:
        values[key] = _adb(adb, serial, "shell", "settings", "get", "global", key,
                           timeout=12).stdout.strip()
    return values


def _write_setting(adb: Path, serial: str, key: str, value: str | None) -> None:
    if value is None or value == "" or value == "null":
        _adb(adb, serial, "shell", "settings", "delete", "global", key, timeout=12, check=False)
    else:
        _adb(adb, serial, "shell", "settings", "put", "global", key, value, timeout=12)


def _restore_session(adb: Path, serial: str, session: dict) -> None:
    failures = []
    original = session.get("previousSettings")
    require(isinstance(original, dict) and set(original) == set(SETTINGS),
            "Session does not contain a complete GPU debug settings snapshot")
    for key in SETTINGS:
        try:
            _write_setting(adb, serial, key, original[key])
            actual = _adb(adb, serial, "shell", "settings", "get", "global", key,
                          timeout=12).stdout.strip()
            expected = original[key] if original[key] not in ("", "null") else "null"
            if actual != expected:
                failures.append(f"{key}: expected {expected!r}, got {actual!r}")
        except (AdbError, ValidationError) as exc:
            failures.append(f"{key}: {exc}")
    if failures:
        raise ValidationError("Device GPU debug settings restoration was incomplete: " + "; ".join(failures))


def begin_session(project_dir: Path, serial: str, package: str, layer_apk: Path,
                  lock_path: Path, session_path: Path) -> dict:
    require(PACKAGE_RE.fullmatch(package or "") is not None, "Target application package ID is invalid")
    require(re.fullmatch(r"[A-Za-z0-9._:-]{1,160}", serial or "") is not None,
            "An explicit, valid ADB serial is required")
    project_dir = project_dir.resolve(strict=True)
    require(project_dir.is_dir(), "project-dir must be a directory")
    session_path = session_path.resolve()
    require(not session_path.is_relative_to(project_dir),
            "Validation session files must be stored outside the generated project/source tree")
    require(not session_path.exists(), f"Refusing to overwrite existing validation session: {session_path}")
    provenance = verify_package(layer_apk, lock_path, project_dir)
    adb, _ = _toolchain_adb(project_dir)
    device = device_details(adb, serial)
    require(device["apiLevel"] >= 28, "Android external Vulkan validation layers require Android 9/API 28 or newer")
    run_as = _adb(adb, serial, "shell", "run-as", package, "pwd", timeout=12, check=False)
    require(run_as.returncode == 0,
            "Target app is not installed and debuggable; refusing external layer injection into a non-debuggable app")
    supported = set(device["abis"])
    compatible = sorted(supported & set(provenance["artifacts"]))
    require(compatible, "No validation layer binary in the pinned APK matches this device's supported ABIs")
    lock = load_lock(lock_path)
    layer_package = lock["package"]["name"]
    installed = _adb(adb, serial, "shell", "pm", "path", layer_package,
                     timeout=12, check=False).stdout.strip()
    require(not installed.startswith("package:"),
            "The validation layer package is already installed; refusing to replace an existing device package")
    previous = _snapshot_settings(adb, serial)
    session = {
        "schema": "gplatform.android-vulkan-validation-session.v1",
        "state": "provisioning",
        "createdAtUtc": _utc(),
        "serialRef": hashlib.sha256(serial.encode("utf-8")).hexdigest()[:16],
        "targetPackage": package,
        "layerPackage": layer_package,
        "layerRelease": provenance["release"],
        "layerApkSha256": provenance["packageSha256"],
        "layerCertificateSha256": provenance["certificateSha256"],
        "compatibleDeviceAbis": compatible,
        "device": {key: value for key, value in device.items() if key != "serial"},
        "previousSettings": previous,
        "installedBySession": True,
        "cleanup": "pending",
    }
    _atomic_json(session_path, session)
    installed_by_session = False
    try:
        install = _adb(adb, serial, "install", str(layer_apk), timeout=180)
        require("success" in install.stdout.lower(), "ADB did not confirm successful validation layer package installation")
        installed_by_session = True
        installed_path = _adb(adb, serial, "shell", "pm", "path", layer_package,
                              timeout=12).stdout.strip()
        require(installed_path.startswith("package:"), "Installed validation layer package cannot be resolved by PackageManager")
        desired = {
            "enable_gpu_debug_layers": "1",
            "gpu_debug_app": package,
            "gpu_debug_layers": LAYER_NAME,
            "gpu_debug_layer_app": layer_package,
        }
        for key, value in desired.items():
            _write_setting(adb, serial, key, value)
        actual = _snapshot_settings(adb, serial)
        require(actual == desired, "Android did not retain the exact per-app GPU debug layer settings")
        session["state"] = "active"
        session["activatedAtUtc"] = _utc()
        session["settingsVerified"] = True
        session["cleanup"] = "required"
        _atomic_json(session_path, session)
        return {"session": str(session_path.resolve()), "state": session["state"],
                "serialRef": session["serialRef"], "targetPackage": package,
                "layerPackage": layer_package, "layerRelease": provenance["release"],
                "deviceAbis": compatible, "settingsVerified": True,
                "runtimeLayerLoaded": "not-yet-proven"}
    except Exception as exc:
        session["state"] = "cleanup-required"
        session["failure"] = str(exc)
        session["installedBySession"] = installed_by_session
        try:
            _restore_session(adb, serial, session)
            if installed_by_session:
                _adb(adb, serial, "uninstall", layer_package, timeout=90)
            session["cleanup"] = "restored"
            session["state"] = "aborted"
        except Exception as cleanup_exc:
            session["cleanup"] = "failed"
            session["cleanupError"] = str(cleanup_exc)
        _atomic_json(session_path, session)
        raise ValidationError(f"Validation session setup failed: {exc}; cleanup={session['cleanup']}") from exc


def end_session(project_dir: Path, serial: str, session_path: Path) -> dict:
    try:
        session = json.loads(session_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ValidationError(f"Cannot read validation session: {exc}") from exc
    require(session.get("schema") == "gplatform.android-vulkan-validation-session.v1",
            "Unsupported Vulkan validation session schema")
    require(session.get("state") in ("active", "cleanup-required", "cleanup-failed", "restoring"),
            f"Session is not active or awaiting cleanup (state={session.get('state')!r})")
    serial_ref = hashlib.sha256(serial.encode("utf-8")).hexdigest()[:16]
    require(serial_ref == session.get("serialRef"),
            "ADB serial does not match the device bound to this validation session")
    adb, _ = _toolchain_adb(project_dir)
    session["state"] = "restoring"
    _atomic_json(session_path, session)
    _restore_session(adb, serial, session)
    if session.get("installedBySession"):
        _adb(adb, serial, "uninstall", session["layerPackage"], timeout=90)
    session["state"] = "complete"
    session["cleanup"] = "restored-and-verified"
    session["completedAtUtc"] = _utc()
    _atomic_json(session_path, session)
    return {"session": str(session_path.resolve()), "state": "complete",
            "settingsRestored": True, "temporaryLayerPackageRemoved": bool(session.get("installedBySession"))}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project-dir", type=Path, required=True)
    commands = parser.add_subparsers(dest="command", required=True)
    verify = commands.add_parser("verify")
    verify.add_argument("--lock", type=Path, required=True)
    verify.add_argument("--layer-apk", type=Path, required=True)
    begin = commands.add_parser("begin")
    begin.add_argument("--serial", required=True)
    begin.add_argument("--package", required=True)
    begin.add_argument("--lock", type=Path, required=True)
    begin.add_argument("--layer-apk", type=Path, required=True)
    begin.add_argument("--session", type=Path, required=True)
    end = commands.add_parser("end")
    end.add_argument("--serial", required=True)
    end.add_argument("--session", type=Path, required=True)
    args = parser.parse_args()
    try:
        if args.command == "verify":
            result = verify_package(args.layer_apk, args.lock, args.project_dir.resolve())
        elif args.command == "begin":
            result = begin_session(args.project_dir.resolve(), args.serial, args.package,
                                   args.layer_apk, args.lock, args.session.resolve())
        else:
            result = end_session(args.project_dir.resolve(), args.serial, args.session.resolve())
        print(json.dumps(result, indent=2, ensure_ascii=False))
        return 0
    except (ValidationError, AdbError, ToolchainError, OSError, ValueError) as exc:
        print(json.dumps({"status": "failed", "error": str(exc)}, indent=2, ensure_ascii=False), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
