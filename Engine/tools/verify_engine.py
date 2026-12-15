#!/usr/bin/env python3
"""Fail-closed, host-local Engine verification runner. Python standard library only."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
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


def evaluate_gate(configure_ok: bool, build_ok: bool, tests_ok: bool,
                  inventory: list[str], clean_source: bool) -> tuple[bool, list[str]]:
    missing = sorted(set(REQUIRED) - set().union(*(classify_test(n) for n in inventory))) if inventory else list(REQUIRED)
    reasons: list[str] = []
    if not clean_source:
        reasons.append("source tree is dirty or its Git revision could not be established")
    if not configure_ok:
        reasons.append("CMake configure failed")
    if not build_ok:
        reasons.append("build failed")
    if not inventory:
        reasons.append("CTest inventory is empty or unavailable")
    if missing:
        reasons.append("missing required test categories: " + ", ".join(missing))
    if not tests_ok:
        reasons.append("one or more CTest cases failed")
    return not reasons, reasons


def run_command(command: list[str], cwd: Path | None = None) -> dict[str, Any]:
    started = time.monotonic()
    try:
        result = subprocess.run(command, cwd=str(cwd) if cwd else None,
                                text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, check=False)
        return {
            "command": command, "exit_code": result.returncode,
            "duration_seconds": round(time.monotonic() - started, 6),
            "stdout": result.stdout[-12000:], "stderr": result.stderr[-12000:],
        }
    except OSError as exc:
        return {"command": command, "exit_code": None,
                "duration_seconds": round(time.monotonic() - started, 6),
                "stdout": "", "stderr": str(exc)}


def git_metadata(source: Path) -> tuple[str | None, bool]:
    revision = run_command(["git", "-C", str(source), "rev-parse", "HEAD"])
    status = run_command(["git", "-C", str(source), "status", "--porcelain", "--untracked-files=no"])
    if revision["exit_code"] != 0 or status["exit_code"] != 0:
        return None, False
    sha = revision["stdout"].strip()
    return sha, bool(sha) and not status["stdout"].strip()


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


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--build", type=Path)
    parser.add_argument("--config", default="Release")
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--repeat", type=int, default=1, help="repeat the complete CTest suite until failure")
    parser.add_argument("--sanitizer", choices=("none", "address", "address-undefined", "thread"), default="none")
    parser.add_argument("--fuzz", action="store_true", help="build and run the Clang libFuzzer smoke target")
    parser.add_argument("--report", type=Path)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.repeat < 1:
        parser.error("--repeat must be at least 1")
    if args.fuzz and args.sanitizer != "none":
        parser.error("--fuzz manages its own ASan/UBSan instrumentation; do not combine --fuzz with --sanitizer")

    if args.self_test:
        suite = unittest.defaultTestLoader.loadTestsFromTestCase(VerificationPolicyTests)
        result = unittest.TextTestRunner(verbosity=2).run(suite)
        return 0 if result.wasSuccessful() else 1

    source = args.source.resolve()
    build = (args.build or source / "build-verification").resolve()
    report_path = (args.report or build / "engine-verification-report.json").resolve()
    build.mkdir(parents=True, exist_ok=True)
    revision, clean = git_metadata(source)
    cmake_version = run_command(["cmake", "--version"])
    configure = run_command([
        "cmake", "-S", str(source), "-B", str(build),
        "-DENGINE_BUILD_TESTS=ON", "-DENGINE_BUILD_EXAMPLES=ON",
        "-DCMAKE_BUILD_TYPE=" + args.config,
        "-DENGINE_ENABLE_ASAN=" + ("ON" if args.sanitizer in ("address", "address-undefined") else "OFF"),
        "-DENGINE_ENABLE_UBSAN=" + ("ON" if args.sanitizer == "address-undefined" else "OFF"),
        "-DENGINE_ENABLE_TSAN=" + ("ON" if args.sanitizer == "thread" else "OFF"),
        "-DENGINE_BUILD_FUZZERS=" + ("ON" if args.fuzz else "OFF"),
    ])
    build_result = {"exit_code": None, "command": [], "stdout": "", "stderr": "",
                    "duration_seconds": 0.0}
    inventory_result = {"exit_code": None, "stdout": "", "stderr": ""}
    test_result = {"exit_code": None, "stdout": "", "stderr": "", "duration_seconds": 0.0}
    inventory: list[str] = []

    if configure["exit_code"] == 0:
        build_result = run_command(["cmake", "--build", str(build),
                                    "--config", args.config, "--parallel", str(max(1, args.jobs))])
    if configure["exit_code"] == 0 and build_result["exit_code"] == 0:
        inventory_result = run_command(["ctest", "--test-dir", str(build),
                                         "-C", args.config, "--show-only=json-v1"])
        if inventory_result["exit_code"] == 0:
            try:
                data = json.loads(inventory_result["stdout"])
                inventory = [item.get("name", "") for item in data.get("tests", [])
                             if item.get("name")]
            except (json.JSONDecodeError, AttributeError, TypeError):
                inventory = []
        test_output_log = build / "ctest-repeat-output.log"
        test_result = run_command(["ctest", "--test-dir", str(build),
                                   "-C", args.config, "--output-on-failure",
                                   "--output-log", str(test_output_log),
                                   "--no-tests=error", "--parallel", "1"] +
                                   (["--repeat", "until-fail:" + str(args.repeat)] if args.repeat > 1 else []))

    passed, reasons = evaluate_gate(
        configure["exit_code"] == 0, build_result["exit_code"] == 0,
        test_result["exit_code"] == 0, inventory, clean)
    payload: dict[str, Any] = {
        "schema": "gplatform.engine-verification-report.v1",
        "verification_status": "PASS" if passed else "FAIL",
        "certification_scope": "single-host CMake build and registered CTest suite",
        "local_verification_passed": passed,
        "source": {"revision": revision, "tracked_worktree_clean": clean,
                   "path": str(source)},
        "environment": {"os": platform.platform(), "architecture": platform.machine(),
                        "python": sys.version, "cmake": cmake_version["stdout"].strip(),
                        "configuration": args.config, "jobs": max(1, args.jobs),
                        "sanitizer": args.sanitizer, "fuzzing_enabled": args.fuzz},
        "required_categories": list(REQUIRED),
        "test_inventory": inventory,
        "category_coverage": {category: sorted(name for name in inventory
                                               if category in classify_test(name))
                              for category in REQUIRED},
        "commands": {"configure": configure, "build": build_result,
                     "test_inventory": inventory_result, "ctest": test_result,\n                     "ctest_output_log": str(test_output_log) if configure["exit_code"] == 0 else None},
        "security_scope": {
            "security_category_present": bool(classify_test_names(inventory, "security")),
            "full_ctest_suite_passed": test_result["exit_code"] == 0,
            "static_analysis": "not performed by this runner",
            "dependency_audit": "not performed by this runner",
            "signed_provenance": "not generated",
        },
        "platform_scope": {"host_only": True,
                           "cross_platform_qualification": "not established"},
        "performance_scope": {
            "stress_category_present": bool(classify_test_names(inventory, "stress")),
            "full_ctest_suite_passed": test_result["exit_code"] == 0,
            "portable_performance_claim": False,
            "repeat_count": args.repeat,
            "note": "CTest repeats the complete suite until the first failure; preserve each stress CSV output and calculate median/range separately."
        },
        "failure_reasons": reasons,
        "created_unix_seconds": int(time.time()),
    }
    atomic_json(report_path, payload)
    print(json.dumps({"verification_status": payload["verification_status"],
                      "report": str(report_path), "revision": revision,
                      "test_count": len(inventory), "failure_reasons": reasons},
                     indent=2))
    return 0 if passed else 1


def classify_test_names(names: list[str], category: str) -> list[str]:
    return [name for name in names if category in classify_test(name)]


class VerificationPolicyTests(unittest.TestCase):
    def test_each_required_category_is_recognized(self) -> None:
        names = ["api_unit", "api_integration", "api_concurrency",
                 "api_stress", "api_failure_recovery", "api_security"]
        for name, category in zip(names, REQUIRED):
            self.assertIn(category, classify_test(name))

    def test_missing_category_fails_closed(self) -> None:
        passed, reasons = evaluate_gate(True, True, True,
                                        ["api_unit", "api_integration"], True)
        self.assertFalse(passed)
        self.assertTrue(any("missing required" in reason for reason in reasons))

    def test_dirty_source_fails_closed(self) -> None:
        names = ["api_" + category for category in REQUIRED]
        passed, reasons = evaluate_gate(True, True, True, names, False)
        self.assertFalse(passed)
        self.assertTrue(any("dirty" in reason for reason in reasons))

    def test_any_failed_stage_fails_closed(self) -> None:
        names = ["api_" + category for category in REQUIRED]
        for flags in ((False, True, True), (True, False, True), (True, True, False)):
            passed, _ = evaluate_gate(*flags, names, True)
            self.assertFalse(passed)

    def test_complete_host_gate_passes(self) -> None:
        names = ["api_" + category for category in REQUIRED]
        passed, reasons = evaluate_gate(True, True, True, names, True)
        self.assertTrue(passed)
        self.assertEqual(reasons, [])


if __name__ == "__main__":
    raise SystemExit(main())
