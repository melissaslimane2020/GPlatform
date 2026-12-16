#!/usr/bin/env python3
"""Stage, verify, activate, diagnose, and roll back immutable Engine package releases."""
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
import tempfile
import time
import uuid
from pathlib import Path
from typing import Any

MANIFEST = "engine-release-manifest.json"
VERSION_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9.+_-]{0,63}$")


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def atomic_text(path: Path, value: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temporary = tempfile.mkstemp(prefix=path.name + ".", suffix=".tmp", dir=str(path.parent))
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as stream:
            stream.write(value.rstrip("\n") + "\n")
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
    except Exception:
        try:
            os.unlink(temporary)
        except OSError:
            pass
        raise


class ReleaseLock:
    def __init__(self, root: Path):
        self.path = root / ".release-operation.lock"
        self.fd: int | None = None

    def __enter__(self):
        self.path.parent.mkdir(parents=True, exist_ok=True)
        try:
            self.fd = os.open(str(self.path), os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
            os.write(self.fd, f"pid={os.getpid()} time={int(time.time())}\n".encode())
            os.fsync(self.fd)
        except FileExistsError as exc:
            raise RuntimeError(f"another release operation may be active; inspect stale lock: {self.path}") from exc
        return self

    def __exit__(self, exc_type, exc, tb):
        if self.fd is not None:
            os.close(self.fd)
        try:
            self.path.unlink()
        except FileNotFoundError:
            pass


def release_path(root: Path, release_id: str) -> Path:
    if not VERSION_RE.fullmatch(release_id):
        raise ValueError("release id may contain only letters, digits, dot, plus, underscore, and hyphen")
    return root / "releases" / release_id


def required_package_files(package: Path) -> None:
    if not (package / "include" / "Engine" / "Engine.hpp").is_file():
        raise ValueError("package is missing include/Engine/Engine.hpp")
    if not (package / "lib" / "cmake" / "Engine" / "EngineConfig.cmake").is_file():
        raise ValueError("package is missing lib/cmake/Engine/EngineConfig.cmake")
    libraries = list((package / "lib").glob("*Engine*")) if (package / "lib").is_dir() else []
    if not any(item.is_file() for item in libraries):
        raise ValueError("package is missing the Engine library under lib/")


def make_manifest(package: Path, release_id: str, version: str, target: str,
                  revision: str) -> dict[str, Any]:
    files = {}
    for path in sorted(package.rglob("*")):
        if path.is_file() and path.name != MANIFEST:
            files[path.relative_to(package).as_posix()] = {
                "size": path.stat().st_size,
                "sha256": sha256(path),
            }
    return {
        "schema": "gplatform.engine.release.v1",
        "release_id": release_id,
        "version": version,
        "target": target,
        "source_revision": revision,
        "created_unix_seconds": int(time.time()),
        "files": files,
    }


def verify_release(path: Path, expected_release_id: str | None = None) -> dict[str, Any]:
    manifest_path = path / MANIFEST
    if not manifest_path.is_file():
        raise ValueError(f"release manifest missing: {manifest_path}")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest.get("schema") != "gplatform.engine.release.v1":
        raise ValueError("unsupported or invalid release manifest schema")
    expected_id = expected_release_id if expected_release_id is not None else path.name
    if manifest.get("release_id") != expected_id:
        raise ValueError("release manifest ID does not match its immutable directory name")
    expected = manifest.get("files")
    if not isinstance(expected, dict) or not expected:
        raise ValueError("release manifest has no file inventory")
    actual = {
        item.relative_to(path).as_posix()
        for item in path.rglob("*") if item.is_file() and item.name != MANIFEST
    }
    if actual != set(expected):
        missing = sorted(set(expected) - actual)
        extra = sorted(actual - set(expected))
        raise ValueError(f"release file inventory mismatch; missing={missing}, extra={extra}")
    for relative, metadata in expected.items():
        if not isinstance(metadata, dict):
            raise ValueError(f"invalid manifest entry: {relative}")
        file_path = path / relative
        if file_path.stat().st_size != metadata.get("size"):
            raise ValueError(f"size mismatch: {relative}")
        if sha256(file_path) != metadata.get("sha256"):
            raise ValueError(f"SHA-256 mismatch: {relative}")
    required_package_files(path)
    return manifest


def read_pointer(root: Path, name: str) -> str | None:
    pointer = root / name
    if not pointer.exists():
        return None
    value = pointer.read_text(encoding="utf-8").strip()
    if not value:
        return None
    release_path(root, value)
    return value


def stage(args) -> dict[str, Any]:
    root = args.root.resolve()
    package = args.package.resolve()
    required_package_files(package)
    release_id = f"{args.version}-{args.target}"
    destination = release_path(root, release_id)
    root.mkdir(parents=True, exist_ok=True)
    with ReleaseLock(root):
        if destination.exists():
            raise FileExistsError(f"immutable release already exists: {destination}")
        staging = root / "releases" / (".staging-" + uuid.uuid4().hex)
        staging.parent.mkdir(parents=True, exist_ok=True)
        try:
            shutil.copytree(package, staging)
            manifest = make_manifest(staging, release_id, args.version, args.target, args.revision)
            (staging / MANIFEST).write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n",
                                            encoding="utf-8")
            # The staging directory has a temporary name; validate against the
            # final immutable release ID before the atomic publication rename.
            verify_release(staging, expected_release_id=release_id)
            os.replace(staging, destination)
        except Exception:
            shutil.rmtree(staging, ignore_errors=True)
            raise
    return {"status": "staged", "release_id": release_id, "path": str(destination),
            "files": len(manifest["files"]), "manifest": str(destination / MANIFEST)}


def activate(args) -> dict[str, Any]:
    root = args.root.resolve()
    root.mkdir(parents=True, exist_ok=True)
    with ReleaseLock(root):
        target = release_path(root, args.release_id)
        manifest = verify_release(target)
        current = read_pointer(root, "CURRENT")
        if current and current != args.release_id:
            verify_release(release_path(root, current))
            atomic_text(root / "PREVIOUS", current)
        atomic_text(root / "CURRENT", args.release_id)
    return {"status": "active", "release_id": args.release_id,
            "version": manifest["version"], "previous": current}


def rollback(args) -> dict[str, Any]:
    root = args.root.resolve()
    with ReleaseLock(root):
        previous = read_pointer(root, "PREVIOUS")
        current = read_pointer(root, "CURRENT")
        if not previous:
            raise RuntimeError("no PREVIOUS release is recorded; rollback is not possible")
        verify_release(release_path(root, previous))
        if current:
            atomic_text(root / "PREVIOUS", current)
        atomic_text(root / "CURRENT", previous)
    return {"status": "rolled_back", "active_release": previous, "replaced_release": current}


def diagnose(args) -> dict[str, Any]:
    root = args.root.resolve()
    result: dict[str, Any] = {
        "schema": "gplatform.engine.diagnostics.v1",
        "host": {"os": platform.platform(), "architecture": platform.machine(),
                 "python": sys.version, "logical_cpus": os.cpu_count()},
        "tools": {},
        "release_root": str(root),
        "pointers": {},
        "checks": {},
    }
    for tool in ("cmake", "ctest", "c++", "clang++", "cl"):
        executable = shutil.which(tool)
        result["tools"][tool] = executable
        if executable and tool in ("cmake", "ctest"):
            probe = subprocess.run([executable, "--version"], text=True,
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
            result["tools"][tool + "_version"] = probe.stdout.splitlines()[0] if probe.stdout else "unknown"
    for pointer in ("CURRENT", "PREVIOUS"):
        release_id = read_pointer(root, pointer)
        result["pointers"][pointer] = release_id
        if release_id:
            try:
                manifest = verify_release(release_path(root, release_id))
                result["checks"][pointer] = {"valid": True, "version": manifest["version"],
                                             "target": manifest["target"]}
            except (OSError, ValueError, json.JSONDecodeError) as exc:
                result["checks"][pointer] = {"valid": False, "error": str(exc)}
        else:
            result["checks"][pointer] = {"valid": None, "reason": "pointer not configured"}
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    stage_parser = sub.add_parser("stage", help="copy and checksum an installed Engine package")
    stage_parser.add_argument("--package", type=Path, required=True)
    stage_parser.add_argument("--root", type=Path, required=True)
    stage_parser.add_argument("--version", required=True)
    stage_parser.add_argument("--target", required=True)
    stage_parser.add_argument("--revision", required=True)
    activate_parser = sub.add_parser("activate", help="atomically select a verified release")
    activate_parser.add_argument("--root", type=Path, required=True)
    activate_parser.add_argument("--release-id", required=True)
    rollback_parser = sub.add_parser("rollback", help="atomically restore the PREVIOUS verified release")
    rollback_parser.add_argument("--root", type=Path, required=True)
    for name in ("verify", "diagnose"):
        item = sub.add_parser(name)
        item.add_argument("--root", type=Path, required=True)
        if name == "verify":
            item.add_argument("--release-id", required=True)
    args = parser.parse_args()
    try:
        if args.command == "stage":
            result = stage(args)
        elif args.command == "activate":
            result = activate(args)
        elif args.command == "rollback":
            result = rollback(args)
        elif args.command == "verify":
            manifest = verify_release(release_path(args.root.resolve(), args.release_id))
            result = {"status": "verified", "release_id": args.release_id,
                      "version": manifest["version"], "target": manifest["target"],
                      "files": len(manifest["files"])}
        else:
            result = diagnose(args)
        print(json.dumps(result, indent=2, sort_keys=True))
        return 0
    except (OSError, ValueError, RuntimeError, json.JSONDecodeError) as exc:
        print(json.dumps({"status": "error", "error": str(exc)}, indent=2), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
