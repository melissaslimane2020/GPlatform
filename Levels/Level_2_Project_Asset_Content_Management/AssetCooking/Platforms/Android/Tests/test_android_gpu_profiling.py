#!/usr/bin/env python3
"""Deterministic contract tests for the host-side AGI session manager."""
from __future__ import annotations

import importlib.util
import json
import tempfile
import unittest
from pathlib import Path
from unittest import mock

MODULE = Path(__file__).resolve().parents[1] / "Exporter" / "python" / "gplatform_android_gpu_profiling.py"
SPEC = importlib.util.spec_from_file_location("gplatform_android_gpu_profiling", MODULE)
agi = importlib.util.module_from_spec(SPEC)
assert SPEC and SPEC.loader
import sys
sys.path.insert(0, str(MODULE.parent))
sys.modules[SPEC.name] = agi
SPEC.loader.exec_module(agi)


class Result:
    def __init__(self, stdout="", returncode=0):
        self.stdout = stdout
        self.returncode = returncode


class ProfilingContracts(unittest.TestCase):
    def test_resolver_reports_missing_without_assuming_cli(self):
        with mock.patch.object(agi.shutil, "which", return_value=None):
            result = agi.resolve_agi(None)
        self.assertEqual(result["status"], "ToolMissing")
        self.assertIsNone(result["version"])

    def test_resolver_hashes_explicit_executable_and_keeps_version_unknown(self):
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "agi"
            executable.write_bytes(b"AGI test executable")
            executable.chmod(0o755)
            result = agi.resolve_agi(executable)
        self.assertEqual(result["status"], "Available")
        self.assertEqual(result["versionStatus"], "VersionUnknown")
        self.assertEqual(len(result["sha256"]), 64)

    def test_resolver_rejects_untrusted_version_text(self):
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "agi"
            executable.write_bytes(b"agi")
            executable.chmod(0o755)
            with self.assertRaises(agi.ProfilingError):
                agi.resolve_agi(executable, "version\nmalicious")

    def test_atomic_session_round_trip(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "session.json"
            value = {"schema": agi.SCHEMA, "sessionId": "test", "status": "prepared"}
            agi.atomic_json(path, value)
            self.assertEqual(agi.load_session(path), value)
            self.assertEqual(list(Path(directory).iterdir()), [path])

    def test_load_rejects_wrong_schema(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "session.json"
            path.write_text(json.dumps({"schema": "wrong"}), encoding="utf-8")
            with self.assertRaises(agi.ProfilingError):
                agi.load_session(path)

    def test_complete_hashes_trace_and_binds_frame_identity(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            session_path = root / "session.json"
            trace_path = root / "capture.agi"
            trace_path.write_bytes(b"trace payload")
            agi.atomic_json(session_path, {
                "schema": agi.SCHEMA, "sessionId": "s1", "status": "ready",
                "driverValidation": {"status": "passed"}, "captureReady": True,
                "capture": {}, "artifacts": {},
            })
            result = agi.complete_session(session_path, trace_path, 42)
            self.assertEqual(result["status"], "trace-ready")
            self.assertEqual(result["capture"]["frameIndex"], 42)
            self.assertEqual(result["artifacts"]["trace"]["sha256"], agi.sha256_file(trace_path))
            self.assertEqual(agi.load_session(session_path)["status"], "trace-ready")
            with self.assertRaises(agi.ProfilingError) as error:
                agi.complete_session(session_path, trace_path, 43)
            self.assertEqual(error.exception.code, "InvalidSessionState")


    def test_complete_requires_recorded_driver_validation(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            session_path = root / "session.json"
            trace_path = root / "trace"
            trace_path.write_bytes(b"x")
            agi.atomic_json(session_path, {
                "schema": agi.SCHEMA, "sessionId": "s1", "capture": {}, "artifacts": {},
                "driverValidation": {"status": "not-performed"}, "captureReady": False,
            })
            with self.assertRaises(agi.ProfilingError) as error:
                agi.complete_session(session_path, trace_path)
        self.assertEqual(error.exception.code, "DriverValidationRequired")

    def test_record_driver_validation_requires_notes_and_updates_readiness(self):
        with tempfile.TemporaryDirectory() as directory:
            session_path = Path(directory) / "session.json"
            agi.atomic_json(session_path, {
                "schema": agi.SCHEMA, "sessionId": "s1", "status": "prepared",
                "driverValidation": {"status": "not-performed"}, "captureReady": False,
            })
            with self.assertRaises(agi.ProfilingError):
                agi.record_driver_validation(session_path, "passed", "")
            result = agi.record_driver_validation(session_path, "passed", "AGI device validation passed on reference device.")
        self.assertEqual(result["status"], "ready")
        self.assertTrue(result["captureReady"])
        self.assertEqual(result["driverValidation"]["method"], "operator-attested-in-AGI")


    def test_open_agi_reverifies_executable_hash_without_persisting_host_path(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            executable = root / "agi"
            executable.write_bytes(b"AGI binary fixture")
            executable.chmod(0o755)
            session_path = root / "session.json"
            tool = agi.resolve_agi(executable)
            agi.atomic_json(session_path, {
                "schema": agi.SCHEMA, "sessionId": "s1", "tool": {
                    "sha256": tool["sha256"], "executableName": executable.name,
                },
            })
            with mock.patch.object(agi.subprocess, "Popen", return_value=type("Process", (), {"pid": 123})()) as launch:
                result = agi.open_agi(session_path, executable)
            self.assertEqual(result["agiLaunch"]["pid"], 123)
            self.assertEqual(launch.call_args.args[0], [str(executable.resolve())])
            self.assertNotIn("path", result["tool"])

    def test_open_agi_rejects_changed_executable(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            executable = root / "agi"
            executable.write_bytes(b"original")
            executable.chmod(0o755)
            session_path = root / "session.json"
            agi.atomic_json(session_path, {
                "schema": agi.SCHEMA, "sessionId": "s1", "tool": {
                    "sha256": "0" * 64, "executableName": executable.name,
                },
            })
            with self.assertRaises(agi.ProfilingError) as error:
                agi.open_agi(session_path, executable)
        self.assertEqual(error.exception.code, "AgExecutableChanged")

    def test_complete_rejects_empty_trace(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            session_path = root / "session.json"
            trace_path = root / "empty.trace"
            trace_path.touch()
            agi.atomic_json(session_path, {
                "schema": agi.SCHEMA, "sessionId": "s1", "status": "ready",
                "driverValidation": {"status": "passed"}, "captureReady": True, "capture": {}, "artifacts": {},
            })
            with self.assertRaises(agi.ProfilingError):
                agi.complete_session(session_path, trace_path)

    def test_complete_rejects_negative_frame(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            session_path = root / "session.json"
            trace_path = root / "trace"
            trace_path.write_bytes(b"x")
            agi.atomic_json(session_path, {
                "schema": agi.SCHEMA, "sessionId": "s1", "status": "ready", "driverValidation": {"status": "passed"},
                "captureReady": True, "capture": {}, "artifacts": {},
            })
            with self.assertRaises(agi.ProfilingError):
                agi.complete_session(session_path, trace_path, -1)

    def test_restore_only_changes_settings_still_owned_by_session(self):
        adb = Path("adb")
        values = {"enable_gpu_debug_layers": "1", "gpu_debug_app": "other.package"}
        def read(_adb, _serial, key):
            return values.get(key)
        def write(_adb, _serial, key, value):
            if value is None:
                values.pop(key, None)
            else:
                values[key] = value
        session = {"deviceSettings": {
            "enable_gpu_debug_layers": {"previous": None, "written": "1"},
            "gpu_debug_app": {"previous": "old.package", "written": "our.package"},
        }}
        with mock.patch.object(agi, "_read_setting", side_effect=read), mock.patch.object(agi, "_write_setting", side_effect=write):
            result = agi.restore_owned_settings(adb, "serial", session)
        self.assertIsNone(values.get("enable_gpu_debug_layers"))
        self.assertEqual(values["gpu_debug_app"], "other.package")
        self.assertEqual(result["enable_gpu_debug_layers"], "restored")
        self.assertIn("changed-after-session", result["gpu_debug_app"])
        self.assertEqual(session["cleanup"]["status"], "partial-conflict")

    def test_preflight_requires_one_explicit_online_device(self):
        with mock.patch.object(agi, "_toolchain_adb", return_value=(Path("adb"), {})), \
             mock.patch.object(agi, "list_devices", return_value=[
                 {"serial": "one", "state": "device"}, {"serial": "two", "state": "device"}]):
            with self.assertRaises(agi.ProfilingError) as error:
                agi.preflight(None, "missing", "com.example.game", Path("agi"))
        self.assertEqual(error.exception.code, "DeviceNotFound")

    def test_preflight_rejects_unauthorized_device(self):
        with mock.patch.object(agi, "_toolchain_adb", return_value=(Path("adb"), {})), \
             mock.patch.object(agi, "list_devices", return_value=[{"serial": "one", "state": "unauthorized"}]):
            with self.assertRaises(agi.ProfilingError) as error:
                agi.preflight(None, "one", "com.example.game", Path("agi"))
        self.assertEqual(error.exception.code, "DeviceUnauthorized")

    def test_preflight_requires_android_11(self):
        with mock.patch.object(agi, "_toolchain_adb", return_value=(Path("adb"), {})), \
             mock.patch.object(agi, "list_devices", return_value=[{"serial": "one", "state": "device"}]), \
             mock.patch.object(agi, "device_details", return_value={"apiLevel": 29}):
            with self.assertRaises(agi.ProfilingError) as error:
                agi.preflight(None, "one", "com.example.game", Path("agi"))
        self.assertEqual(error.exception.code, "DeviceApiUnsupported")


    def test_preflight_rejects_non_debuggable_profile_build(self):
        with mock.patch.object(agi, "_toolchain_adb", return_value=(Path("adb"), {})), \
             mock.patch.object(agi, "list_devices", return_value=[{"serial": "one", "state": "device"}]), \
             mock.patch.object(agi, "device_details", return_value={"apiLevel": 35}), \
             mock.patch.object(agi, "_adb", side_effect=[Result("package:/data/app/base.apk"), Result("run-as: package not debuggable", 1)]):
            with self.assertRaises(agi.ProfilingError) as error:
                agi.preflight(None, "one", "com.example.game", Path("agi"))
        self.assertEqual(error.exception.code, "ProfileBuildNotDebuggable")

    def test_preflight_does_not_claim_driver_validation(self):
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "agi"
            executable.write_bytes(b"agi")
            executable.chmod(0o755)
            with mock.patch.object(agi, "_toolchain_adb", return_value=(Path("adb"), {"detectedVersion": "35"})), \
                 mock.patch.object(agi, "list_devices", return_value=[{"serial": "one", "state": "device"}]), \
                 mock.patch.object(agi, "device_details", return_value={"apiLevel": 35, "model": "test"}), \
                 mock.patch.object(agi, "_adb", side_effect=[Result("package:/data/app/base.apk"), Result("uid=10234(u0_a234)"), *[Result("") for _ in range(6)], Result("GLES: Qualcomm, Adreno test, OpenGL ES 3.2")]):
                result = agi.preflight(None, "one", "com.example.game", executable)
        self.assertEqual(result["driverValidation"]["status"], "not-performed")
        self.assertFalse(result["captureReady"])

    def test_profile_build_report_binds_variant_revision_package_and_artifact_hash(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            apk = root / "profile.apk"
            apk.write_bytes(b"verified profile apk")
            digest = agi.sha256_file(apk)
            report_path = root / "build-report.json"
            report = {
                "schema": "gplatform.android-build-report.v1", "status": "verified",
                "buildId": "a" * 24, "exportId": "export-123",
                "sourceRevision": "b" * 40, "variant": "profile", "artifactKind": "apk",
                "artifact": {
                    "kind": "apk", "path": str(apk), "sha256": digest,
                    "sizeBytes": apk.stat().st_size,
                    "manifestPolicy": {"applicationId": "com.example.game", "debuggable": True,
                        "minSdk": 29, "targetSdk": 36},
                },
            }
            report_path.write_text(json.dumps(report), encoding="utf-8")
            result = agi._load_profile_build_report(report_path, "com.example.game")
            self.assertEqual(result["buildId"], "a" * 24)
            self.assertEqual(result["sourceRevision"], "b" * 40)
            self.assertEqual(result["artifactSha256"], digest)
            self.assertEqual(result["buildReportSha256"], agi.sha256_file(report_path))
            report["variant"] = "debug"
            report_path.write_text(json.dumps(report), encoding="utf-8")
            with self.assertRaises(agi.ProfilingError) as error:
                agi._load_profile_build_report(report_path, "com.example.game")
            self.assertEqual(error.exception.code, "ProfileBuildRequired")

    def test_profile_build_report_rejects_tampered_apk(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            apk = root / "profile.apk"
            apk.write_bytes(b"original")
            report_path = root / "build-report.json"
            report = {
                "schema": "gplatform.android-build-report.v1", "status": "verified",
                "buildId": "a" * 24, "exportId": "export-123",
                "sourceRevision": "b" * 40, "variant": "profile", "artifactKind": "apk",
                "artifact": {
                    "kind": "apk", "path": str(apk), "sha256": agi.sha256_file(apk),
                    "sizeBytes": apk.stat().st_size,
                    "manifestPolicy": {"applicationId": "com.example.game", "debuggable": True,
                        "minSdk": 29, "targetSdk": 36},
                },
            }
            apk.write_bytes(b"tampered")
            report_path.write_text(json.dumps(report), encoding="utf-8")
            with self.assertRaises(agi.ProfilingError) as error:
                agi._load_profile_build_report(report_path, "com.example.game")
        self.assertEqual(error.exception.code, "ProfileArtifactIntegrityMismatch")

    def test_deployment_report_binds_profile_build_runtime_ready_and_device(self):
        with tempfile.TemporaryDirectory() as directory:
            report_path = Path(directory) / "deployment.json"
            serial = "usb:serial-123"
            build = {"buildId": "a" * 24, "exportId": "export-1",
                     "artifactSha256": "c" * 64}
            report = {
                "schemaVersion": 1, "status": "runtime-ready",
                "deploymentSessionId": "deployment-1",
                "buildId": build["buildId"], "exportId": build["exportId"],
                "device": {"serialRef": agi.hashlib.sha256(serial.encode()).hexdigest()[:16]},
                "stages": {name: True for name in (
                    "deviceAuthorized", "previousProcessStopped", "artifactValidated", "installSucceeded",
                    "installVerified", "launchRequested", "processObserved",
                    "surfaceFramePresented", "runtimeReady", "smokeTestPassed")},
                "artifact": {
                    "variant": "profile", "sha256": build["artifactSha256"],
                    "metadata": {"packageId": "com.example.game"},
                    "buildProvenance": {
                        "buildId": build["buildId"], "exportId": build["exportId"],
                        "variant": "profile", "artifactSha256": build["artifactSha256"],
                    },
                },
            }
            report_path.write_text(json.dumps(report), encoding="utf-8")
            result = agi._load_deployment_report(report_path, serial, "com.example.game", build)
            self.assertEqual(result["deploymentSessionId"], "deployment-1")
            self.assertTrue(result["runtimeReady"])
            with self.assertRaises(agi.ProfilingError) as error:
                agi._load_deployment_report(report_path, "different-serial", "com.example.game", build)
            self.assertEqual(error.exception.code, "DeploymentDeviceMismatch")

    def test_deployment_report_rejects_process_started_without_runtime_ready(self):
        with tempfile.TemporaryDirectory() as directory:
            report_path = Path(directory) / "deployment.json"
            report_path.write_text(json.dumps({"schemaVersion": 1,
                "status": "process_started_runtime_unverified"}), encoding="utf-8")
            with self.assertRaises(agi.ProfilingError) as error:
                agi._load_deployment_report(report_path, "serial", "com.example.game", {})
        self.assertEqual(error.exception.code, "RuntimeNotReady")

    def test_begin_rejects_release_variant(self):
        with self.assertRaises(agi.ProfilingError) as error:
            agi.begin_session(
                project_dir=None, serial="one", package="com.example.game", agi_path=None,
                output=Path("unused"), build_report=Path("unused"), deployment_report=Path("unused"),
                backend="Vulkan", scenario_id="scene", variant="release")
        self.assertEqual(error.exception.code, "ProfileVariantRequired")

    def test_begin_rejects_unknown_backend(self):
        with self.assertRaises(agi.ProfilingError) as error:
            agi.begin_session(
                project_dir=None, serial="one", package="com.example.game", agi_path=None,
                output=Path("unused"), build_report=Path("unused"), deployment_report=Path("unused"),
                backend="DirectX", scenario_id="scene", variant="profile")
        self.assertEqual(error.exception.code, "UnsupportedGraphicsBackend")


    def test_complete_rejects_trace_outside_workspace(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            workspace = root / "workspace"
            workspace.mkdir()
            session_path = workspace / "session.json"
            trace_path = root / "external.trace"
            trace_path.write_bytes(b"trace")
            agi.atomic_json(session_path, {
                "schema": agi.SCHEMA, "sessionId": "s1", "status": "ready", "driverValidation": {"status": "passed"},
                "captureReady": True, "capture": {}, "artifacts": {},
            })
            with self.assertRaises(agi.ProfilingError) as error:
                agi.complete_session(session_path, trace_path)
        self.assertEqual(error.exception.code, "TraceOutsideWorkspace")

    def test_cleanup_rejects_a_different_device_before_touching_adb(self):
        with tempfile.TemporaryDirectory() as directory:
            session_path = Path(directory) / "session.json"
            agi.atomic_json(session_path, {
                "schema": agi.SCHEMA, "sessionId": "s1",
                "application": {"packageName": "com.example.game"},
                "device": {"serialRef": "expected-device"},
                "deviceSettings": {},
            })
            with mock.patch.object(agi, "_toolchain_adb") as resolver:
                with self.assertRaises(agi.ProfilingError) as error:
                    agi.cleanup_session(None, "different-device", session_path)
            resolver.assert_not_called()
        self.assertEqual(error.exception.code, "DeviceSerialMismatch")


if __name__ == "__main__":
    unittest.main(verbosity=2)
