#!/usr/bin/env python3
"""Deterministic Android Emulator lifecycle orchestration for GPlatform.

This module owns only Emulator/AVD lifecycle. ADB transport remains owned by
 gplatform_android_adb.py. It never downloads SDK packages or mutates global
ADB server state. A process can only be stopped when its persisted command line
proves that it is the Emulator instance created for the selected session.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import signal
import shlex
import socket
import subprocess
import sys
import time
import uuid
from datetime import datetime, timezone
from pathlib import Path

from gplatform_android_toolchain import resolve_toolchain
from gplatform_android_schema import validate_instance
from gplatform_android_adb import _toolchain_adb, _adb, deploy as deploy_apk, AdbError

NAME_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_.-]{0,63}$")
IMAGE_RE = re.compile(r"^system-images;android-(\d+);([A-Za-z0-9_.-]+);(arm64-v8a|x86_64|x86)$")
GPU_POLICIES = {"auto", "host", "software"}
SCHEMA = "gplatform.android-emulator-session.v1"


class EmulatorError(RuntimeError):
    def __init__(self, code: str, message: str, stage: str = "Emulator"):
        super().__init__(message)
        self.code, self.stage = code, stage


def _utc() -> str:
    return datetime.now(timezone.utc).isoformat()


def _atomic_json(path: Path, value: dict) -> None:
    if value.get("schema") == "gplatform.android-emulator-session.v1":
        validate_instance(value, "gplatform-android-emulator-session.v1.schema.json", "Android Emulator session")
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_suffix(path.suffix + ".tmp")
    temp.write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    os.replace(temp, path)


def _run(args: list[str], timeout: int = 30, check: bool = True) -> subprocess.CompletedProcess:
    command = args
    if os.name == "nt" and Path(args[0]).suffix.lower() in (".bat", ".cmd"):
        command = ["cmd.exe", "/d", "/c", subprocess.list2cmdline(args)]
    try:
        result = subprocess.run(command, capture_output=True, text=True, errors="replace",
                                timeout=timeout, shell=False, check=False)
    except subprocess.TimeoutExpired as exc:
        raise EmulatorError("CommandTimeout", f"{Path(args[0]).name} timed out after {timeout}s", "Process") from exc
    except OSError as exc:
        raise EmulatorError("CommandExecutionFailed", f"Cannot execute {Path(args[0]).name}: {exc}", "Process") from exc
    if check and result.returncode:
        detail = (result.stderr or result.stdout)[-3000:].strip()
        raise EmulatorError("CommandFailed", detail or f"{Path(args[0]).name} exited {result.returncode}", "Process")
    return result


def _resolve(project_dir: Path | None = None) -> tuple[Path, Path, dict]:
    report = resolve_toolchain(project_dir=project_dir)
    sdk_raw = report.get("androidSdk", {}).get("resolvedPath")
    component = next((x for x in report.get("components", []) if x.get("name") == "android-emulator"), None)
    if not sdk_raw:
        raise EmulatorError("AndroidSdkNotFound", "Android SDK could not be resolved. Configure sdk.dir or ANDROID_SDK_ROOT.", "Toolchain")
    sdk = Path(sdk_raw).resolve()
    emulator_raw = component.get("resolvedPath") if component else None
    emulator = Path(emulator_raw) if emulator_raw else sdk / "emulator" / ("emulator.exe" if os.name == "nt" else "emulator")
    if not emulator.is_file():
        raise EmulatorError("EmulatorBinaryMissing", "Install Android Emulator from the SDK Manager; provisioning is deliberately not automatic.", "Toolchain")
    version = _run([str(emulator), "-version"], timeout=12, check=False)
    output = version.stdout + "\n" + version.stderr
    match = re.search(r"(?:Android emulator|emulator)\s+version\s+([0-9.]+)", output, re.I)
    if version.returncode or not match:
        raise EmulatorError("EmulatorVersionUnrecognized", "The SDK-selected Emulator did not return a recognized version.", "Toolchain")
    return sdk, emulator.resolve(), {"version": match.group(1), "path": str(emulator.resolve()), "host": report.get("host", {})}


def _profiles(path: Path) -> dict:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise EmulatorError("ProfileCatalogUnreadable", f"Cannot read profile catalog: {exc}", "Profile") from exc
    if not isinstance(data, dict) or data.get("schema") != "gplatform.android-emulator-profiles.v1" or not isinstance(data.get("profiles"), list):
        raise EmulatorError("ProfileCatalogInvalid", "Unsupported Android Emulator profile catalog schema.", "Profile")
    ids = set()
    for profile in data["profiles"]:
        if not isinstance(profile, dict) or not NAME_RE.fullmatch(str(profile.get("profileId", ""))) or profile["profileId"] in ids:
            raise EmulatorError("ProfileCatalogInvalid", "Profile IDs must be unique safe identifiers.", "Profile")
        ids.add(profile["profileId"])
        image = profile.get("systemImagePackage")
        if not isinstance(image, str) or not IMAGE_RE.fullmatch(image):
            raise EmulatorError("ProfileCatalogInvalid", f"Profile {profile['profileId']} has an invalid system image package.", "Profile")
        if not isinstance(profile.get("minimumApi"), int) or profile["minimumApi"] < 1:
            raise EmulatorError("ProfileCatalogInvalid", f"Profile {profile['profileId']} has an invalid minimum API.", "Profile")
        if not isinstance(profile.get("avdName"), str) or not NAME_RE.fullmatch(profile["avdName"]):
            raise EmulatorError("ProfileCatalogInvalid", f"Profile {profile['profileId']} has an invalid managed AVD name.", "Profile")
        graphics = profile.get("graphics")
        if not isinstance(graphics, dict) or graphics.get("gpu") not in GPU_POLICIES:
            raise EmulatorError("ProfileCatalogInvalid", f"Profile {profile['profileId']} has an unsupported GPU policy.", "Profile")
        if profile.get("executionMode", "interactive") not in ("interactive", "headless"):
            raise EmulatorError("ProfileCatalogInvalid", f"Profile {profile['profileId']} has an invalid execution mode.", "Profile")
    return data


def _image_inventory(sdk: Path) -> list[dict]:
    root = sdk / "system-images"
    found = []
    if not root.is_dir():
        return found
    for package_xml in root.glob("android-*/*/*/package.xml"):
        package = "system-images;" + package_xml.parent.relative_to(root).as_posix().replace("/", ";")
        match = IMAGE_RE.fullmatch(package)
        if not match:
            continue
        revision = None
        try:
            import xml.etree.ElementTree as ET
            doc = ET.parse(package_xml).getroot()
            local_package = doc.find("localPackage")
            if local_package is None or local_package.attrib.get("path") != package:
                continue
            rev = doc.find("localPackage/revision")
            if rev is None:
                continue
            parts = [x.text or "0" for x in list(rev) if x.tag in ("major", "minor", "micro")]
            revision = ".".join(parts) if parts else None
            if not revision:
                continue
        except (OSError, ValueError, ET.ParseError):
            continue
        found.append({"package": package, "apiLevel": int(match.group(1)),
                      "variant": match.group(2), "abi": match.group(3),
                      "revision": revision, "path": str(package_xml.parent.resolve())})
    return sorted(found, key=lambda x: (x["apiLevel"], x["abi"], x["variant"]))


def _avd_home(env: dict | None = None) -> Path:
    env = os.environ if env is None else env
    configured = env.get("ANDROID_AVD_HOME")
    return Path(configured).expanduser().resolve() if configured else (Path.home() / ".android" / "avd")


def _list_avds(emulator: Path) -> list[str]:
    result = _run([str(emulator), "-list-avds"], timeout=15)
    # Existing developer AVDs may have names outside our managed profile
    # grammar. Inventory them, but only accept validated names for operations.
    return [line.strip() for line in result.stdout.splitlines() if line.strip()]


def _avd_config(name: str, env: dict | None = None) -> dict:
    path = _avd_home(env) / f"{name}.avd" / "config.ini"
    if not path.is_file():
        raise EmulatorError("AvdConfigMissing", f"AVD {name} has no readable config.ini.", "Profile")
    values = {}
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = line.strip()
        if line and not line.startswith(("#", "!")) and "=" in line:
            key, value = line.split("=", 1)
            values[key.strip()] = value.strip()
    return values


def _resolve_profile(sdk: Path, emulator: Path, profile: dict, avd_name: str | None = None) -> dict:
    images = _image_inventory(sdk)
    image = next((x for x in images if x["package"] == profile["systemImagePackage"]), None)
    if image is None:
        raise EmulatorError("SystemImageMissing", f"Required image {profile['systemImagePackage']} is not installed. Install it explicitly with SDK Manager.", "Profile")
    if image["apiLevel"] < int(profile.get("minimumApi", 1)):
        raise EmulatorError("SystemImageApiTooLow", "Installed system image is below the profile minimum API.", "Profile")
    avds = _list_avds(emulator)
    selected = avd_name or profile.get("avdName")
    if not isinstance(selected, str) or not NAME_RE.fullmatch(selected):
        raise EmulatorError("InvalidAvdName", "Resolved AVD name is missing or invalid.", "Profile")
    config = _avd_config(selected) if selected in avds else None
    if config is not None:
        configured_abi = config.get("abi.type")
        configured_image = config.get("image.sysdir.1", "").replace("\\", "/").strip("/")
        expected_dir = Path(image["path"]).relative_to(sdk).as_posix()
        if not configured_abi or not configured_image:
            raise EmulatorError("AvdConfigIncomplete", f"AVD {selected} is missing abi.type or image.sysdir.1; refusing to infer its guest image.", "Profile")
        if configured_abi != image["abi"]:
            raise EmulatorError("AvdAbiMismatch", f"AVD {selected} ABI {configured_abi} differs from profile {image['abi']}.", "Profile")
        if configured_image != expected_dir:
            raise EmulatorError("AvdSystemImageMismatch", f"AVD {selected} system image differs from profile package.", "Profile")
        screen = profile.get("screen", {})
        for field, key in (("width", "hw.lcd.width"), ("height", "hw.lcd.height"), ("density", "hw.lcd.density")):
            if field in screen:
                if key not in config or not config[key].isdigit():
                    raise EmulatorError("AvdScreenConfigMissing", f"AVD {selected} has no numeric {key} required by profile.", "Profile")
                if int(config[key]) != int(screen[field]):
                    raise EmulatorError("AvdScreenMismatch", f"AVD {selected} {key}={config[key]} differs from profile {screen[field]}.", "Profile")
    return {"profileId": profile["profileId"], "avdName": selected,
            "avdExists": selected in avds, "systemImage": image,
            "deviceId": profile.get("deviceId"), "graphics": profile["graphics"],
            "executionMode": profile.get("executionMode", "interactive"),
            "avdConfig": config}


def _avdmanager(sdk: Path) -> Path:
    candidates = sorted((sdk / "cmdline-tools").glob("*/bin/avdmanager"), reverse=True)
    if os.name == "nt":
        candidates = sorted((sdk / "cmdline-tools").glob("*/bin/avdmanager.bat"), reverse=True)
    for path in candidates:
        if path.is_file():
            return path.resolve()
    raise EmulatorError("AvdManagerMissing", "Android SDK Command-line Tools avdmanager is required to provision an AVD.", "Provisioning")


def provision_avd(sdk: Path, emulator: Path, profile: dict, avd_name: str | None = None) -> dict:
    resolved = _resolve_profile(sdk, emulator, profile, avd_name)
    if resolved["avdExists"]:
        return {"created": False, "avdName": resolved["avdName"], "reason": "already-exists", "profileId": resolved["profileId"]}
    manager = _avdmanager(sdk)
    command = [str(manager), "create", "avd", "--name", resolved["avdName"],
               "--package", profile["systemImagePackage"]]
    if resolved.get("deviceId"):
        command += ["--device", str(resolved["deviceId"])]
    result = _run(command, timeout=180)
    names = _list_avds(emulator)
    if resolved["avdName"] not in names:
        raise EmulatorError("AvdProvisioningUnverified", "avdmanager returned success but the AVD is not listed by Emulator.", "Provisioning")
    verified = _resolve_profile(sdk, emulator, profile, resolved["avdName"])
    return {"created": True, "avdName": resolved["avdName"], "profileId": resolved["profileId"],
            "exitCode": result.returncode, "verified": verified["avdExists"]}


def _acceleration(emulator: Path) -> dict:
    result = _run([str(emulator), "-accel-check"], timeout=20, check=False)
    output = (result.stdout + "\n" + result.stderr).strip()[-3000:]
    usable = bool(re.search(r"(?:installed|detected)\s+and\s+usable|hypervisor\s+is\s+usable", output, re.I))
    return {"status": "available" if usable and result.returncode == 0 else "unavailable-or-unknown",
            "exitCode": result.returncode, "diagnostic": output,
            "verification": "Emulator -accel-check textual hypervisor usability diagnostic"}


def _port_available(port: int) -> bool:
    sockets = []
    try:
        for candidate in (port, port + 1):
            sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            sockets.append(sock)
            sock.bind(("127.0.0.1", candidate))
        return True
    except OSError:
        return False
    finally:
        for sock in sockets:
            sock.close()


def _acquire_avd_lock(avd_name: str, session_id: str) -> Path:
    root = _avd_home()
    root.mkdir(parents=True, exist_ok=True)
    lock_path = root / f".gplatform-{avd_name}.session-lock.json"
    payload = json.dumps({"schema": "gplatform.android-avd-lock.v1",
                          "avdName": avd_name, "sessionId": session_id,
                          "pid": os.getpid(), "createdAtUtc": _utc()}) + "\n"
    try:
        descriptor = os.open(lock_path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    except FileExistsError as exc:
        raise EmulatorError("AvdSessionBusy", f"AVD {avd_name} is locked by another GPlatform session; inspect {lock_path} before manual stale-lock recovery.", "Ownership") from exc
    with os.fdopen(descriptor, "w", encoding="utf-8") as stream:
        stream.write(payload)
        stream.flush()
        os.fsync(stream.fileno())
    return lock_path


def _release_avd_lock(lock_path: Path, session_id: str, avd_name: str | None = None) -> str:
    if not lock_path.exists():
        return "missing"
    try:
        record = json.loads(lock_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise EmulatorError("AvdLockUnreadable", f"Cannot verify AVD lock ownership: {exc}", "Cleanup") from exc
    if (not isinstance(record, dict) or record.get("schema") != "gplatform.android-avd-lock.v1"
            or record.get("sessionId") != session_id
            or (avd_name is not None and record.get("avdName") != avd_name)):
        raise EmulatorError("AvdLockOwnershipMismatch", "AVD lock belongs to a different or unverifiable session; refusing to remove it.", "Cleanup")
    lock_path.unlink()
    return "released"


def _choose_port(requested: int | None) -> int:
    candidates = [requested] if requested is not None else range(5554, 5683, 2)
    for port in candidates:
        if port < 5554 or port > 5682 or port % 2:
            raise EmulatorError("InvalidEmulatorPort", "Emulator console port must be an even value from 5554 through 5682.", "Starting")
        if _port_available(port):
            return port
        if requested is not None:
            raise EmulatorError("EmulatorPortInUse", f"Emulator console/ADB port pair {port}/{port + 1} is already in use.", "Starting")
    raise EmulatorError("NoEmulatorPortAvailable", "No free Emulator console/ADB port pair exists in 5554..5683.", "Starting")


def _process_matches(pid: int, executable: str, avd: str, port: int) -> bool:
    expected = [str(Path(executable).resolve()), "-avd", avd, "-port", str(port)]
    try:
        if sys.platform.startswith("linux"):
            raw = Path(f"/proc/{pid}/cmdline").read_bytes().split(b"\0")
            actual = [x.decode("utf-8", "replace") for x in raw if x]
        elif os.name == "nt":
            query = "(Get-CimInstance Win32_Process -Filter 'ProcessId = %d').CommandLine" % pid
            result = _run(["powershell", "-NoProfile", "-NonInteractive", "-Command", query], timeout=10, check=False)
            actual = [item.strip('"') for item in shlex.split(result.stdout.strip(), posix=False)] if result.stdout.strip() else []
        else:
            result = _run(["ps", "-ww", "-p", str(pid), "-o", "command="], timeout=10, check=False)
            actual = shlex.split(result.stdout.strip()) if result.stdout.strip() else []
        return bool(actual and Path(actual[0]).resolve() == Path(expected[0]).resolve()
                    and all(expected[i] in actual for i in (1, 2, 3, 4)))
    except (OSError, ValueError, EmulatorError):
        return False


def _wait_guest(adb: Path, serial: str, expected_api: int, expected_abi: str,
                process: subprocess.Popen | None, timeout: int) -> dict:
    deadline = time.monotonic() + timeout
    last = "ADB device not online"
    while time.monotonic() < deadline:
        if process is not None and process.poll() is not None:
            raise EmulatorError("EmulatorExitedDuringBoot", f"Emulator process exited with code {process.returncode}: {last}", "Boot")
        try:
            state = _adb(adb, serial, "get-state", timeout=5, check=False).stdout.strip()
            if state == "device":
                boot = _adb(adb, serial, "shell", "getprop", "sys.boot_completed", timeout=5, check=False).stdout.strip()
                api_text = _adb(adb, serial, "shell", "getprop", "ro.build.version.sdk", timeout=5, check=False).stdout.strip()
                abi_text = _adb(adb, serial, "shell", "getprop", "ro.product.cpu.abi", timeout=5, check=False).stdout.strip()
                if boot == "1":
                    if not api_text.isdigit() or int(api_text) != expected_api:
                        raise EmulatorError("GuestApiMismatch", f"Booted guest API {api_text!r} differs from required API {expected_api}.", "GuestValidation")
                    if abi_text != expected_abi:
                        raise EmulatorError("GuestAbiMismatch", f"Booted guest ABI {abi_text!r} differs from required ABI {expected_abi}.", "GuestValidation")
                    return {"state": "device", "bootCompleted": True,
                            "apiLevel": int(api_text), "primaryAbi": abi_text,
                            "serial": serial}
                last = f"ADB online; sys.boot_completed={boot!r}"
            else:
                last = f"ADB state={state!r}"
        except AdbError as exc:
            last = str(exc)
        time.sleep(1)
    raise EmulatorError("EmulatorBootTimeout", f"Guest did not become ready within {timeout}s: {last}", "Boot")


def start_session(sdk: Path, emulator: Path, profile: dict, *, avd_name: str | None = None,
                  port: int | None = None, headless: bool | None = None,
                  timeout: int = 240, project_dir: Path | None = None,
                  session_file: Path | None = None) -> dict:
    resolved = _resolve_profile(sdk, emulator, profile, avd_name)
    if session_file is not None and session_file.exists():
        raise EmulatorError("SessionFileAlreadyExists", "Refusing to overwrite an existing Emulator ownership record.", "Ownership")
    if not resolved["avdExists"]:
        raise EmulatorError("AvdNotProvisioned", f"AVD {resolved['avdName']} does not exist. Run provision explicitly first.", "Profile")
    selected_port = _choose_port(port)
    serial = f"emulator-{selected_port}"
    adb, adb_component = _toolchain_adb(project_dir)
    devices = _adb(adb, None, "devices", "-l", timeout=15).stdout
    if re.search(rf"^{re.escape(serial)}\s+device\b", devices, re.M):
        raise EmulatorError("EmulatorSerialAlreadyOnline", f"Serial {serial} is already online; refusing to claim or stop a pre-existing device.", "Ownership")
    command = [str(emulator), "-avd", resolved["avdName"], "-port", str(selected_port),
               "-gpu", resolved["graphics"]["gpu"], "-no-snapshot-load", "-no-snapshot-save"]
    is_headless = resolved["executionMode"] == "headless" if headless is None else bool(headless)
    if is_headless:
        command.append("-no-window")
    started = time.monotonic()
    session_id = str(uuid.uuid4())
    avd_lock = _acquire_avd_lock(resolved["avdName"], session_id)
    log_path = session_file.with_suffix(session_file.suffix + ".emulator.log") if session_file else None
    log_stream = None
    try:
        if log_path:
            log_path.parent.mkdir(parents=True, exist_ok=True)
            log_stream = log_path.open("ab")
        process = subprocess.Popen(command, stdin=subprocess.DEVNULL,
                                   stdout=log_stream if log_stream else subprocess.DEVNULL,
                                   stderr=subprocess.STDOUT if log_stream else subprocess.DEVNULL,
                                   shell=False,
                                   creationflags=subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" else 0,
                                   start_new_session=(os.name != "nt"))
    except OSError as exc:
        if log_stream:
            log_stream.close()
        _release_avd_lock(avd_lock, session_id, resolved["avdName"])
        raise EmulatorError("EmulatorStartFailed", f"Cannot start Emulator: {exc}", "Starting") from exc
    finally:
        if log_stream:
            log_stream.close()
    record = {"schema": SCHEMA, "sessionId": session_id, "createdAtUtc": _utc(),
              "profileId": resolved["profileId"], "avdName": resolved["avdName"],
              "process": {"pid": process.pid, "executable": str(emulator), "port": selected_port,
                          "command": command, "ownedBySession": True},
              "avdLock": {"path": str(avd_lock), "sessionId": session_id},
              "device": {"serial": serial, "serialRef": hashlib.sha256(serial.encode()).hexdigest()[:16]},
              "emulator": {"version": None, "host": platform.platform()},
              "systemImage": resolved["systemImage"], "graphics": {
                  "requestedGpuBackend": resolved["graphics"]["gpu"],
                  "actualGpuBackend": "not-reported-by-emulator-cli",
                  "hostAcceleration": _acceleration(emulator)},
              "headless": is_headless, "logs": {"emulatorProcess": str(log_path) if log_path else None},
              "stages": {"processStarted": True,
                  "adbOnline": False, "bootCompleted": False, "guestApiVerified": False,
                  "guestAbiVerified": False, "artifactInstalled": "NOT_RUN",
                  "activityLaunched": "NOT_RUN", "runtimeReady": "NOT_RUN",
                  "testSuite": "NOT_RUN"}, "status": "booting"}
    try:
        record["emulator"]["version"] = _run([str(emulator), "-version"], timeout=12).stdout.strip()[:500]
        guest = _wait_guest(adb, serial, resolved["systemImage"]["apiLevel"],
                            resolved["systemImage"]["abi"], process, timeout)
        record["device"].update(guest)
        record["stages"].update({"adbOnline": True, "bootCompleted": True,
                                 "guestApiVerified": True, "guestAbiVerified": True})
        record["status"] = "guest-ready-deployment-not-run"
        record["durationSeconds"] = round(time.monotonic() - started, 3)
        if session_file:
            _atomic_json(session_file, record)
        return record
    except BaseException:
        if process.poll() is None:
            try:
                if os.name == "nt":
                    _run(["taskkill", "/PID", str(process.pid), "/T"], timeout=10, check=False)
                else:
                    os.killpg(process.pid, signal.SIGTERM)
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                if os.name == "nt":
                    _run(["taskkill", "/F", "/PID", str(process.pid), "/T"], timeout=10, check=False)
                else:
                    os.killpg(process.pid, signal.SIGKILL)
                process.wait(timeout=5)
            except (OSError, ProcessLookupError):
                pass
        try:
            _release_avd_lock(avd_lock, session_id, resolved["avdName"])
        except EmulatorError:
            pass
        raise


def deploy_session(session_file: Path, *, apk: Path, expected_sha256: str,
                   build_report: Path, package: str, activity: str,
                   variant: str, report_path: Path, project_dir: Path | None = None,
                   min_sdk: int | None = None, export_id: str | None = None,
                   build_id: str | None = None, expected_cert_sha256: str | None = None,
                   replace: bool = True, log_capture: bool = True,
                   timeout: int = 180) -> dict:
    try:
        record = json.loads(session_file.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise EmulatorError("SessionRecordUnreadable", f"Cannot read Emulator session: {exc}", "Deployment") from exc
    if not isinstance(record, dict) or record.get("schema") != SCHEMA:
        raise EmulatorError("SessionRecordInvalid", "Session record schema is invalid.", "Deployment")
    process = record.get("process", {})
    device = record.get("device", {})
    lock = record.get("avdLock", {})
    if not isinstance(process, dict) or not isinstance(device, dict) or not isinstance(lock, dict):
        raise EmulatorError("SessionOwnershipMissing", "Session is missing process, device or AVD-lock ownership metadata.", "Deployment")
    pid, executable, avd, port = process.get("pid"), process.get("executable"), record.get("avdName"), process.get("port")
    serial = device.get("serial")
    if (process.get("ownedBySession") is not True or not isinstance(pid, int)
            or not isinstance(executable, str) or not isinstance(avd, str)
            or not isinstance(port, int) or not isinstance(serial, str)):
        raise EmulatorError("SessionOwnershipMissing", "Session does not contain complete owned-device evidence.", "Deployment")
    if not _process_matches(pid, executable, avd, port):
        raise EmulatorError("OwnedEmulatorNotRunning", "The exact Emulator process recorded by this session is not running.", "Deployment")
    expected_lock = (_avd_home() / f".gplatform-{avd}.session-lock.json").resolve()
    if lock.get("sessionId") != record.get("sessionId") or not isinstance(lock.get("path"), str) or Path(lock["path"]).resolve() != expected_lock:
        raise EmulatorError("AvdLockOwnershipMismatch", "Session does not own the expected AVD userdata lock path.", "Deployment")
    try:
        lock_record = json.loads(expected_lock.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise EmulatorError("AvdLockUnreadable", f"Cannot verify AVD session lock: {exc}", "Deployment") from exc
    if (not isinstance(lock_record, dict) or lock_record.get("sessionId") != record.get("sessionId")
            or lock_record.get("avdName") != avd):
        raise EmulatorError("AvdLockOwnershipMismatch", "AVD userdata is not exclusively owned by this session.", "Deployment")
    adb, _ = _toolchain_adb(project_dir)
    state = _adb(adb, serial, "get-state", timeout=12).stdout.strip()
    if state != "device":
        raise EmulatorError("EmulatorDeviceOffline", f"Owned Emulator serial {serial} is not online in ADB.", "Deployment")
    deployment = deploy_apk(apk, serial=serial, package=package, component=activity,
                             expected_sha256=expected_sha256, output=report_path,
                             build_report=build_report, project_dir=project_dir,
                             min_sdk=min_sdk, export_id=export_id, build_id=build_id,
                             variant=variant, expected_cert_sha256=expected_cert_sha256,
                             replace=replace, log_capture=log_capture, timeout=timeout)
    stages = deployment.get("stages", {})
    record.setdefault("stages", {}).update({
        "artifactInstalled": bool(stages.get("installSucceeded")),
        "installVerified": bool(stages.get("installVerified")),
        "activityLaunched": bool(stages.get("launchRequested")),
        "runtimeReady": "NOT_RUN",
        "testSuite": "NOT_RUN"})
    record["deployment"] = {"status": deployment.get("status"),
                             "reportPath": str(report_path),
                             "deploymentSessionId": deployment.get("deploymentSessionId")}
    record["status"] = ("deployed-process-unverified"
                         if deployment.get("status") == "process_started_runtime_unverified"
                         else "deployment-failed")
    _atomic_json(session_file, record)
    return {"sessionId": record.get("sessionId"), "serial": serial,
            "deploymentStatus": deployment.get("status"),
            "runtimeReady": "NOT_RUN", "testSuite": "NOT_RUN",
            "reportPath": str(report_path)}


def stop_session(session_file: Path, *, timeout: int = 20) -> dict:
    try:
        record = json.loads(session_file.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise EmulatorError("SessionRecordUnreadable", f"Cannot read owned session record: {exc}", "Ownership") from exc
    if not isinstance(record, dict) or record.get("schema") != SCHEMA:
        raise EmulatorError("SessionRecordInvalid", "Session record schema is invalid.", "Ownership")
    proc = record.get("process", {})
    pid, executable, avd, port = proc.get("pid"), proc.get("executable"), record.get("avdName"), proc.get("port")
    if proc.get("ownedBySession") is not True or not isinstance(pid, int) or not isinstance(executable, str) or not isinstance(avd, str) or not isinstance(port, int):
        raise EmulatorError("SessionOwnershipMissing", "Session does not contain complete process ownership evidence.", "Ownership")
    if not _process_matches(pid, executable, avd, port):
        raise EmulatorError("OwnedProcessNotFound", "The recorded PID is not the exact Emulator command created by this session; refusing to signal it.", "Ownership")
    try:
        if os.name == "nt":
            _run(["taskkill", "/PID", str(pid), "/T"], timeout=timeout, check=False)
        else:
            os.killpg(pid, signal.SIGTERM)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline and _process_matches(pid, executable, avd, port):
            time.sleep(0.25)
        if _process_matches(pid, executable, avd, port):
            if os.name == "nt":
                _run(["taskkill", "/F", "/PID", str(pid), "/T"], timeout=10, check=False)
            else:
                os.killpg(pid, signal.SIGKILL)
    except (OSError, ProcessLookupError) as exc:
        raise EmulatorError("EmulatorStopFailed", f"Unable to stop owned Emulator process: {exc}", "Cleanup") from exc
    lock = record.get("avdLock", {})
    lock_status = "not-recorded"
    expected_lock = (_avd_home() / f".gplatform-{avd}.session-lock.json").resolve()
    if isinstance(lock, dict) and isinstance(lock.get("path"), str) and lock.get("sessionId") == record.get("sessionId") and Path(lock["path"]).resolve() == expected_lock:
        try:
            lock_status = _release_avd_lock(expected_lock, record["sessionId"], avd)
        except EmulatorError as exc:
            record["status"] = "stopped-cleanup-incomplete"
            record.setdefault("cleanup", {}).update({"process": "stopped-owned-process", "avdLock": "ownership-conflict", "error": str(exc)})
            record["finishedAtUtc"] = _utc()
            _atomic_json(session_file, record)
            raise
    if isinstance(lock, dict) and lock.get("sessionId") == record.get("sessionId") and lock.get("path") and Path(lock["path"]).resolve() != expected_lock:
        record["status"] = "stopped-cleanup-incomplete"
        record.setdefault("cleanup", {}).update({"process": "stopped-owned-process", "avdLock": "path-mismatch"})
        record["finishedAtUtc"] = _utc()
        _atomic_json(session_file, record)
        raise EmulatorError("AvdLockOwnershipMismatch", "Refusing to unlink a lock outside the expected AVD home.", "Cleanup")
    record["status"] = "stopped"
    record.setdefault("cleanup", {}).update({"process": "stopped-owned-process", "avdLock": lock_status})
    record["finishedAtUtc"] = _utc()
    _atomic_json(session_file, record)
    return {"sessionId": record["sessionId"], "avdName": avd, "pid": pid,
            "status": "stopped", "avdLock": lock_status,
            "userdataDeleted": False, "adbServerStopped": False}


def inspect(project_dir: Path | None, catalog: Path) -> dict:
    sdk, emulator, emu = _resolve(project_dir)
    data = _profiles(catalog)
    images = _image_inventory(sdk)
    avds = _list_avds(emulator)
    return {"schema": "gplatform.android-emulator-inventory.v1", "emulator": emu,
            "sdk": str(sdk), "systemImages": images, "avds": avds,
            "profiles": [{"profileId": p["profileId"], "avdName": p["avdName"],
                          "imageInstalled": any(x["package"] == p["systemImagePackage"] for x in images),
                          "avdExists": p["avdName"] in avds,
                          "systemImagePackage": p["systemImagePackage"]} for p in data["profiles"]],
            "hostAcceleration": _acceleration(emulator)}


def main(argv=None) -> int:
    default_catalog = Path(__file__).resolve().parents[1] / "profiles" / "android-emulator-profiles.v1.json"
    parser = argparse.ArgumentParser(description="GPlatform Android Emulator/AVD lifecycle orchestrator.")
    parser.add_argument("--project-dir", type=Path)
    parser.add_argument("--catalog", type=Path, default=default_catalog)
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("inventory", help="List installed images, AVDs and profile resolution prerequisites.")
    provision = sub.add_parser("provision", help="Create a missing AVD from an already-installed system image.")
    provision.add_argument("--profile", required=True)
    provision.add_argument("--avd-name")
    start = sub.add_parser("start", help="Start one explicit profile and wait for verified guest boot readiness.")
    start.add_argument("--profile", required=True)
    start.add_argument("--avd-name")
    start.add_argument("--port", type=int)
    start.add_argument("--headless", action="store_true", default=None)
    start.add_argument("--timeout", type=int, default=240)
    start.add_argument("--session-file", type=Path, required=True)
    deploy = sub.add_parser("deploy", help="Install and launch a verified APK on the Emulator owned by a session.")
    deploy.add_argument("--session-file", type=Path, required=True)
    deploy.add_argument("--apk", type=Path, required=True)
    deploy.add_argument("--sha256", required=True)
    deploy.add_argument("--build-report", type=Path, required=True)
    deploy.add_argument("--package", required=True)
    deploy.add_argument("--activity", required=True)
    deploy.add_argument("--variant", choices=("debug", "profile", "release"), required=True)
    deploy.add_argument("--report", type=Path, required=True)
    deploy.add_argument("--min-sdk", type=int)
    deploy.add_argument("--export-id")
    deploy.add_argument("--build-id")
    deploy.add_argument("--expected-cert-sha256")
    deploy.add_argument("--no-replace", action="store_true")
    deploy.add_argument("--no-logcat", action="store_true")
    deploy.add_argument("--timeout", type=int, default=180)
    stop = sub.add_parser("stop", help="Stop only the Emulator process proven to belong to a saved session.")
    stop.add_argument("--session-file", type=Path, required=True)
    stop.add_argument("--timeout", type=int, default=20)
    args = parser.parse_args(argv)
    try:
        if args.command == "stop":
            result = stop_session(args.session_file, timeout=args.timeout)
        elif args.command == "deploy":
            if args.timeout < 30 or args.timeout > 1800:
                raise EmulatorError("InvalidTimeout", "Deployment timeout must be between 30 and 1800 seconds.", "Deployment")
            result = deploy_session(args.session_file, apk=args.apk,
                                    expected_sha256=args.sha256, build_report=args.build_report,
                                    package=args.package, activity=args.activity, variant=args.variant,
                                    report_path=args.report, project_dir=args.project_dir,
                                    min_sdk=args.min_sdk, export_id=args.export_id, build_id=args.build_id,
                                    expected_cert_sha256=args.expected_cert_sha256,
                                    replace=not args.no_replace, log_capture=not args.no_logcat,
                                    timeout=args.timeout)
        else:
            sdk, emulator, _ = _resolve(args.project_dir)
            catalog = _profiles(args.catalog)
            if args.command == "inventory":
                result = inspect(args.project_dir, args.catalog)
            else:
                profile = next((p for p in catalog["profiles"] if p["profileId"] == args.profile), None)
                if profile is None:
                    raise EmulatorError("UnknownProfile", f"Profile {args.profile!r} is not defined in the catalog.", "Profile")
                if args.command == "provision":
                    result = provision_avd(sdk, emulator, profile, args.avd_name)
                else:
                    if args.timeout < 30 or args.timeout > 1800:
                        raise EmulatorError("InvalidTimeout", "Boot timeout must be between 30 and 1800 seconds.", "Boot")
                    result = start_session(sdk, emulator, profile, avd_name=args.avd_name,
                                           port=args.port, headless=args.headless,
                                           timeout=args.timeout, project_dir=args.project_dir,
                                           session_file=args.session_file)
        print(json.dumps(result, indent=2, ensure_ascii=False))
        return 0
    except (EmulatorError, AdbError, OSError, ValueError) as exc:
        payload = {"error": {"code": getattr(exc, "code", "EmulatorOperationFailed"),
                             "stage": getattr(exc, "stage", "Orchestrating"), "message": str(exc)}}
        print(json.dumps(payload, ensure_ascii=False), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
