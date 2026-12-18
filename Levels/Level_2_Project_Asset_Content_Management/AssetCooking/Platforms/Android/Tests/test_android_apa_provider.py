#!/usr/bin/env python3
"""Deterministic tests for the independent Android Performance Analyzer provider."""
from __future__ import annotations

import importlib.util
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
PYTHON = ROOT / "Exporter" / "python"
sys.path.insert(0, str(PYTHON))
MODULE = PYTHON / "gplatform_android_apa_provider.py"
SPEC = importlib.util.spec_from_file_location("gplatform_android_apa_provider", MODULE)
apa = importlib.util.module_from_spec(SPEC)
assert SPEC and SPEC.loader
sys.modules[SPEC.name] = apa
SPEC.loader.exec_module(apa)


def metrics(*, p95=16.0, fps=60.0, thermal=38.0, memory=240000, build_id="a" * 24):
    return {
        "schema": apa.METRICS_SCHEMA,
        "sampleCount": 120,
        "environment": {
            "deviceModel": "Example Vendor Example Device",
            "apiLevel": "35",
            "gpu": "example-gpu",
            "driver": "1.2.3",
            "buildId": build_id,
            "scenarioId": "main-menu",
            "graphicsApi": "Vulkan",
            "resolution": "1920x1080",
        },
        "metrics": {
            "frameTimeP50Ms": 15.8,
            "frameTimeP95Ms": p95,
            "fpsP50": fps,
            "memoryPssKb": memory,
            "thermalMaxC": thermal,
            "batteryTempC": 34.0,
        },
    }


class ApaProviderContracts(unittest.TestCase):
    def test_resolver_hashes_explicit_provider_without_assuming_cli_version(self):
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "Android Performance Analyzer.exe"
            executable.write_bytes(b"APA executable fixture")
            result = apa.resolve_apa(executable)
        self.assertEqual(result["providerId"], "android-performance-analyzer")
        self.assertEqual(result["status"], "available")
        self.assertEqual(result["versionStatus"], "not-reported-by-undocumented-cli")
        self.assertEqual(len(result["sha256"]), 64)

    def test_resolver_rejects_missing_provider(self):
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaises(apa.ApaError) as error:
                apa.resolve_apa(Path(directory) / "missing.exe")
        self.assertEqual(error.exception.code, "ApaMissing")

    def test_profile_build_verification_binds_apk_hash_size_and_package(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            apk = root / "profile.apk"
            apk.write_bytes(b"verified profile apk")
            report_path = root / "build-report.json"
            report = {
                "schema": "gplatform.android-build-report.v1", "status": "verified",
                "variant": "profile", "artifactKind": "apk",
                "buildId": "a" * 24, "exportId": "export-1", "sourceRevision": "b" * 40,
                "artifact": {"kind": "apk", "path": str(apk), "sha256": apa.sha256_file(apk),
                    "sizeBytes": apk.stat().st_size,
                    "manifestPolicy": {"applicationId": "com.example.game.profile",
                        "debuggable": False, "profileable": True, "minSdk": 26, "targetSdk": 35}},
            }
            report_path.write_text(json.dumps(report), encoding="utf-8")
            result = apa._verified_profile_build(report_path, "com.example.game.profile")
            self.assertEqual(result["artifactSha256"], apa.sha256_file(apk))
            apk.write_bytes(b"tampered")
            with self.assertRaises(apa.ApaError) as error:
                apa._verified_profile_build(report_path, "com.example.game.profile")
        self.assertEqual(error.exception.code, "ProfileArtifactChanged")

    def test_deployment_verification_requires_all_runtime_ready_stages_and_matching_build(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            report_path = root / "deployment.json"
            build = {"buildId": "a" * 24, "exportId": "export-1", "artifactSha256": "c" * 64}
            stages = {name: True for name in (
                "deviceAuthorized", "previousProcessStopped", "artifactValidated",
                "installSucceeded", "installVerified", "launchRequested", "processObserved",
                "surfaceFramePresented", "runtimeReady", "smokeTestPassed")}
            report = {
                "schemaVersion": 1, "status": "runtime-ready",
                "device": {"serialRef": __import__("hashlib").sha256(b"serial").hexdigest()[:16]},
                "stages": stages, "buildId": build["buildId"], "exportId": build["exportId"],
                "deploymentSessionId": "deployment-1",
                "artifact": {"sha256": build["artifactSha256"], "variant": "profile",
                    "buildProvenance": {"buildId": build["buildId"], "exportId": build["exportId"],
                        "variant": "profile", "artifactSha256": build["artifactSha256"]}},
            }
            report_path.write_text(json.dumps(report), encoding="utf-8")
            result = apa._verified_deployment(report_path, "serial", build)
            self.assertTrue(result["runtimeReady"])
            report["stages"]["runtimeReady"] = False
            report_path.write_text(json.dumps(report), encoding="utf-8")
            with self.assertRaises(apa.ApaError) as error:
                apa._verified_deployment(report_path, "serial", build)
        self.assertEqual(error.exception.code, "DeploymentStagesIncomplete")

    def test_metrics_require_at_least_thirty_samples_and_complete_environment(self):
        value = metrics()
        value["sampleCount"] = 29
        with self.assertRaises(apa.ApaError) as error:
            apa.validate_metrics(value)
        self.assertEqual(error.exception.code, "MetricsSamplesInsufficient")
        value = metrics()
        del value["environment"]["gpu"]
        with self.assertRaises(apa.ApaError) as error:
            apa.validate_metrics(value)
        self.assertEqual(error.exception.code, "MetricsEnvironmentMissing")

    def test_comparison_reports_frame_memory_and_thermal_regression(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            baseline, candidate = root / "baseline.json", root / "candidate.json"
            baseline.write_text(json.dumps(metrics()), encoding="utf-8")
            candidate.write_text(json.dumps(metrics(p95=18.0, fps=52.0, thermal=42.0, memory=280000, build_id="b" * 24)), encoding="utf-8")
            report = apa.compare_metrics(baseline, candidate)
        self.assertEqual(report["status"], "regression")
        self.assertEqual(len(report["reasons"]), 4)

    def test_comparison_rejects_different_device_or_workload(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            baseline, candidate = root / "baseline.json", root / "candidate.json"
            baseline.write_text(json.dumps(metrics()), encoding="utf-8")
            other = metrics()
            other["environment"]["gpu"] = "different-gpu"
            candidate.write_text(json.dumps(other), encoding="utf-8")
            with self.assertRaises(apa.ApaError) as error:
                apa.compare_metrics(baseline, candidate)
        self.assertEqual(error.exception.code, "EnvironmentMismatch")

    def test_comparison_reports_clean_metrics_without_claiming_visual_validation(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            baseline, candidate = root / "baseline.json", root / "candidate.json"
            baseline.write_text(json.dumps(metrics()), encoding="utf-8")
            candidate.write_text(json.dumps(metrics(p95=15.5, fps=61.0, thermal=38.5, memory=245000, build_id="b" * 24)), encoding="utf-8")
            report = apa.compare_metrics(baseline, candidate)
        self.assertEqual(report["status"], "incomplete-coverage")
        self.assertTrue(any("visual correctness" in item for item in report["limitations"]))

    def test_profile_session_binds_trace_metrics_and_before_after_device_snapshots(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            apk = root / "profile.apk"
            apk.write_bytes(b"verified profile apk")
            apa_executable = root / "apa.exe"
            apa_executable.write_bytes(b"APA provider")
            apa_executable.chmod(0o755)
            build_report = root / "build.json"
            deployment_report = root / "deployment.json"
            build_id, export_id, serial = "a" * 24, "export-1", "serial"
            build = {
                "schema": "gplatform.android-build-report.v1", "status": "verified",
                "variant": "profile", "artifactKind": "apk", "buildId": build_id,
                "exportId": export_id, "sourceRevision": "b" * 40,
                "artifact": {"kind": "apk", "path": str(apk), "sha256": apa.sha256_file(apk),
                    "sizeBytes": apk.stat().st_size,
                    "manifestPolicy": {"applicationId": "com.example.game.profile",
                        "debuggable": False, "profileable": True, "minSdk": 26, "targetSdk": 35}},
            }
            stages = {name: True for name in (
                "deviceAuthorized", "previousProcessStopped", "artifactValidated",
                "installSucceeded", "installVerified", "launchRequested", "processObserved",
                "surfaceFramePresented", "runtimeReady", "smokeTestPassed")}
            deployment = {
                "schemaVersion": 1, "status": "runtime-ready",
                "device": {"serialRef": __import__("hashlib").sha256(serial.encode()).hexdigest()[:16]},
                "stages": stages, "buildId": build_id, "exportId": export_id,
                "deploymentSessionId": "deployment-1",
                "artifact": {"sha256": build["artifact"]["sha256"], "variant": "profile",
                    "buildProvenance": {"buildId": build_id, "exportId": export_id,
                        "variant": "profile", "artifactSha256": build["artifact"]["sha256"]}},
            }
            build_report.write_text(json.dumps(build), encoding="utf-8")
            deployment_report.write_text(json.dumps(deployment), encoding="utf-8")
            readiness = {
                "provider": {"provider": "Android Performance Analyzer",
                    "providerId": "android-performance-analyzer", "status": "available",
                    "executableName": apa_executable.name, "sha256": apa.sha256_file(apa_executable),
                    "sizeBytes": apa_executable.stat().st_size, "version": None,
                    "versionStatus": "not-reported-by-undocumented-cli",
                    "host": {"os": "Windows", "architecture": "AMD64"}},
                "device": {"manufacturer": "Example Vendor", "model": "Example Device",
                    "apiLevel": 35, "hardware": "example-hardware", "abis": ["arm64-v8a"],
                    "gpu": {"ro.hardware.vulkan": "example-gpu", "ro.gfx.driver.0": "1.2.3"},
                    "serialRef": __import__("hashlib").sha256(serial.encode()).hexdigest()[:16]},
                "application": {"packageName": "com.example.game.profile", "installed": True},
            }
            workspace = root / "session-workspace"
            with mock.patch.object(apa, "preflight", return_value=readiness), \
                 mock.patch.object(apa, "_toolchain_adb", return_value=(Path("adb"), {})), \
                 mock.patch.object(apa, "_device_snapshot", return_value={"artifacts": {}}):
                session = apa.begin_session(project_dir=None, serial=serial,
                    package="com.example.game.profile", apa_path=apa_executable,
                    build_report=build_report, deployment_report=deployment_report,
                    output=workspace, scenario_id="main-menu", graphics_api="Vulkan",
                    resolution="1920x1080")
                trace = workspace / "capture.pftrace"
                trace.write_bytes(b"perfetto trace fixture")
                metrics_path = workspace / "metrics.json"
                metric_data = metrics(build_id=build_id)
                metric_data["environment"].update({
                    "deviceModel": "Example Vendor Example Device", "apiLevel": "35",
                    "gpu": "example-gpu", "driver": "1.2.3",
                    "scenarioId": "main-menu", "graphicsApi": "Vulkan",
                    "resolution": "1920x1080"})
                metrics_path.write_text(json.dumps(metric_data), encoding="utf-8")
                completed = apa.complete_session(session_path=workspace / session["sessionFile"],
                    serial=serial, trace_path=trace, metrics_path=metrics_path)
            self.assertEqual(session["status"], "prepared")
            self.assertEqual(completed["status"], "trace-ready")
            self.assertEqual(completed["capture"]["sha256"], apa.sha256_file(trace))
            self.assertEqual(completed["metrics"]["sha256"], apa.sha256_file(metrics_path))
            self.assertIsNotNone(completed["snapshots"]["after"])

    def _write_completed_metrics_session(self, workspace, label, build_id, serial_ref="1234567890abcdef"):
        workspace.mkdir(parents=True)
        metrics_path = workspace / "metrics.json"
        value = metrics(build_id=build_id)
        metrics_path.write_text(json.dumps(value), encoding="utf-8")
        trace_path = workspace / "capture.pftrace"
        trace_path.write_bytes((label + " trace fixture").encode("utf-8"))
        session = {
            "schema": apa.SCHEMA, "sessionId": label, "status": "trace-ready",
            "provider": {"providerId": "android-performance-analyzer"},
            "build": {"buildId": build_id},
            "device": {"serialRef": serial_ref, "manufacturer": "Example Vendor",
                "model": "Example Device", "apiLevel": 35, "hardware": "example-gpu",
                "gpu": {"ro.hardware.vulkan": "example-gpu", "ro.gfx.driver.0": "1.2.3"}},
            "scenario": {"id": "main-menu", "graphicsApi": "Vulkan", "resolution": "1920x1080"},
            "capture": {"path": trace_path.name, "sha256": apa.sha256_file(trace_path),
                "sizeBytes": trace_path.stat().st_size},
            "metrics": {"path": metrics_path.name, "sha256": apa.sha256_file(metrics_path)},
        }
        session_path = workspace / ("apa-session-" + label + ".json")
        apa.atomic_json(session_path, session)
        return metrics_path, session_path

    def test_apa_comparison_requires_completed_trace_backed_same_device_sessions(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            baseline, _ = self._write_completed_metrics_session(root / "baseline",
                "baseline", "a" * 24)
            candidate, _ = self._write_completed_metrics_session(root / "candidate",
                "candidate", "b" * 24)
            result = apa.compare_metrics(baseline, candidate, require_session_provenance=True)
        self.assertEqual(result["sessionProvenance"]["status"], "verified")
        self.assertEqual(result["sessionProvenance"]["baseline"]["buildId"], "a" * 24)
        self.assertEqual(result["sessionProvenance"]["candidate"]["buildId"], "b" * 24)

    def test_apa_comparison_rejects_metrics_or_trace_changed_after_session_completion(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            baseline, _ = self._write_completed_metrics_session(root / "baseline",
                "baseline", "a" * 24)
            candidate, _ = self._write_completed_metrics_session(root / "candidate",
                "candidate", "b" * 24)
            candidate.write_text(candidate.read_text(encoding="utf-8") + " ", encoding="utf-8")
            with self.assertRaises(apa.ApaError) as error:
                apa.compare_metrics(baseline, candidate, require_session_provenance=True)
        self.assertEqual(error.exception.code, "SessionMetricsHashMismatch")

    def test_apa_comparison_rejects_perfetto_trace_changed_after_session_completion(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            baseline, _ = self._write_completed_metrics_session(root / "baseline",
                "baseline", "a" * 24)
            candidate, session_path = self._write_completed_metrics_session(root / "candidate",
                "candidate", "b" * 24)
            (root / "candidate" / "capture.pftrace").write_bytes(b"tampered trace")
            with self.assertRaises(apa.ApaError) as error:
                apa.compare_metrics(baseline, candidate, require_session_provenance=True)
        self.assertEqual(error.exception.code, "SessionTraceHashMismatch")

    def test_apa_comparison_rejects_different_physical_device_serials(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            baseline, _ = self._write_completed_metrics_session(root / "baseline",
                "baseline", "a" * 24, "aaaaaaaaaaaaaaaa")
            candidate, _ = self._write_completed_metrics_session(root / "candidate",
                "candidate", "b" * 24, "bbbbbbbbbbbbbbbb")
            with self.assertRaises(apa.ApaError) as error:
                apa.compare_metrics(baseline, candidate, require_session_provenance=True)
        self.assertEqual(error.exception.code, "SessionDeviceMismatch")

    def test_optional_gpu_and_power_coverage_can_flag_power_regression(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            baseline, candidate = root / "baseline.json", root / "candidate.json"
            before, after = metrics(build_id="a" * 24), metrics(build_id="b" * 24)
            before["metrics"]["gpuFrameTimeP95Ms"] = 8.0
            before["metrics"]["batteryPowerMw"] = 1200.0
            after["metrics"]["gpuFrameTimeP95Ms"] = 8.2
            after["metrics"]["batteryPowerMw"] = 1400.0
            baseline.write_text(json.dumps(before), encoding="utf-8")
            candidate.write_text(json.dumps(after), encoding="utf-8")
            report = apa.compare_metrics(baseline, candidate)
        self.assertEqual(report["status"], "regression")
        self.assertIn("battery power regressed beyond threshold", report["reasons"])

    def test_optional_metrics_missing_from_one_run_make_comparison_incomplete(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            baseline, candidate = root / "baseline.json", root / "candidate.json"
            before, after = metrics(build_id="a" * 24), metrics(build_id="b" * 24)
            before["metrics"]["gpuBusyPercent"] = 55.0
            baseline.write_text(json.dumps(before), encoding="utf-8")
            candidate.write_text(json.dumps(after), encoding="utf-8")
            report = apa.compare_metrics(baseline, candidate)
        self.assertEqual(report["status"], "incomplete-coverage")
        self.assertIn("gpuBusyPercent", report["optionalMetricsNotComparable"])

    def test_apa_launch_uses_no_undocumented_command_line_arguments(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            executable = root / "apa.exe"
            executable.write_bytes(b"APA")
            executable.chmod(0o755)
            session = {
                "schema": apa.SCHEMA, "status": "prepared",
                "provider": {"executableSha256": apa.sha256_file(executable)},
            }
            session_path = root / "session.json"
            apa.atomic_json(session_path, session)
            process = type("Process", (), {"pid": 321})()
            with mock.patch.object(apa.subprocess, "Popen", return_value=process) as launch:
                result = apa.launch_apa(session_path, executable)
            self.assertEqual(launch.call_args.args[0], [str(executable.resolve())])
            self.assertEqual(result["providerLaunch"]["arguments"], [])
            self.assertEqual(result["providerLaunch"]["interface"], "standalone-gui")

    def test_apa_launch_rejects_binary_changed_after_session_preparation(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            executable = root / "apa.exe"
            executable.write_bytes(b"APA original")
            session_path = root / "session.json"
            apa.atomic_json(session_path, {
                "schema": apa.SCHEMA, "status": "prepared",
                "provider": {"executableSha256": "0" * 64},
            })
            with self.assertRaises(apa.ApaError) as error:
                apa.launch_apa(session_path, executable)
        self.assertEqual(error.exception.code, "ApaExecutableChanged")

    def test_trace_completion_rejects_wrong_device_and_trace_outside_session(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            session_path = root / "session.json"
            trace = root / "trace.pftrace"
            trace.write_bytes(b"trace")
            apa.atomic_json(session_path, {
                "schema": apa.SCHEMA, "status": "prepared",
                "device": {"serialRef": "0" * 16},
            })
            with self.assertRaises(apa.ApaError) as error:
                apa.complete_session(session_path, "device-serial", trace)
        self.assertEqual(error.exception.code, "SessionDeviceMismatch")

    def test_atomic_json_replaces_file_without_leaving_temporary_files(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "report.json"
            apa.atomic_json(path, {"schema": apa.SCHEMA, "status": "prepared"})
            self.assertEqual(json.loads(path.read_text(encoding="utf-8"))["status"], "prepared")
            self.assertEqual([item.name for item in Path(directory).iterdir()], ["report.json"])


if __name__ == "__main__":
    unittest.main()
