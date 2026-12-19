#!/usr/bin/env python3
"""Tests for the Android readiness report and its manual GitHub Actions contract."""
from __future__ import annotations

import importlib.util
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[6]
REPORT_SCRIPT = Path(__file__).with_name("android_platform_readiness.py")
SPEC = importlib.util.spec_from_file_location("android_platform_readiness", REPORT_SCRIPT)
REPORT = importlib.util.module_from_spec(SPEC)
assert SPEC and SPEC.loader
SPEC.loader.exec_module(REPORT)


class AndroidReadinessReportTests(unittest.TestCase):
    def test_sdk_action_outcomes_are_recorded_in_json_and_markdown(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / "report"
            miniaudio = Path(temporary) / "miniaudio"
            miniaudio.mkdir()
            (miniaudio / "miniaudio.h").write_bytes(b"pinned dependency fixture")
            argv = [
                "android_platform_readiness.py",
                "--repo-root", str(ROOT),
                "--output-dir", str(output),
                "--sdk-setup-status", "failure",
                "--sdk-packages-status", "skipped",
                "--tests-status", "NOT RUN",
                "--native-build-status", "NOT RUN",
                "--miniaudio-include", str(miniaudio),
                "--android-build-status", "BLOCKED",
                "--device-smoke-status", "BLOCKED",
            ]
            with mock.patch.object(sys, "argv", argv), mock.patch.dict(
                "os.environ", {"GITHUB_SHA": "a" * 40, "GITHUB_RUN_ID": "123"}, clear=False
            ):
                self.assertEqual(REPORT.main(), 0)

            payload = json.loads((output / "android-platform-readiness.json").read_text(encoding="utf-8"))
            records = {(item["area"], item["name"]): item["status"] for item in payload["records"]}
            self.assertEqual(records[("SDK bootstrap", "Android SDK command-line tools setup")], "FAIL")
            self.assertEqual(records[("SDK bootstrap", "Locked Android SDK package installation")], "NOT RUN")
            self.assertEqual(records[("Native dependencies", "miniaudio.h")], "PASS")
            self.assertEqual(records[("Packaging", "Generated Android APK build")], "BLOCKED")
            self.assertEqual(records[("Device validation", "Android emulator install/launch/runtime smoke test")], "BLOCKED")
            self.assertEqual(payload["summary"]["FAIL"], 1)
            self.assertIn("Android SDK command-line tools setup", (output / "android-platform-readiness.md").read_text(encoding="utf-8"))

    def test_action_outcome_mapping_is_explicit(self):
        self.assertEqual(REPORT.action_status("success"), "PASS")
        self.assertEqual(REPORT.action_status("failure"), "FAIL")
        self.assertEqual(REPORT.action_status("skipped"), "NOT RUN")
        self.assertEqual(REPORT.action_status("cancelled"), "NOT RUN")

    def test_workflow_uses_current_sdk_setup_and_uploads_non_hidden_reports(self):
        workflow = (ROOT / ".github/workflows/android-platform-readiness.yml").read_text(encoding="utf-8")
        self.assertIn("uses: android-actions/setup-android@v4", workflow)
        self.assertIn("packages: platform-tools", workflow)
        self.assertIn("gplatform-android-readiness", workflow)
        self.assertIn("--sdk-setup-status", workflow)
        self.assertIn("--sdk-packages-status", workflow)
        self.assertIn("install --triplet x64-linux --x-manifest-root=", workflow)
        self.assertIn('HEADER="$INSTALL_ROOT/x64-linux/include/miniaudio.h"', workflow)
        self.assertNotIn('HEADER="$INSTALL_ROOT/installed/x64-linux/include/miniaudio.h"', workflow)
        self.assertIn("steps.android-sdk.outcome == 'success' && 'PASS'", workflow)
        self.assertIn("steps.sdk-packages.outcome == 'success' && 'PASS'", workflow)
        self.assertNotIn("--classic", workflow)
        self.assertIn('echo "status=NOT REQUESTED" >> "$GITHUB_OUTPUT"', workflow)
        self.assertIn('if [ -n "$ANDROID_PROJECT_DIR_INPUT" ]; then', workflow)
        self.assertIn("Enforce workflow execution gates", workflow)
        self.assertNotIn("Enforce readiness gates", workflow)
        self.assertIn("./gradlew --no-daemon --stacktrace assembleDebug", workflow)
        self.assertIn("GPLATFORM_ANDROID_RUNTIME_READY", workflow)
        self.assertIn("GPLATFORM_ANDROID_SURFACE_FRAME_PRESENTED", workflow)
        self.assertIn('require_pass ANDROID_BUILD_STATUS "$ANDROID_BUILD_STATUS"', workflow)
        self.assertIn('require_pass DEVICE_SMOKE_STATUS "$DEVICE_SMOKE_STATUS"', workflow)
        self.assertIn("if-no-files-found: warn", workflow)
        self.assertNotIn(".gplatform-android-readiness", workflow)
        self.assertIn("'on':\n  workflow_dispatch:", workflow)
        self.assertNotRegex(workflow, r"(?m)^  (push|pull_request|workflow_run):")
        self.assertIn(chr(36) + "{ARGS[@]}", workflow)


if __name__ == "__main__":
    unittest.main(verbosity=2)
