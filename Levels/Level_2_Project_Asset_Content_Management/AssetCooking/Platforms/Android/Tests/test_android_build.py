#!/usr/bin/env python3
"""Unit tests for Android artifact inspection primitives."""
from __future__ import annotations
import struct
import tempfile
import unittest
from pathlib import Path
from unittest import mock
import subprocess
import sys

MODULE_DIR = Path(__file__).resolve().parents[1] / "Exporter" / "python"
sys.path.insert(0, str(MODULE_DIR))
import gplatform_android_build as build


def elf64(load_alignment: int) -> bytes:
    header = bytearray(64)
    header[:4] = b"\x7fELF"
    header[4:7] = bytes((2, 1, 1))
    struct.pack_into("<Q", header, 32, 64)
    struct.pack_into("<HH", header, 54, 56, 1)
    program = struct.pack("<IIQQQQQQ", 1, 5, 0, 0, 0, 0, 0, load_alignment)
    return bytes(header) + program


class AndroidArtifactInspectionTests(unittest.TestCase):
    def test_elf64_reports_pt_load_alignment(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "libsample.so"
            path.write_bytes(elf64(16384))
            self.assertEqual(build._elf_load_alignment(path), [16384])

    def test_elf64_exposes_4k_load_alignment_for_rejection(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "libsample.so"
            path.write_bytes(elf64(4096))
            self.assertLess(build._elf_load_alignment(path)[0], 16384)

    def test_rejects_non_elf_native_library(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "libbroken.so"
            path.write_bytes(b"not an ELF file")
            with self.assertRaises(build.BuildError):
                build._elf_load_alignment(path)

    def test_rejects_truncated_program_header_table(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "libtruncated.so"
            path.write_bytes(elf64(16384)[:64])
            with self.assertRaises(build.BuildError):
                build._elf_load_alignment(path)

    def test_subprocess_is_invoked_without_shell(self):
        with tempfile.TemporaryDirectory() as temporary:
            completed = subprocess.CompletedProcess(["gradlew"], 0, "ok", "")
            with mock.patch.object(build.subprocess, "run", return_value=completed) as run:
                result = build._run(["./gradlew", ":app:assembleDebug"], cwd=Path(temporary),
                                    env={}, timeout=10)
            self.assertEqual(result.returncode, 0)
            self.assertIs(run.call_args.kwargs["shell"], False)

if __name__ == "__main__":
    unittest.main(verbosity=2)
