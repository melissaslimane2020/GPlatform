#!/usr/bin/env python3
"""Verify pinned Khronos Android layer binaries and manage reversible local-storage ADB sessions."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import zipfile
import stat
import zlib
from datetime import datetime, timezone
from pathlib import Path, PurePosixPath

from gplatform_android_adb import _adb, _toolchain_adb, device_details, AdbError

SCHEMA = "gplatform.android-vulkan-validation-lock.v1"
SESSION_SCHEMA = "gplatform.android-vulkan-validation-session.v1"
LAYER_NAME = "VK_LAYER_KHRONOS_validation"
LAYER_LIBRARY = "libVkLayer_khronos_validation.so"
ABI_MACHINES = {"arm64-v8a": 183, "x86_64": 62}
PACKAGE_RE = re.compile(r"^[A-Za-z][A-Za-z0-9_]*(?:\.[A-Za-z][A-Za-z0-9_]*)+$")
SERIAL_RE = re.compile(r"^[A-Za-z0-9._:-]{1,160}$")
SETTINGS = ("enable_gpu_debug_layers", "gpu_debug_app", "gpu_debug_layers", "gpu_debug_layer_app")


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
    require(isinstance(release, str) and re.fullmatch(r"[A-Za-z0-9._-]+", release) is not None
            and release.lower() not in ("latest", "main", "master"),
            "Validation layer release must be an immutable, reviewed upstream tag (never 'latest')")
    require(lock.get("upstream") == "https://github.com/KhronosGroup/Vulkan-ValidationLayers",
            "Validation layer upstream must be the official Khronos repository")
    asset_url = lock.get("assetUrl")
    require(isinstance(asset_url, str)
            and asset_url.startswith(f"https://github.com/KhronosGroup/Vulkan-ValidationLayers/releases/download/{release}/")
            and asset_url.lower().endswith(".zip") and "?" not in asset_url,
            "assetUrl must identify an immutable Android binary ZIP under the pinned official Khronos release")
    require(re.fullmatch(r"[0-9a-f]{64}", str(lock.get("archiveSha256", ""))) is not None,
            "Lock must pin the complete Android binary archive SHA-256")
    license_info = lock.get("license")
    require(isinstance(license_info, dict) and license_info.get("spdxId") == "Apache-2.0"
            and isinstance(license_info.get("sourceUrl"), str)
            and license_info["sourceUrl"] == f"https://github.com/KhronosGroup/Vulkan-ValidationLayers/blob/{release}/LICENSE.txt"
            and re.fullmatch(r"[0-9a-f]{64}", str(license_info.get("sha256", ""))) is not None,
            "Lock must pin the official release LICENSE.txt URL, Apache-2.0 declaration and license SHA-256")
    artifacts = lock.get("artifacts")
    require(isinstance(artifacts, dict) and artifacts
            and set(artifacts) <= set(ABI_MACHINES),
            f"Lock must contain ABI-scoped artifacts for supported ABIs {sorted(ABI_MACHINES)}")
    for abi, record in artifacts.items():
        raw_path = record.get("path") if isinstance(record, dict) else None
        require(isinstance(raw_path, str) and raw_path and "\\" not in raw_path,
                f"Invalid pinned validation layer path for {abi}")
        safe_path = PurePosixPath(raw_path)
        require(not safe_path.is_absolute() and ".." not in safe_path.parts
                and ":" not in raw_path and abi in safe_path.parts
                and safe_path.name == LAYER_LIBRARY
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


def verify_archive(archive_path: Path, lock_path: Path, license_file: Path) -> dict:
    lock = load_lock(lock_path)
    require(archive_path.is_file() and archive_path.stat().st_size > 0
            and archive_path.stat().st_size <= 1024 * 1024 * 1024
            and zipfile.is_zipfile(archive_path),
            "Khronos Android validation binary archive is missing, oversized, or is not a ZIP file")
    archive_hash = _sha256(archive_path)
    require(archive_hash == lock["archiveSha256"],
            "Khronos Android binary archive SHA-256 differs from the reviewed lock")
    require(license_file.is_file(), "The separately retained Khronos LICENSE.txt file is required")
    license_hash = _sha256(license_file)
    require(license_hash == lock["license"]["sha256"],
            "Khronos LICENSE.txt SHA-256 differs from the reviewed lock")
    license_text = license_file.read_text(encoding="utf-8", errors="replace")
    require("Apache License" in license_text and "Version 2.0" in license_text,
            "Khronos license text does not match the locked Apache-2.0 declaration")
    checked = {}
    with zipfile.ZipFile(archive_path) as archive:
        infos = archive.infolist()
        require(0 < len(infos) <= 8192, "Khronos archive has an invalid or excessive entry count")
        total_uncompressed = 0
        names = set()
        for info in infos:
            name = info.filename
            safe = PurePosixPath(name)
            require(name and "\\" not in name and not safe.is_absolute()
                    and ".." not in safe.parts and ":" not in name,
                    f"Khronos archive contains an unsafe path: {name!r}")
            require(name not in names, f"Khronos archive contains a duplicate path: {name!r}")
            names.add(name)
            mode = info.external_attr >> 16
            require(not stat.S_ISLNK(mode), f"Khronos archive contains a symbolic link: {name!r}")
            require(info.file_size <= 512 * 1024 * 1024,
                    f"Khronos archive entry is oversized: {name!r}")
            total_uncompressed += info.file_size
            require(total_uncompressed <= 2 * 1024 * 1024 * 1024,
                    "Khronos archive expands beyond the 2 GiB safety limit")
            if info.file_size and info.compress_size == 0:
                raise ValidationError(f"Khronos archive entry has an invalid zero compressed size: {name!r}")
            if info.file_size and info.compress_size:
                require(info.file_size <= info.compress_size * 1000,
                        f"Khronos archive entry has an unsafe compression ratio: {name!r}")
        names = set(names)
        for abi, record in lock["artifacts"].items():
            entry = record["path"]
            require(entry in names, f"Khronos archive is missing the locked {abi} binary: {entry}")
            info = archive.getinfo(entry)
            require(info.file_size <= 256 * 1024 * 1024,
                    f"Validation layer binary is larger than the 256 MiB limit for {abi}")
            try:
                binary = archive.read(entry)
            except (KeyError, RuntimeError, zipfile.BadZipFile, zlib.error) as exc:
                raise ValidationError(f"Cannot read locked validation binary {entry}: {exc}") from exc
            require(_sha256_bytes(binary) == record["sha256"],
                    f"Validation layer binary SHA-256 mismatch for {abi}")
            machine = _elf_machine(binary)
            require(machine == record["elfMachine"],
                    f"Validation layer ELF architecture mismatch for {abi}: expected {record['elfMachine']}, got {machine}")
            checked[abi] = {"path": entry, "sha256": record["sha256"], "elfMachine": machine}
    return {
        "status": "verified",
        "release": lock["release"],
        "upstream": lock["upstream"],
        "assetUrl": lock["assetUrl"],
        "archiveSha256": archive_hash,
        "layerName": LAYER_NAME,
        "license": {"spdxId": lock["license"]["spdxId"], "sha256": license_hash},
        "artifacts": checked,
        "deliveryMode": "app-private-storage",
    }


def _snapshot_settings(adb: Path, serial: str) -> dict:
    return {
        key: _adb(adb, serial, "shell", "settings", "get", "global", key,
                  timeout=12).stdout.strip()
        for key in SETTINGS
    }


def _write_setting(adb: Path, serial: str, key: str, value: str | None) -> None:
    if value is None or value == "" or value == "null":
        _adb(adb, serial, "shell", "settings", "delete", "global", key, timeout=12, check=False)
    else:
        _adb(adb, serial, "shell", "settings", "put", "global", key, value, timeout=12)


def _validate_previous_settings(original: dict) -> None:
    require(isinstance(original, dict) and set(original) == set(SETTINGS)
            and all(isinstance(original[key], str) for key in SETTINGS),
            "Session does not contain a complete, valid GPU debug settings snapshot")
    enable = original["enable_gpu_debug_layers"]
    require(enable in ("0", "1", "null", ""),
            "Saved enable_gpu_debug_layers value is invalid")
    for key in ("gpu_debug_app", "gpu_debug_layer_app"):
        value = original[key]
        if value not in ("", "null"):
            require(all(PACKAGE_RE.fullmatch(item) for item in value.split(":")),
                    f"Saved {key} contains an invalid Android package identifier")
    layers = original["gpu_debug_layers"]
    if layers not in ("", "null"):
        require(re.fullmatch(r"[A-Za-z0-9_.-]+(?::[A-Za-z0-9_.-]+)*", layers) is not None,
                "Saved gpu_debug_layers contains invalid layer identifiers")


def _restore_settings(adb: Path, serial: str, session: dict) -> None:
    original = session.get("previousSettings")
    _validate_previous_settings(original)
    failures = []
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


def _remove_app_private_layer(adb: Path, serial: str, package: str) -> None:
    result = _adb(adb, serial, "shell", "run-as", package, "rm", "-f",
                  LAYER_LIBRARY, timeout=20, check=False)
    if result.returncode != 0:
        raise ValidationError("Could not remove the temporary layer from the target app's private storage; retry cleanup with the same installed debuggable app")


def begin_session(project_dir: Path, serial: str, package: str, archive_path: Path,
                  lock_path: Path, license_file: Path, session_path: Path) -> dict:
    require(PACKAGE_RE.fullmatch(package or "") is not None, "Target application package ID is invalid")
    require(SERIAL_RE.fullmatch(serial or "") is not None, "An explicit, valid ADB serial is required")
    project_dir = project_dir.resolve(strict=True)
    require(project_dir.is_dir(), "project-dir must be a directory")
    session_path = session_path.resolve()
    require(not session_path.is_relative_to(project_dir),
            "Validation session files must be stored outside the generated project/source tree")
    require(not session_path.exists(), f"Refusing to overwrite existing validation session: {session_path}")
    provenance = verify_archive(archive_path, lock_path, license_file)
    lock = load_lock(lock_path)
    adb, _ = _toolchain_adb(project_dir)
    device = device_details(adb, serial)
    require(device["apiLevel"] >= 28,
            "Android local-storage external Vulkan layer loading requires Android 9/API 28 or newer")
    run_as = _adb(adb, serial, "shell", "run-as", package, "pwd", timeout=12, check=False)
    require(run_as.returncode == 0,
            "Target app is not installed and debuggable; refusing local-storage Vulkan layer injection")
    package_dump = _adb(adb, serial, "shell", "dumpsys", "package", package, timeout=25)
    abi_match = re.search(r"\\bprimaryCpuAbi=([A-Za-z0-9_-]+)", package_dump.stdout + package_dump.stderr)
    require(abi_match is not None and abi_match.group(1) != "null",
            "Could not determine the installed app process ABI from PackageManager; refusing to guess from device ABIs")
    selected_abi = abi_match.group(1)
    require(selected_abi in device["abis"] and selected_abi in lock["artifacts"],
            f"No pinned Khronos layer binary matches the target app process ABI {selected_abi!r}")
    existing = _adb(adb, serial, "shell", "run-as", package, "ls", "-ld", LAYER_LIBRARY,
                    timeout=12, check=False)
    if existing.returncode == 0:
        raise ValidationError("A layer binary already exists in the target app's private storage; refusing to overwrite user data")
    missing_output = (existing.stdout + existing.stderr).lower()
    require("no such file" in missing_output or "cannot access" in missing_output,
            "Could not prove the target app-private layer path is absent; refusing to overwrite app data")
    running = _adb(adb, serial, "shell", "pidof", package, timeout=12, check=False)
    require("not found" not in (running.stdout + running.stderr).lower()
            and not running.stdout.strip(),
            "Stop the target application before staging or changing Vulkan layer settings")
    previous = _snapshot_settings(adb, serial)
    _validate_previous_settings(previous)
    serial_ref = hashlib.sha256(serial.encode("utf-8")).hexdigest()[:16]
    session_ref = hashlib.sha256((str(session_path) + serial_ref).encode("utf-8")).hexdigest()[:16]
    remote_temp = f"/data/local/tmp/gplatform-vulkan-validation-{session_ref}.so"
    session = {
        "schema": SESSION_SCHEMA,
        "state": "provisioning",
        "createdAtUtc": _utc(),
        "serialRef": serial_ref,
        "targetPackage": package,
        "device": {key: value for key, value in device.items() if key != "serial"},
        "selectedAbi": selected_abi,
        "layerName": LAYER_NAME,
        "layerLibrary": LAYER_LIBRARY,
        "layerRelease": provenance["release"],
        "archiveSha256": provenance["archiveSha256"],
        "licenseSha256": provenance["license"]["sha256"],
        "binarySha256": provenance["artifacts"][selected_abi]["sha256"],
        "previousSettings": previous,
        "localLayerFileInstalled": False,
        "remoteTemporaryFile": remote_temp,
        "cleanup": "pending",
    }
    _atomic_json(session_path, session)
    push_attempted = False
    copy_attempted = False
    temporary_binary = None
    try:
        with zipfile.ZipFile(archive_path) as archive:
            binary = archive.read(lock["artifacts"][selected_abi]["path"])
        with tempfile.NamedTemporaryFile(prefix="gplatform-vulkan-layer-", suffix=".so", delete=False) as stream:
            stream.write(binary)
            temporary_binary = Path(stream.name)
        push_attempted = True
        push = _adb(adb, serial, "push", str(temporary_binary), remote_temp, timeout=90)
        require(push.returncode == 0, "ADB could not stage the verified validation layer binary")
        copy_attempted = True
        session["localLayerFileInstalled"] = True
        _atomic_json(session_path, session)
        _adb(adb, serial, "shell", "run-as", package, "cp", remote_temp, LAYER_LIBRARY, timeout=30)
        _adb(adb, serial, "shell", "run-as", package, "chmod", "755", LAYER_LIBRARY, timeout=15)
        verify_file = _adb(adb, serial, "shell", "run-as", package, "ls", "-l", LAYER_LIBRARY,
                           timeout=15, check=False)
        require(verify_file.returncode == 0,
                "The validation layer binary was not readable from the target app's private storage")
        remove_temp = _adb(adb, serial, "shell", "rm", "-f", remote_temp, timeout=15, check=False)
        require(remove_temp.returncode == 0, "Could not remove the temporary ADB staging file")
        push_attempted = False
        desired = {
            "enable_gpu_debug_layers": "1",
            "gpu_debug_app": package,
            "gpu_debug_layers": LAYER_NAME,
            "gpu_debug_layer_app": package,
        }
        for key, value in desired.items():
            _write_setting(adb, serial, key, value)
        actual = _snapshot_settings(adb, serial)
        require(actual == desired, "Android did not retain the exact per-app GPU debug layer settings")
        session["state"] = "active"
        session["activatedAtUtc"] = _utc()
        session["settingsVerified"] = True
        session["localLayerFileInstalled"] = True
        session["cleanup"] = "required"
        _atomic_json(session_path, session)
        return {
            "session": str(session_path.resolve()),
            "state": "active",
            "serialRef": serial_ref,
            "targetPackage": package,
            "selectedAbi": selected_abi,
            "layerRelease": provenance["release"],
            "settingsVerified": True,
            "runtimeLayerLoaded": "not-yet-proven",
        }
    except Exception as exc:
        session["state"] = "cleanup-required"
        session["failure"] = str(exc)
        session["localLayerFileInstalled"] = copy_attempted
        try:
            _restore_settings(adb, serial, session)
            if copy_attempted:
                _remove_app_private_layer(adb, serial, package)
            if push_attempted:
                remove_temp = _adb(adb, serial, "shell", "rm", "-f", remote_temp, timeout=15, check=False)
                require(remove_temp.returncode == 0, "Could not remove the temporary ADB staging file during rollback")
            session["localLayerFileInstalled"] = False
            session["cleanup"] = "restored"
            session["state"] = "aborted"
        except Exception as cleanup_exc:
            session["cleanup"] = "failed"
            session["cleanupError"] = str(cleanup_exc)
        _atomic_json(session_path, session)
        raise ValidationError(f"Validation session setup failed: {exc}; cleanup={session['cleanup']}") from exc
    finally:
        if temporary_binary is not None:
            temporary_binary.unlink(missing_ok=True)


def end_session(project_dir: Path, serial: str, session_path: Path) -> dict:
    try:
        session = json.loads(session_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ValidationError(f"Cannot read validation session: {exc}") from exc
    require(session.get("schema") == SESSION_SCHEMA, "Unsupported Vulkan validation session schema")
    require(PACKAGE_RE.fullmatch(str(session.get("targetPackage", ""))) is not None,
            "Validation session target package is invalid")
    remote_temp = session.get("remoteTemporaryFile")
    require(isinstance(remote_temp, str) and re.fullmatch(
        r"/data/local/tmp/gplatform-vulkan-validation-[0-9a-f]{16}\.so", remote_temp) is not None,
        "Validation session temporary device path is invalid")
    require(session.get("state") in ("provisioning", "active", "cleanup-required", "cleanup-failed", "restoring"),
            f"Session is not active or awaiting cleanup (state={session.get('state')!r})")
    require(SERIAL_RE.fullmatch(serial or "") is not None, "An explicit, valid ADB serial is required")
    serial_ref = hashlib.sha256(serial.encode("utf-8")).hexdigest()[:16]
    require(serial_ref == session.get("serialRef"),
            "ADB serial does not match the physical device bound to this validation session")
    project_dir = project_dir.resolve(strict=True)
    adb, _ = _toolchain_adb(project_dir)
    running = _adb(adb, serial, "shell", "pidof", session["targetPackage"],
                   timeout=12, check=False)
    require("not found" not in (running.stdout + running.stderr).lower()
            and not running.stdout.strip(),
            "Close the target application before restoring settings and removing its private validation layer")
    session["state"] = "restoring"
    _atomic_json(session_path, session)
    _restore_settings(adb, serial, session)
    if session.get("localLayerFileInstalled"):
        _remove_app_private_layer(adb, serial, session["targetPackage"])
    remote_temp = session.get("remoteTemporaryFile")
    if isinstance(remote_temp, str):
        remove_temp = _adb(adb, serial, "shell", "rm", "-f", remote_temp, timeout=15, check=False)
        require(remove_temp.returncode == 0, "Could not remove the temporary ADB staging file during session cleanup")
    session["localLayerFileInstalled"] = False
    session["state"] = "complete"
    session["cleanup"] = "settings-restored-and-private-layer-removed"
    session["completedAtUtc"] = _utc()
    _atomic_json(session_path, session)
    return {"session": str(session_path.resolve()), "state": "complete",
            "settingsRestored": True, "appPrivateLayerRemoved": True}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project-dir", type=Path, required=True)
    commands = parser.add_subparsers(dest="command", required=True)
    verify = commands.add_parser("verify")
    verify.add_argument("--lock", type=Path, required=True)
    verify.add_argument("--layer-archive", type=Path, required=True)
    verify.add_argument("--license-file", type=Path, required=True)
    begin = commands.add_parser("begin")
    begin.add_argument("--serial", required=True)
    begin.add_argument("--package", required=True)
    begin.add_argument("--lock", type=Path, required=True)
    begin.add_argument("--layer-archive", type=Path, required=True)
    begin.add_argument("--license-file", type=Path, required=True)
    begin.add_argument("--session", type=Path, required=True)
    end = commands.add_parser("end")
    end.add_argument("--serial", required=True)
    end.add_argument("--session", type=Path, required=True)
    args = parser.parse_args()
    try:
        if args.command == "verify":
            result = verify_archive(args.layer_archive, args.lock, args.license_file)
        elif args.command == "begin":
            result = begin_session(args.project_dir.resolve(), args.serial, args.package,
                                   args.layer_archive, args.lock, args.license_file, args.session.resolve())
        else:
            result = end_session(args.project_dir.resolve(), args.serial, args.session.resolve())
        print(json.dumps(result, indent=2, ensure_ascii=False))
        return 0
    except (ValidationError, AdbError, OSError, ValueError, zipfile.BadZipFile, zlib.error) as exc:
        print(json.dumps({"status": "failed", "error": str(exc)}, indent=2, ensure_ascii=False), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
