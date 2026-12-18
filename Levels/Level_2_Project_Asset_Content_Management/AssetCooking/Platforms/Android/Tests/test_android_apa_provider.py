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
        self.assertEqual(report["status"], "no-regression-detected")
        self.assertTrue(any("visual correctness" in item for item in report["limitations"]))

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
