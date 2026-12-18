#!/usr/bin/env python3
"""Tests for dependency-free Android PNG visual baseline comparison."""
from __future__ import annotations

import importlib.util
import json
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MODULE = ROOT / "Exporter" / "python" / "compare_android_visual_baseline.py"
SPEC = importlib.util.spec_from_file_location("compare_android_visual_baseline", MODULE)
visual = importlib.util.module_from_spec(SPEC)
assert SPEC and SPEC.loader
sys.modules[SPEC.name] = visual
SPEC.loader.exec_module(visual)


def png(path: Path, width: int, height: int, rgba: bytes) -> None:
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff)
    rows = b"".join(b"\0" + rgba[y * width * 4:(y + 1) * width * 4] for y in range(height))
    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    path.write_bytes(visual.PNG_SIGNATURE + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def sidecar(path: Path, serial_ref="1234567890abcdef", scenario_id="main-menu", rotation=0) -> None:
    sidecar_path = Path(str(path) + ".capture.json")
    sidecar_path.write_text(json.dumps({
        "schema": "gplatform.android-screenshot.v1",
        "image": {"path": path.name, "sha256": visual.sha256_file(path),
                  "sizeBytes": path.stat().st_size, "width": 2, "height": 1},
        "device": {"manufacturer": "Example", "model": "Phone",
                   "androidRelease": "15", "apiLevel": 35,
                   "abis": ["arm64-v8a"], "hardware": "example"},
        "serialRef": serial_ref, "scenarioId": scenario_id,
        "display": {"rotation": rotation, "accelerometerRotation": "1",
                    "wmSize": "Physical size: 2x1", "wmDensity": "Physical density: 320"},
        "capturedAtUtc": "2026-12-18T00:00:00Z",
    }), encoding="utf-8")


class VisualBaselineTests(unittest.TestCase):
    def test_identical_png_passes_and_reports_hashes(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            a, b = root / "a.png", root / "b.png"
            pixels = bytes((255, 0, 0, 255, 0, 255, 0, 255))
            png(a, 2, 1, pixels)
            png(b, 2, 1, pixels)
            result = visual.compare(a, b)
        self.assertEqual(result["status"], "pass")
        self.assertEqual(result["changedPixelCount"], 0)
        self.assertEqual(result["baseline"]["sha256"], result["candidate"]["sha256"])

    def test_visual_regression_is_reported_when_changed_area_exceeds_budget(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            a, b = root / "a.png", root / "b.png"
            png(a, 2, 1, bytes((0, 0, 0, 255, 0, 0, 0, 255)))
            png(b, 2, 1, bytes((255, 255, 255, 255, 0, 0, 0, 255)))
            result = visual.compare(a, b, channel_threshold=8, max_changed_percent=0.0)
        self.assertEqual(result["status"], "visual-regression")
        self.assertEqual(result["changedPixelCount"], 1)
        self.assertEqual(result["changedPixelPercent"], 50.0)

    def test_production_comparison_requires_same_device_capture_sidecars(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            a, b = root / "a.png", root / "b.png"
            pixels = bytes((1, 2, 3, 255, 4, 5, 6, 255))
            png(a, 2, 1, pixels)
            png(b, 2, 1, pixels)
            sidecar(a)
            sidecar(b)
            result = visual.compare(a, b, require_capture_provenance=True)
        self.assertEqual(result["captureProvenance"]["status"], "verified")
        self.assertEqual(result["captureProvenance"]["device"]["model"], "Phone")

    def test_visual_comparison_rejects_baseline_from_another_device(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            a, b = root / "a.png", root / "b.png"
            pixels = bytes((1, 2, 3, 255, 4, 5, 6, 255))
            png(a, 2, 1, pixels)
            png(b, 2, 1, pixels)
            sidecar(a, "aaaaaaaaaaaaaaaa")
            sidecar(b, "bbbbbbbbbbbbbbbb")
            with self.assertRaises(visual.VisualCompareError):
                visual.compare(a, b, require_capture_provenance=True)

    def test_visual_comparison_rejects_different_workload_scenarios(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            a, b = root / "a.png", root / "b.png"
            pixels = bytes((1, 2, 3, 255, 4, 5, 6, 255))
            png(a, 2, 1, pixels)
            png(b, 2, 1, pixels)
            sidecar(a, scenario_id="main-menu")
            sidecar(b, scenario_id="gameplay")
            with self.assertRaises(visual.VisualCompareError):
                visual.compare(a, b, require_capture_provenance=True)

    def test_visual_comparison_rejects_different_display_rotation(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            a, b = root / "a.png", root / "b.png"
            pixels = bytes((1, 2, 3, 255, 4, 5, 6, 255))
            png(a, 2, 1, pixels)
            png(b, 2, 1, pixels)
            sidecar(a, rotation=0)
            sidecar(b, rotation=1)
            with self.assertRaises(visual.VisualCompareError):
                visual.compare(a, b, require_capture_provenance=True)

    def test_required_visual_provenance_rejects_missing_sidecars(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            a, b = root / "a.png", root / "b.png"
            pixels = bytes((1, 2, 3, 255, 4, 5, 6, 255))
            png(a, 2, 1, pixels)
            png(b, 2, 1, pixels)
            with self.assertRaises(visual.VisualCompareError):
                visual.compare(a, b, require_capture_provenance=True)

    def test_dimension_mismatch_is_a_hard_error(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            a, b = root / "a.png", root / "b.png"
            png(a, 1, 1, bytes((0, 0, 0, 255)))
            png(b, 2, 1, bytes((0, 0, 0, 255, 0, 0, 0, 255)))
            with self.assertRaises(visual.VisualCompareError):
                visual.compare(a, b)

    def test_crc_corruption_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "bad.png"
            png(path, 1, 1, bytes((0, 0, 0, 255)))
            data = bytearray(path.read_bytes())
            data[29] ^= 0x01
            path.write_bytes(data)
            with self.assertRaises(visual.VisualCompareError):
                visual.decode_png(path)

    def test_unsupported_interlaced_png_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "interlaced.png"
            png(path, 1, 1, bytes((0, 0, 0, 255)))
            data = bytearray(path.read_bytes())
            data[28] = 1
            import struct as _struct
            import zlib as _zlib
            ihdr = bytes(data[16:29])
            data[29:33] = _struct.pack(">I", _zlib.crc32(b"IHDR" + ihdr) & 0xffffffff)
            path.write_bytes(data)
            with self.assertRaises(visual.VisualCompareError):
                visual.decode_png(path)


if __name__ == "__main__":
    unittest.main()
