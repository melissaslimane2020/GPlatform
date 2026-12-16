#!/usr/bin/env python3
"""Fail-closed native Engine build, test, install, and external-consumer verification."""
from __future__ import annotations

import argparse
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from typing import Any

REQUIRED = ("unit", "integration", "concurrency", "stress", "failure_recovery", "security")


def classify_test(name: str) -> set[str]:
    value = name.lower()
    found: set[str] = set()
    for category in REQUIRED:
        if category == "failure_recovery":
            if re.search(r"(?:^|[_-])(?:failure[_-])?recovery(?:$|[_-])", value):
                found.add(category)
        elif re.search(r"(?:^|[_-])" + re.escape(category) + r"(?:$|[_-])", value):
            found.add(category)
    return found


def evaluate_gate(stages: dict[str, bool], inventory: list[str], clean_source: bool) -> tuple[bool, list[str]]:
    missing = sorted(set(REQUIRED) - set().union(*(classify_test(n) for n in inventory))) if inventory else list(REQUIRED)
    reasons: list[str] = []
    if not clean_source:
        reasons.append("source tree is dirty or its Git revision could not be established")
    for stage, succeeded in stages.items():
        if not succeeded:
            reasons.append(f"{stage} failed or was not completed")
    if not inventory:
        reasons.append("CTest inventory is empty or unavailable")
    if missing:
        reasons.append("missing required test categories: " + ", ".join(missing))
    return not reasons, reasons


def bounded_output(value: str, limit: int = 16000) -> str:
    """Keep both the first and last diagnostics instead of hiding the root error."""
    if len(value) <= limit:
        return value
    half = limit // 2
    omitted = len(value) - (half * 2)
    return value[:half] + f"\\n... <{omitted} characters omitted> ...\\n" + value[-half:]


def run_command(command: list[str], cwd: Path | None = None, *,
                preserve_stdout: bool = False) -> dict[str, Any]:
    started = time.monotonic()
    try:
        result = subprocess.run(command, cwd=str(cwd) if cwd else None, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False)
        return {"command": command, "exit_code": result.returncode,
                "duration_seconds": round(time.monotonic() - started, 6),
                "stdout": result.stdout if preserve_stdout else bounded_output(result.stdout),
                "stderr": bounded_output(result.stderr)}
    except OSError as exc:
        return {"command": command, "exit_code": None,
                "duration_seconds": round(time.monotonic() - started, 6),
                "stdout": "", "stderr": str(exc)}


def parse_ctest_inventory(output: str) -> list[str]:
    """Parse the complete CTest JSON document; callers must not truncate it."""
    try:
        data = json.loads(output)
    except json.JSONDecodeError:
        return []
    tests = data.get("tests", []) if isinstance(data, dict) else []
    return [item.get("name", "") for item in tests
            if isinstance(item, dict) and item.get("name")]


def git_metadata(source: Path) -> tuple[str | None, bool]:
    revision = run_command(["git", "-C", str(source), "rev-parse", "HEAD"])
    status = run_command(["git", "-C", str(source), "status", "--porcelain", "--untracked-files=all"])
    if revision["exit_code"] != 0 or status["exit_code"] != 0:
        return None, False
    sha = revision["stdout"].strip()
    return sha or None, bool(sha) and not status["stdout"].strip()


def atomic_json(path: Path, payload: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temporary = tempfile.mkstemp(prefix=path.name + ".", suffix=".tmp", dir=str(path.parent))
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as stream:
            json.dump(payload, stream, indent=2, sort_keys=True)
            stream.write("\n")
        os.replace(temporary, path)
    except Exception:
        try:
            os.unlink(temporary)
        except OSError:
            pass
        raise


def succeeded(result: dict[str, Any]) -> bool:
    return result.get("exit_code") == 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--build", type=Path)
    parser.add_argument("--config", default="Release")
    parser.add_argument("--jobs", type=int, default=max(1, min(4, os.cpu_count() or 2)))
    parser.add_argument("--repeat", type=int, default=1, help="repeat the full CTest suite until first failure")
    parser.add_argument("--sanitizer", choices=("none", "address", "address-undefined", "thread"), default="none")
    parser.add_argument("--fuzz", action="store_true", help="enable and execute the Clang libFuzzer smoke target")
    parser.add_argument("--report", type=Path)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.repeat < 1:
        parser.error("--repeat must be at least 1")
    if args.jobs < 1:
        parser.error("--jobs must be at least 1")
    if args.fuzz and args.sanitizer != "none":
        parser.error("--fuzz manages its own ASan/UBSan instrumentation; do not combine --fuzz with --sanitizer")

    if args.self_test:
        suite = unittest.defaultTestLoader.loadTestsFromTestCase(VerificationPolicyTests)
        return 0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1

    source = args.source.resolve()
    build = (args.build or source.parent.parent / (source.parent.name + "-engine-build-verification")).resolve()
    report_path = (args.report or build / "engine-verification-report.json").resolve()
    repo_probe = run_command(["git", "-C", str(source), "rev-parse", "--show-toplevel"])
    repo_root = Path(repo_probe["stdout"].strip()).resolve() if succeeded(repo_probe) else None
    if repo_root and (build == repo_root or repo_root in build.parents):
        parser.error("--build must be outside the Git repository")
    if repo_root and (report_path == repo_root or repo_root in report_path.parents):
        parser.error("--report must be outside the Git repository")
    install_prefix = build / "package-install"
    consumer_source = source / "tests" / "Packaging" / "ConsumerSmoke"
    consumer_build = build / "installed-consumer-build"

    revision, clean = git_metadata(source)
    build.mkdir(parents=True, exist_ok=True)
    shutil.rmtree(install_prefix, ignore_errors=True)
    shutil.rmtree(consumer_build, ignore_errors=True)
    cmake_version = run_command(["cmake", "--version"])
    ctest_version = run_command(["ctest", "--version"])
    configure_args = [
        "cmake", "-S", str(source), "-B", str(build),
        "-DENGINE_BUILD_TESTS=ON", "-DENGINE_BUILD_EXAMPLES=ON",
        "-DENGINE_BUILD_FUZZERS=" + ("ON" if args.fuzz else "OFF"),
        "-DCMAKE_BUILD_TYPE=" + args.config,
        "-DENGINE_ENABLE_ASAN=" + ("ON" if args.sanitizer == "address" else "OFF"),
        "-DENGINE_ENABLE_UBSAN=" + ("ON" if args.sanitizer == "address-undefined" else "OFF"),
        "-DENGINE_ENABLE_TSAN=" + ("ON" if args.sanitizer == "thread" else "OFF"),
    ]
    configure = run_command(configure_args)
    # CTest registration is generated at configure time. Inventory it before
    # compiling so a compiler failure does not erase visibility into tests that
    # are already declared by the project.
    inventory_result = run_command(["ctest", "--test-dir", str(build), "-C", args.config,
                                    "--show-only=json-v1"], preserve_stdout=True) if succeeded(configure) else {
        "exit_code": None, "command": [], "stdout": "", "stderr": "skipped: configure failed"}
    inventory: list[str] = parse_ctest_inventory(inventory_result["stdout"]) if succeeded(inventory_result) else []
    build_result = run_command(["cmake", "--build", str(build), "--config", args.config,
                                "--parallel", str(args.jobs)]) if succeeded(configure) else {
        "exit_code": None, "command": [], "stdout": "", "stderr": "skipped: configure failed"}

    ctest_args = ["ctest", "--test-dir", str(build), "-C", args.config,
                  "--output-on-failure", "--no-tests=error", "--parallel", "1"]
    if args.repeat > 1:
        ctest_args += ["--repeat", "until-fail:" + str(args.repeat)]
    ctest_result = run_command(ctest_args) if succeeded(build_result) and succeeded(inventory_result) else {
        "exit_code": None, "command": ctest_args, "stdout": "", "stderr": "skipped: build failed or test inventory unavailable"}

    install_result = run_command(["cmake", "--install", str(build), "--config", args.config,
                                  "--prefix", str(install_prefix)]) if succeeded(ctest_result) else {
        "exit_code": None, "command": [], "stdout": "", "stderr": "skipped: CTest failed"}
    consumer_configure = run_command([
        "cmake", "-S", str(consumer_source), "-B", str(consumer_build),
        "-DCMAKE_PREFIX_PATH=" + str(install_prefix),
        "-DCMAKE_BUILD_TYPE=" + args.config,
    ]) if succeeded(install_result) else {
        "exit_code": None, "command": [], "stdout": "", "stderr": "skipped: install failed"}
    consumer_build_result = run_command([
        "cmake", "--build", str(consumer_build), "--config", args.config,
        "--parallel", str(args.jobs),
    ]) if succeeded(consumer_configure) else {
        "exit_code": None, "command": [], "stdout": "", "stderr": "skipped: consumer configure failed"}
    consumer_test_result = run_command([
        "ctest", "--test-dir", str(consumer_build), "-C", args.config,
        "--output-on-failure", "--no-tests=error",
    ]) if succeeded(consumer_build_result) else {
        "exit_code": None, "command": [], "stdout": "", "stderr": "skipped: consumer build failed"}

    stages = {
        "CMake configure": succeeded(configure),
        "Engine build": succeeded(build_result),
        "Engine CTest suite": succeeded(ctest_result),
        "Engine install/package export": succeeded(install_result),
        "external consumer configure": succeeded(consumer_configure),
        "external consumer build": succeeded(consumer_build_result),
        "external consumer runtime test": succeeded(consumer_test_result),
    }
    passed, reasons = evaluate_gate(stages, inventory, clean)
    payload: dict[str, Any] = {
        "schema": "gplatform.engine-production-verification.v1",
        "verification_status": "PASS" if passed else "FAIL",
        "certification_scope": "single native host: build, full registered CTest, install/export, external consumer build and runtime smoke",
        "local_verification_passed": passed,
        "source": {"revision": revision, "tracked_and_untracked_worktree_clean": clean,
                   "path": str(source)},
        "environment": {"os": platform.platform(), "architecture": platform.machine(),
                        "python": sys.version, "cmake": cmake_version["stdout"].strip(),
                        "ctest": ctest_version["stdout"].strip(), "configuration": args.config,
                        "jobs": args.jobs, "sanitizer": args.sanitizer, "fuzzing_enabled": args.fuzz},
        "required_categories": list(REQUIRED),
        "test_inventory": inventory,
        "category_coverage": {category: sorted(name for name in inventory if category in classify_test(name))
                              for category in REQUIRED},
        "stages": {"configure": configure, "build": build_result, "test_inventory": inventory_result,
                   "ctest": ctest_result, "install": install_result,
                   "consumer_configure": consumer_configure, "consumer_build": consumer_build_result,
                   "consumer_ctest": consumer_test_result},
        "artifacts": {"install_prefix": str(install_prefix), "consumer_build": str(consumer_build)},
        "platform_scope": {"host_os": platform.system(), "host_architecture": platform.machine(),
                           "native_host_only": True,
                           "cross_platform_qualification": "not established; run this gate natively on each target"},
        "abi_scope": {"source_api_range_tests": "included in Engine CTest",
                      "plugin_abi_dynamic_library_tests": "included in Engine CTest",
                      "installed_consumer_link_and_run": succeeded(consumer_test_result),
                      "binary_abi_across_compilers_or_standard_libraries": "not established by this single-host run"},
        "failure_reasons": reasons,
        "created_unix_seconds": int(time.time()),
    }
    atomic_json(report_path, payload)
    print(json.dumps({"verification_status": payload["verification_status"],
                      "report": str(report_path), "revision": revision,
                      "test_count": len(inventory), "stages": {k: v for k, v in stages.items()},
                      "failure_reasons": reasons}, indent=2))
    return 0 if passed else 1


class VerificationPolicyTests(unittest.TestCase):
    def test_required_categories_are_recognized(self) -> None:
        names = ["engine_unit", "engine_integration", "engine_concurrency",
                 "engine_stress", "engine_failure_recovery", "engine_security"]
        for name, category in zip(names, REQUIRED):
            self.assertIn(category, classify_test(name))

    def test_missing_category_fails_closed(self) -> None:
        passed, reasons = evaluate_gate({"build": True}, ["engine_unit", "engine_integration"], True)
        self.assertFalse(passed)
        self.assertTrue(any("missing required" in reason for reason in reasons))

    def test_any_failed_stage_fails_closed(self) -> None:
        names = ["engine_" + category for category in REQUIRED]
        passed, _ = evaluate_gate({"build": True, "package": False}, names, True)
        self.assertFalse(passed)

    def test_dirty_source_fails_closed(self) -> None:
        names = ["engine_" + category for category in REQUIRED]
        passed, reasons = evaluate_gate({"build": True}, names, False)
        self.assertFalse(passed)
        self.assertTrue(any("dirty" in reason for reason in reasons))

    def test_complete_gate_passes(self) -> None:
        names = ["engine_" + category for category in REQUIRED]
        stages = {name: True for name in ("configure", "build", "ctest", "install", "consumer")}
        passed, reasons = evaluate_gate(stages, names, True)
        self.assertTrue(passed)
        self.assertEqual(reasons, [])

    def test_ctest_inventory_parser_handles_large_json(self) -> None:
        payload = {"tests": [{"name": "engine_unit"}, {"name": "engine_failure_recovery"}],
                   "padding": "x" * 40000}
        names = parse_ctest_inventory(json.dumps(payload))
        self.assertEqual(names, ["engine_unit", "engine_failure_recovery"])

    def test_bounded_output_keeps_head_and_tail(self) -> None:
        value = "ROOT-CAUSE" + ("x" * 30000) + "FINAL-DIAGNOSTIC"
        result = bounded_output(value)
        self.assertIn("ROOT-CAUSE", result)
        self.assertIn("FINAL-DIAGNOSTIC", result)
        self.assertLess(len(result), len(value))


if __name__ == "__main__":
    raise SystemExit(main())
