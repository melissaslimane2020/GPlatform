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
from gplatform_android_adb import _toolchain_adb, _adb, AdbError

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
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_suffix(path.suffix + ".tmp")
    temp.write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    os.replace(temp, path)


def _run(args: list[str], timeout: int = 30, check: bool = True) -> subprocess.CompletedProcess:
    try:
        result = subprocess.run(args, capture_output=True, text=True, errors="replace",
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
        configured_image = config.get("image.sysdir.1", "").strip("/")
        expected_dir = Path(image["path"]).relative_to(sdk).as_posix()
        if configured_abi and configured_abi != image["abi"]:
            raise EmulatorError("AvdAbiMismatch", f"AVD {selected} ABI {configured_abi} differs from profile {image['abi']}.", "Profile")
        if configured_image and configured_image != expected_dir:
            raise EmulatorError("AvdSystemImageMismatch", f"AVD {selected} system image differs from profile package.", "Profile")
        screen = profile.get("screen", {})
        for field, key in (("width", "hw.lcd.width"), ("height", "hw.lcd.height"), ("density", "hw.lcd.density")):
            if field in screen and key in config and config[key].isdigit() and int(config[key]) != int(screen[field]):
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
    match = re.search(r"accel:\s*(\d+)", output, re.I)
    return {"status": "available" if match and match.group(1) == "1" else "unavailable-or-unknown",
            "exitCode": result.returncode, "diagnostic": output}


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
            actual = shlex.split(result.stdout.strip(), posix=False) if result.stdout.strip() else []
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
        raise EmulatorError("EmulatorStartFailed", f"Cannot start Emulator: {exc}", "Starting") from exc
    finally:
        if log_stream:
            log_stream.close()
    record = {"schema": SCHEMA, "sessionId": session_id, "createdAtUtc": _utc(),
              "profileId": resolved["profileId"], "avdName": resolved["avdName"],
              "process": {"pid": process.pid, "executable": str(emulator), "port": selected_port,
                          "command": command, "ownedBySession": True},
              "device": {"serial": serial, "serialRef": hashlib.sha256(serial.encode()).hexdigest()[:16]},
              "emulator": {"version": None, "host": platform.platform()},
