#!/usr/bin/env python3
"""Tests for Android Studio Profiler evidence-session handling."""
from __future__ import annotations

import hashlib
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

MODULE_DIR = Path(__file__).resolve().parents[1] / "Exporter" / "python"
sys.path.insert(0, str(MODULE_DIR))
import gplatform_android_studio_profiler as profiler


class AndroidStudioProfilerSessionTests(unittest.TestCase):
    def make_build_report(self, root: Path, *, variant: str = "profile",
                          debuggable: bool = False, profileable: bool = True) -> Path:
        apk = root / "game.apk"
        apk.write_bytes(b"verified-profile-apk")
        application_id = "com.example.game.debug" if variant == "debug" else "com.example.game.profile"
        artifact_hash = hashlib.sha256(apk.read_bytes()).hexdigest()
        symbol_manifest = {
            "schema": "gplatform.android-native-symbol-manifest.v1",
            "variant": variant, "sourceRevision": "b" * 40,
            "exportId": "export-profiler-test", "artifactSha256": artifact_hash,
            "integrity": "sha256-and-elf-build-id-matched",
            "abiInventory": ["arm64-v8a"],
            "nativeArtifacts": [{"abi": "arm64-v8a", "buildId": "d" * 32}]
        }
        symbol_path = root / "native-symbol-manifest.json"
        symbol_path.write_text(json.dumps(symbol_manifest), encoding="utf-8")
        symbol_hash = hashlib.sha256(symbol_path.read_bytes()).hexdigest()
        report = {
            "schema": "gplatform.android-build-report.v1",
            "status": "verified",
            "variant": variant,
            "artifactKind": "apk",
            "buildId": "build-" + "a" * 24,
            "exportId": "export-profiler-test",
            "sourceRevision": "b" * 40,
            "artifact": {
                "kind": "apk", "path": str(apk), "sha256": artifact_hash,
                "manifestPolicy": {
                    "applicationId": application_id,
                    "debuggable": debuggable, "profileable": profileable
                },
                "signature": {"certificateSha256": "c" * 64}
            }
        }
        report["nativeSymbols"] = {
            "status": "symbols-from-staged-unstripped-libraries",
            "symbolManifest": {
                "status": "build-id-and-dwarf-verified",
                "manifestPath": str(symbol_path),
                "manifestSha256": symbol_hash,
                "artifactSha256": artifact_hash,
                "nativeArtifactCount": 1,
                "abiInventory": ["arm64-v8a"]
            }
        }
        path = root / "android-build-report.json"
        path.write_text(json.dumps(report), encoding="utf-8")
        return path

    @staticmethod
    def prepared_session_fixture() -> dict:
        return {
            "schema": profiler.SCHEMA, "status": "prepared",
            "build": {
                "variant": "profile", "buildId": "build-fixture", "exportId": "export-fixture",
                "sourceRevision": "b" * 40, "applicationId": "com.example.game.profile",
                "apk": {"fileName": "game.apk", "sha256": "a" * 64, "sizeBytes": 128},
                "manifestPolicy": {"debuggable": False, "profileable": True},
                "nativeSymbols": {"manifestSha256": "c" * 64, "nativeArtifactCount": 1,
                                  "abiInventory": ["arm64-v8a"]}
            },
            "device": {"serialSha256": "d" * 64, "state": "device", "manufacturer": "Example",
                       "model": "Reference Device", "apiLevel": 35, "abis": ["arm64-v8a"]},
            "scenario": {"id": "steady-gameplay", "warmupSeconds": 20, "captureSeconds": 120,
                         "repeatCount": 3, "measurementFocus": ["CPU", "memory"],
                         "steps": ["Repeat the same gameplay sequence."],
                         "repeatability": "operator-guided",
                         "instructions": ["Repeat the same gameplay sequence."]},
            "capabilities": {
                "cpu": {"status": "not-verified"}, "memory": {"status": "not-verified"},
                "systemTrace": {"status": "not-verified"},
                "powerRails": {"status": "not-verified", "attribution": "unknown",
                               "appExclusivePowerClaim": False}
            },
            "privacy": {"automaticUpload": False, "heapDumpExport": "not-included",
                        "externalTraceSharingRequiresConsent": True, "sensitiveDevicePathsStored": False},
            "artifacts": {"trace": None, "metrics": None}
        }

    def test_prepare_binds_verified_profile_build_device_and_scenario(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            build_report = self.make_build_report(root)
            output = root / "profiler-session.json"
            device = {
                "serial": "device-123", "state": "device", "transport": "usb",
                "manufacturer": "Example", "model": "Reference Device",
                "androidRelease": "15", "apiLevel": 35,
                "abis": ["arm64-v8a"], "hardware": "reference"
            }
            with mock.patch.object(profiler.adb, "_toolchain_adb", return_value=(Path("adb"), {})), \
                 mock.patch.object(profiler.adb, "device_details", return_value=device), \
                 mock.patch.object(profiler.adb, "_adb", return_value=subprocess.CompletedProcess(
                     ["adb"], 0, "package:/data/app/example/base.apk\n", "")):
                result = profiler.prepare_session(
                    project_dir=root, build_report=build_report, serial="device-123",
                    package="com.example.game.profile", scenario_id="steady-gameplay", output=output)
            self.assertEqual(result["status"], "prepared")
            session = json.loads(output.read_text(encoding="utf-8"))
            self.assertEqual(session["build"]["buildId"], "build-" + "a" * 24)
            self.assertEqual(session["device"]["serialSha256"], hashlib.sha256(b"device-123").hexdigest())
            self.assertNotIn("serial", session["device"])
            self.assertFalse(session["capabilities"]["powerRails"]["appExclusivePowerClaim"])

    def test_scenario_id_must_resolve_to_versioned_repeatable_definition(self):
        scenario = profiler.load_scenario("steady-gameplay")
        self.assertEqual(scenario["captureSeconds"], 120)
        self.assertEqual(scenario["repeatCount"], 3)
        with self.assertRaisesRegex(profiler.ProfilerError, "Unknown scenario ID"):
            profiler.load_scenario("unregistered-scenario")

    def test_scenario_catalog_rejects_boolean_and_non_positive_timing_values(self):
        invalid = {
            "schema": "gplatform.android-studio-profiler-scenarios.v1",
            "scenarios": [{
                "id": "invalid", "warmupSeconds": True, "captureSeconds": 0,
                "repeatCount": 0, "measurementFocus": ["CPU"], "steps": ["Capture"]
            }]
        }
        with mock.patch.object(profiler, "read_json", return_value=invalid):
            with self.assertRaisesRegex(profiler.ProfilerError, "durations"):
                profiler.load_scenario("invalid")

    def test_session_schema_matches_privacy_safe_device_and_symbol_evidence(self):
        schema_path = (MODULE_DIR.parent / "schema" /
            "gplatform-android-studio-profiler-session.v1.schema.json")
        schema = json.loads(schema_path.read_text(encoding="utf-8"))
        build_required = schema["properties"]["build"]["required"]
        device_required = schema["properties"]["device"]["required"]
        scenario_required = schema["properties"]["scenario"]["required"]
        self.assertIn("nativeSymbols", build_required)
        self.assertIn("serialSha256", device_required)
        self.assertNotIn("serial", device_required)
        for field in ("warmupSeconds", "captureSeconds", "repeatCount", "measurementFocus", "steps"):
            self.assertIn(field, scenario_required)
        self.assertIs(schema["properties"]["build"]["properties"]["manifestPolicy"]
            ["properties"]["debuggable"]["const"], False)
        self.assertIs(schema["properties"]["build"]["properties"]["manifestPolicy"]
            ["properties"]["profileable"]["const"], True)
        self.assertIn("allOf", schema)
        imported_state = schema["allOf"][0]["then"]["properties"]["artifacts"]["properties"]["trace"]
        self.assertEqual(imported_state["type"], "object")
        prepared_state = schema["allOf"][0]["else"]["properties"]["artifacts"]["properties"]
        self.assertEqual(prepared_state["trace"]["type"], "null")
        self.assertEqual(prepared_state["metrics"]["type"], "null")

    def test_profile_build_must_be_non_debuggable_and_shell_profileable(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            report = self.make_build_report(root, debuggable=True, profileable=True)
            with self.assertRaisesRegex(profiler.ProfilerError, "non-debuggable"):
                profiler.verified_build(report, "com.example.game.profile")
            report = self.make_build_report(root, debuggable=False, profileable=False)
            with self.assertRaisesRegex(profiler.ProfilerError, "shell profileability"):
                profiler.verified_build(report, "com.example.game.profile")

    def test_debug_build_is_not_accepted_for_representative_profiler_capture(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            report = self.make_build_report(root, variant="debug", debuggable=True, profileable=False)
            with self.assertRaisesRegex(profiler.ProfilerError, "verified Profile APK"):
                profiler.verified_build(report, "com.example.game.debug")

    def test_complete_rejects_incomplete_or_privacy_unsafe_prepared_session(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            session_path = root / "session.json"
            invalid = self.prepared_session_fixture()
            invalid["device"]["serial"] = "raw-device-serial"
            profiler.atomic_json(session_path, invalid)
            trace = root / "capture.pftrace"
            trace.write_bytes(b"perfetto-trace-fixture")
            with self.assertRaisesRegex(profiler.ProfilerError, "raw serial"):
                profiler.complete_session(session_path=session_path, trace_path=trace, output=session_path)

    def test_complete_imports_trace_hash_and_keeps_power_scope_device_level(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            session_path = root / "session.json"
            profiler.atomic_json(session_path, self.prepared_session_fixture())
            trace = root / "capture.pftrace"
            trace.write_bytes(b"perfetto-trace-fixture")
            result = profiler.complete_session(
                session_path=session_path, trace_path=trace, output=session_path,
                odpm_status="available", odpm_scope="device")
            session = json.loads(session_path.read_text(encoding="utf-8"))
            self.assertEqual(result["status"], "trace-imported")
            self.assertEqual(session["artifacts"]["trace"]["sha256"],
                hashlib.sha256(trace.read_bytes()).hexdigest())
            self.assertEqual(session["capabilities"]["powerRails"]["attribution"], "device-level")
            self.assertFalse(session["capabilities"]["powerRails"]["appExclusivePowerClaim"])

    def test_heap_dumps_and_app_exclusive_power_claims_are_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            session_path = root / "session.json"
            profiler.atomic_json(session_path, {
                "schema": profiler.SCHEMA, "status": "prepared",
                "build": {}, "device": {}, "scenario": {},
                "capabilities": {"powerRails": {"status": "not-verified",
                    "attribution": "unknown", "appExclusivePowerClaim": False}},
                "artifacts": {"trace": None, "metrics": None}
            })
            heap = root / "memory.hprof"
            heap.write_bytes(b"not-a-trace")
            with self.assertRaisesRegex(profiler.ProfilerError, "heap dumps"):
                profiler.complete_session(session_path=session_path, trace_path=heap, output=session_path)
            trace = root / "capture.trace"
            trace.write_bytes(b"trace-fixture")
            with self.assertRaisesRegex(profiler.ProfilerError, "device-level"):
                profiler.complete_session(session_path=session_path, trace_path=trace,
                    output=session_path, odpm_status="available", odpm_scope="unknown")


if __name__ == "__main__":
    unittest.main(verbosity=2)
