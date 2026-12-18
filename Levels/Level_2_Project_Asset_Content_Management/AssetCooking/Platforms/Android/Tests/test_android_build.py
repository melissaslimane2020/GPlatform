#!/usr/bin/env python3
"""Unit tests for Android artifact inspection primitives."""
from __future__ import annotations
import struct
import tempfile
import zipfile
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

    def test_rejects_pt_load_offset_address_congruence_mismatch(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "libmisaligned.so"
            data = bytearray(elf64(16384))
            struct.pack_into("<Q", data, 64 + 16, 4096)
            path.write_bytes(data)
            with self.assertRaises(build.BuildError):
                build._elf_load_alignment(path)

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

    def test_native_library_inventory_is_required_per_abi(self):
        manifest = {"nativeLibraries": {
            "arm64-v8a": [{"name": "libgplatform_runtime.so",
                           "path": "arm64-v8a/libgplatform_runtime.so"}]}}
        self.assertEqual(build._required_native_names(manifest, "arm64-v8a"),
                         ["libgplatform_runtime.so"])
        with self.assertRaises(build.BuildError):
            build._required_native_names(manifest, "x86_64")

    def test_apk_manifest_policy_checks_package_and_exact_permissions(self):
        with tempfile.TemporaryDirectory() as temporary:
            apk = Path(temporary) / "game.apk"
            apk.write_bytes(b"apk")
            output = ("package: name='com.example.game' versionCode='1'\n"
                      "uses-permission: name='android.permission.INTERNET'\n")
            completed = subprocess.CompletedProcess(["aapt2"], 0, output, "")
            with mock.patch.object(build, "_run", return_value=completed):
                report = build._verify_apk_manifest_policy(
                    apk, Path("aapt2"), expected_package="com.example.game",
                    expected_permissions=["android.permission.INTERNET"],
                    cwd=Path(temporary), env={}, timeout=10)
            self.assertEqual(report["leastPrivilegePolicy"], "exact-match")
            with mock.patch.object(build, "_run", return_value=completed):
                with self.assertRaises(build.BuildError):
                    build._verify_apk_manifest_policy(
                        apk, Path("aapt2"), expected_package="com.example.game",
                        expected_permissions=[], cwd=Path(temporary), env={}, timeout=10)

    def test_aab_signature_verification_requires_strict_jarsigner_success(self):
        with tempfile.TemporaryDirectory() as temporary:
            bundle = Path(temporary) / "game.aab"
            bundle.write_bytes(b"bundle")
            verified = subprocess.CompletedProcess(["jarsigner"], 0, "jar verified.", "")
            certificate = subprocess.CompletedProcess(["keytool"], 0,
                "SHA256: " + ":".join(["AB"] * 32), "")
            with mock.patch.object(build, "_run", side_effect=[verified, certificate]) as run:
                report = build._verify_bundle_signature(bundle, Path("jarsigner"), Path("keytool"),
                    cwd=Path(temporary), env={}, timeout=10)
            self.assertTrue(report["verified"])
            self.assertEqual(report["certificateSha256"], "ab" * 32)
            self.assertIn("-verify", run.call_args_list[0].args[0])

    def test_aab_signature_verification_rejects_unsigned_bundle(self):
        with tempfile.TemporaryDirectory() as temporary:
            bundle = Path(temporary) / "unsigned.aab"
            bundle.write_bytes(b"bundle")
            completed = subprocess.CompletedProcess(["jarsigner"], 1, "jar is unsigned.", "")
            with mock.patch.object(build, "_run", return_value=completed):
                with self.assertRaises(build.BuildError):
                    build._verify_bundle_signature(bundle, Path("jarsigner"), Path("keytool"),
                        cwd=Path(temporary), env={}, timeout=10)

    def test_every_native_archive_entry_is_checked_for_16k_alignment(self):
        with tempfile.TemporaryDirectory() as temporary:
            archive_path = Path(temporary) / "native.zip"
            with zipfile.ZipFile(archive_path, "w") as archive:
                archive.writestr("base/lib/arm64-v8a/libgame.so", elf64(16384))
                archive.writestr("base/lib/arm64-v8a/libthirdparty.so", elf64(4096))
            with zipfile.ZipFile(archive_path) as archive:
                with self.assertRaises(build.BuildError):
                    build._verify_native_archive_entries(
                        archive, archive.namelist(), project=Path(temporary))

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
