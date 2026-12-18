#!/usr/bin/env python3
"""Build GPlatform's owned Android native targets with the locked NDK, one ABI per build."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from gplatform_android_toolchain import ToolchainError, load_lock, resolve_toolchain
from gplatform_android_build import _elf_load_alignment

SCHEMA = "gplatform.android-native-build.v1"
SUPPORTED_ABIS = {"arm64-v8a": 183, "x86_64": 62}
TARGETS = (
    ("GPlatformAndroidGraphicsBackend", "libgplatform_renderer.so", "renderer", 5),
    ("GPlatformAndroidAudio", "libgplatform_audio.so", "audio", 7),
)


class NativeBuildError(RuntimeError):
    pass


def require(condition: bool, message: str) -> None:
    if not condition:
        raise NativeBuildError(message)


def _run(command: list[str], *, cwd: Path, timeout: int) -> subprocess.CompletedProcess:
    try:
        return subprocess.run(command, cwd=cwd, capture_output=True, text=True,
                              errors="replace", timeout=timeout, shell=False)
    except subprocess.TimeoutExpired as exc:
        raise NativeBuildError(f"Native build command timed out after {timeout}s: {command[0]}") from exc
    except OSError as exc:
        raise NativeBuildError(f"Cannot execute native build command {command[0]}: {exc}") from exc


def _checked(command: list[str], *, cwd: Path, timeout: int, label: str, log: Path) -> str:
    result = _run(command, cwd=cwd, timeout=timeout)
    output = result.stdout + result.stderr
    log.parent.mkdir(parents=True, exist_ok=True)
    log.write_text(output, encoding="utf-8", errors="replace")
    require(result.returncode == 0,
            f"{label} failed with exit code {result.returncode}. Full log: {log}\n{output[-8000:]}")
    return output


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def _elf_machine(path: Path) -> int:
    data = path.read_bytes()
    require(len(data) >= 20 and data[:4] == b"\x7fELF" and data[5] == 1,
            f"Native artifact is not a little-endian ELF file: {path}")
    require(data[4] == 2, f"Android 64-bit ABI requires ELF64: {path}")
    return int.from_bytes(data[18:20], "little")


def _component(report: dict, name: str) -> dict:
    return next((item for item in report.get("components", []) if item.get("name") == name), {})


def _resolve_tools(source_root: Path, miniaudio_include: Path) -> tuple[Path, Path, Path, dict]:
    # The source checkout is not a generated Android Gradle project. Resolve the host SDK/NDK only;
    # generated-project Gradle checks belong to the exporter/build lane and must not poison NDK readiness.
    report = resolve_toolchain()
    ndk_record = _component(report, "android-ndk")
    cmake_record = _component(report, "cmake")
    ndk_toolchain_record = _component(report, "android-ndk-toolchain")
    for label, record in (("Android NDK", ndk_record), ("CMake", cmake_record),
                          ("NDK CMake toolchain", ndk_toolchain_record)):
        require(record.get("status") == "compatible",
                f"{label} is not ready: {record.get('remediation') or record.get('status')}")
    ndk = Path(ndk_record["resolvedPath"]).resolve(strict=True)
    cmake = Path(cmake_record["resolvedPath"]).resolve(strict=True)
    toolchain = ndk / "build/cmake/android.toolchain.cmake"
    require(toolchain.is_file(), f"Official NDK toolchain file is missing: {toolchain}")
    require(miniaudio_include.is_dir() and (miniaudio_include / "miniaudio.h").is_file(),
            "GPLATFORM_MINIAUDIO_INCLUDE_DIR must identify a directory containing miniaudio.h.")
    cmake_version = _run([str(cmake), "--version"], cwd=source_root, timeout=30)
    require(cmake_version.returncode == 0 and
            re.search(r"cmake version\s+" + re.escape(load_lock()["cmake"]["version"]) + r"\b",
                      cmake_version.stdout, re.IGNORECASE) is not None,
            "Resolved CMake executable does not match the repository toolchain lock.")
    ninja_candidates = [
        cmake.parent / ("ninja.exe" if os.name == "nt" else "ninja"),
        Path(shutil.which("ninja")) if shutil.which("ninja") else None,
    ]
    ninja = next((p.resolve() for p in ninja_candidates if p and p.is_file()), None)
    require(ninja is not None, "Ninja is required; install it with the locked Android SDK CMake package.")
    return cmake, ndk, ninja, report


def build(source_root: Path, output_root: Path, *, abis: list[str], variant: str,
          min_sdk: int, miniaudio_include: Path, timeout: int = 1800) -> dict:
    source_root = source_root.resolve(strict=True)
    require((source_root / "CMakeLists.txt").is_file(), "source root has no repository CMakeLists.txt.")
    require(abis and len(abis) == len(set(abis)) and set(abis) <= set(SUPPORTED_ABIS),
            f"ABIs must be a unique subset of {sorted(SUPPORTED_ABIS)}.")
    require(variant in ("debug", "profile", "release"), "variant must be debug, profile or release.")
    require(min_sdk == load_lock()["sdk"]["minSdk"], "minSdk must match the repository Android toolchain lock.")
    cmake, ndk, ninja, toolchain_report = _resolve_tools(source_root, miniaudio_include)
    lock = load_lock()
    ndk_properties = (ndk / "source.properties").read_text(encoding="utf-8", errors="replace")
    revision = re.search(r"^Pkg\.Revision\s*=\s*(.+)$", ndk_properties, re.MULTILINE)
    require(revision is not None and revision.group(1).strip() == lock["ndk"]["version"],
            "Resolved NDK revision differs from the repository lock.")
    git = _run(["git", "rev-parse", "HEAD"], cwd=source_root, timeout=30)
    require(git.returncode == 0 and re.fullmatch(r"[0-9a-f]{40}", git.stdout.strip()) is not None,
            "Cannot determine the exact source Git revision for the native build.")
    source_revision = git.stdout.strip()
    dirty = _run(["git", "status", "--porcelain"], cwd=source_root, timeout=30)
    require(dirty.returncode == 0 and not dirty.stdout.strip(),
            "Android native builds require a clean source worktree so sourceRevision identifies the exact compiled sources.")
    output_root = output_root.resolve()
    require(not output_root.exists() or (output_root.is_dir() and not any(output_root.iterdir())),
            f"Native artifact output must not exist or must be empty: {output_root}")
    output_root.parent.mkdir(parents=True, exist_ok=True)
    stage = Path(tempfile.mkdtemp(prefix=f".{output_root.name}.native-stage-", dir=output_root.parent))
    try:
        cmake_configuration = {"debug": "Debug", "profile": "RelWithDebInfo", "release": "Release"}[variant]
        native_libraries: dict[str, list[dict]] = {}
        logs = stage / "logs"
        for abi in abis:
            build_dir = stage / ".cmake" / abi / variant
            configure = [
                str(cmake), "-S", str(source_root), "-B", str(build_dir), "-G", "Ninja",
                f"-DCMAKE_MAKE_PROGRAM={ninja}",
                f"-DCMAKE_TOOLCHAIN_FILE={ndk / 'build/cmake/android.toolchain.cmake'}",
                f"-DCMAKE_ANDROID_NDK={ndk}",
                f"-DANDROID_ABI={abi}", f"-DANDROID_PLATFORM=android-{min_sdk}",
                f"-DCMAKE_BUILD_TYPE={cmake_configuration}",
                # Keep developer checkout paths out of DWARF compilation directories.
                f"-DCMAKE_C_FLAGS=-ffile-prefix-map={source_root.as_posix()}=.",
                f"-DCMAKE_CXX_FLAGS=-ffile-prefix-map={source_root.as_posix()}=.",
                "-DGPLATFORM_ANDROID_NATIVE_BUILD=ON",
                "-DANDROID_STL=c++_shared", "-DCMAKE_ANDROID_STL_TYPE=c++_shared",
                f"-DGPLATFORM_MINIAUDIO_INCLUDE_DIR={miniaudio_include.resolve(strict=True)}",
                "-DBUILD_TESTING=OFF", "-DGPLATFORM_BUILD_TESTS=OFF",
            ]
            if variant == "profile":
                configure.append("-DGPLATFORM_ANDROID_TRACE_INSTRUMENTATION=ON")
            else:
                configure.append("-DGPLATFORM_ANDROID_TRACE_INSTRUMENTATION=OFF")
            _checked(configure, cwd=source_root, timeout=timeout,
                     label=f"CMake configure for {abi}", log=logs / f"{abi}-configure.log")
            _checked([str(cmake), "--build", str(build_dir), "--target",
                      "GPlatformAndroidNativeArtifacts", "--parallel"],
                     cwd=source_root, timeout=timeout, label=f"Native build for {abi}",
                     log=logs / f"{abi}-build.log")
            records = []
            for target, filename, role, owner in TARGETS:
                matches = list(build_dir.rglob(filename))
                require(len(matches) == 1,
                        f"{target} must produce exactly one {filename} for {abi}; found {len(matches)}.")
                artifact = matches[0]
                require(_elf_machine(artifact) == SUPPORTED_ABIS[abi],
                        f"{filename} ELF machine type does not match {abi}.")
                alignments = _elf_load_alignment(artifact)
                require(all(value >= 16384 for value in alignments),
                        f"{filename} is not 16 KiB PT_LOAD aligned: {alignments}")
                destination = stage / abi / filename
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(artifact, destination)
                records.append({
                    "artifactId": f"gplatform-{role}",
                    "name": filename,
                    "path": f"{abi}/{filename}",
                    "sha256": _sha256(destination),
                    "sizeBytes": destination.stat().st_size,
                    "role": role,
                    "ownerLevel": owner,
                    "cmakeTarget": target,
                    "elfMachine": SUPPORTED_ABIS[abi],
                    "loadSegmentAlignments": alignments,
                    "pageSize16kValidated": True,
                })
            native_libraries[abi] = records
        # Keep complete configure/build logs, but do not ship bulky CMake caches or object files.
        shutil.rmtree(stage / ".cmake", ignore_errors=True)
        report = {
            "schema": SCHEMA,
            "status": "built",
            "sourceRevision": source_revision,
            "variant": variant,
            "minSdk": min_sdk,
            "abis": abis,
            "toolchain": {
                "ndk": lock["ndk"]["version"],
                "cmake": lock["cmake"]["version"],
                "generator": "Ninja",
                "cxxRuntime": "c++_shared",
                "debugInfo": "Debug/RelWithDebInfo/Release DWARF generated by CMake; source root is remapped to '.' with -ffile-prefix-map",
                "sourcePathMapping": {"sourceRoot": ".", "method": "-ffile-prefix-map"},
            },
            "nativeLibraries": native_libraries,
            "runtimeArtifactStatus": "not-produced",
            "runtimeArtifactDiagnostic": "Level 6 currently exposes lifecycle/coordinator contracts, not a concrete game-session shared library.",
            "logs": [f"logs/{abi}-{stage_name}.log" for abi in abis
                     for stage_name in ("configure", "build")],
        }
        (stage / "gplatform-native-build-manifest.json").write_text(
            json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        if output_root.exists():
            output_root.rmdir()
        stage.replace(output_root)
        return report
    except Exception as exc:
        preserved_logs = None
        log_root = stage / "logs"
        if log_root.is_dir() and any(log_root.iterdir()):
            failure_parent = output_root.parent
            if failure_parent == source_root or source_root in failure_parent.parents:
                failure_parent = Path(tempfile.gettempdir())
            preserved_logs = Path(tempfile.mkdtemp(
                prefix=f"{output_root.name}.failed-logs-", dir=failure_parent))
            shutil.copytree(log_root, preserved_logs / "logs")
        shutil.rmtree(stage, ignore_errors=True)
        if preserved_logs is not None:
            raise NativeBuildError(f"{exc} Configure/build logs were preserved at {preserved_logs / 'logs'}.") from exc
        raise


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="Build GPlatform Android renderer/audio targets per ABI using the locked NDK/CMake toolchain.")
    parser.add_argument("--source-root", type=Path, default=Path(__file__).resolve().parents[7])
    parser.add_argument("--output", required=True, type=Path, help="Empty native-artifacts directory inside the Android export workspace.")
    parser.add_argument("--abi", action="append", dest="abis", choices=sorted(SUPPORTED_ABIS),
                        help="Target ABI; repeat for a multi-ABI build. Defaults to arm64-v8a and x86_64.")
    parser.add_argument("--variant", choices=("debug", "profile", "release"), default="debug")
    parser.add_argument("--min-sdk", type=int, default=load_lock()["sdk"]["minSdk"])
    parser.add_argument("--miniaudio-include", type=Path,
                        default=Path(os.environ["GPLATFORM_MINIAUDIO_INCLUDE_DIR"]) if os.environ.get("GPLATFORM_MINIAUDIO_INCLUDE_DIR") else None)
    parser.add_argument("--timeout", type=int, default=1800)
    args = parser.parse_args(argv)
    try:
        require(sys.version_info >= (3, 10), "Python 3.10 or newer is required.")
        require(args.miniaudio_include is not None,
                "Provide --miniaudio-include or GPLATFORM_MINIAUDIO_INCLUDE_DIR.")
        report = build(args.source_root, args.output, abis=args.abis or ["arm64-v8a", "x86_64"],
                       variant=args.variant, min_sdk=args.min_sdk,
                       miniaudio_include=args.miniaudio_include, timeout=args.timeout)
        print(json.dumps(report, indent=2, ensure_ascii=False))
        return 0
    except (NativeBuildError, ToolchainError, OSError, ValueError) as exc:
        print(json.dumps({"schema": SCHEMA, "status": "failed", "error": str(exc)}, ensure_ascii=False), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
