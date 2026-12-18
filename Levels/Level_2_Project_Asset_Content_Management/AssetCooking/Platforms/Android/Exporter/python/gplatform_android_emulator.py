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
