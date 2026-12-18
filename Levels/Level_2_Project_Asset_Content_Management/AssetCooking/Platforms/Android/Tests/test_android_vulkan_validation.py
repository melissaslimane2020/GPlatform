from __future__ import annotations

import hashlib
import json
import struct
import subprocess
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock
import sys

MODULE_DIR = Path(__file__).resolve().parents[1] / "Exporter" / "python"
sys.path.insert(0, str(MODULE_DIR))
import gplatform_android_vulkan_validation as validation


def elf64(machine: int) -> bytes:
    header = bytearray(64)
    header[:7] = b"\x7fELF" + bytes((2, 1, 1))
    struct.pack_into("<H", header, 16, 3)
    struct.pack_into("<H", header, 18, machine)
    return bytes(header)


def fixture_lock(archive_bytes: bytes, binary: bytes, license_bytes: bytes) -> dict:
    return {
        "schema": validation.SCHEMA,
        "release": "vulkan-sdk-1.0.0",
        "upstream": "https://github.com/KhronosGroup/Vulkan-ValidationLayers",
        "assetUrl": "https://github.com/KhronosGroup/Vulkan-ValidationLayers/releases/download/vulkan-sdk-1.0.0/android-binaries-1.0.0.zip",
        "archiveSha256": hashlib.sha256(archive_bytes).hexdigest(),
        "license": {
            "spdxId": "Apache-2.0",
            "sourceUrl": "https://github.com/KhronosGroup/Vulkan-ValidationLayers/blob/vulkan-sdk-1.0.0/LICENSE.txt",
            "sha256": hashlib.sha256(license_bytes).hexdigest(),
        },
        "artifacts": {
            "arm64-v8a": {
                "path": "arm64-v8a/libVkLayer_khronos_validation.so",
                "sha256": hashlib.sha256(binary).hexdigest(),
                "elfMachine": 183,
            }
        },
    }


class VulkanValidationLockTests(unittest.TestCase):
    def test_rejects_latest_release_alias(self):
        lock = fixture_lock(b"zip", elf64(183), b"Apache License\nVersion 2.0\n")
        lock["release"] = "latest"
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "lock.json"
            path.write_text(json.dumps(lock), encoding="utf-8")
            with self.assertRaisesRegex(validation.ValidationError, "immutable"):
                validation.load_lock(path)

    def test_rejects_non_khronos_asset_url(self):
        lock = fixture_lock(b"zip", elf64(183), b"Apache License\nVersion 2.0\n")
        lock["assetUrl"] = "https://example.com/android-binaries.zip"
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "lock.json"
            path.write_text(json.dumps(lock), encoding="utf-8")
            with self.assertRaisesRegex(validation.ValidationError, "assetUrl"):
                validation.load_lock(path)

    def test_rejects_path_traversal_in_layer_binary_record(self):
        lock = fixture_lock(b"zip", elf64(183), b"Apache License\nVersion 2.0\n")
        lock["artifacts"]["arm64-v8a"]["path"] = "arm64-v8a/../../evil.so"
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "lock.json"
            path.write_text(json.dumps(lock), encoding="utf-8")
            with self.assertRaisesRegex(validation.ValidationError, "binary record"):
                validation.load_lock(path)


class VulkanValidationArchiveTests(unittest.TestCase):
    def _archive(self, root: Path, binary: bytes):
        archive_path = root / "android-binaries.zip"
        with zipfile.ZipFile(archive_path, "w") as archive:
            archive.writestr("arm64-v8a/libVkLayer_khronos_validation.so", binary)
        license_bytes = b"Apache License\nVersion 2.0\nKhronos copyright notice\n"
        license_path = root / "LICENSE.txt"
        license_path.write_bytes(license_bytes)
        lock = fixture_lock(archive_path.read_bytes(), binary, license_bytes)
        lock_path = root / "lock.json"
        lock_path.write_text(json.dumps(lock), encoding="utf-8")
        return archive_path, license_path, lock_path, lock

    def test_verifies_pinned_archive_license_binary_hash_and_elf_machine(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            archive, license_file, lock, _ = self._archive(root, elf64(183))
            report = validation.verify_archive(archive, lock, license_file)
            self.assertEqual(report["status"], "verified")
            self.assertEqual(report["layerName"], validation.LAYER_NAME)
            self.assertEqual(report["deliveryMode"], "app-private-storage")
            self.assertEqual(report["artifacts"]["arm64-v8a"]["elfMachine"], 183)

    def test_rejects_archive_hash_mismatch(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            archive, license_file, lock_path, lock = self._archive(root, elf64(183))
            lock["archiveSha256"] = "b" * 64
            lock_path.write_text(json.dumps(lock), encoding="utf-8")
            with self.assertRaisesRegex(validation.ValidationError, "archive SHA-256"):
                validation.verify_archive(archive, lock_path, license_file)

    def test_rejects_wrong_binary_hash(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            archive, license_file, lock_path, lock = self._archive(root, elf64(183))
            lock["artifacts"]["arm64-v8a"]["sha256"] = "b" * 64
            lock_path.write_text(json.dumps(lock), encoding="utf-8")
            with self.assertRaisesRegex(validation.ValidationError, "binary SHA-256"):
                validation.verify_archive(archive, lock_path, license_file)

    def test_rejects_wrong_elf_architecture(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            archive, license_file, lock_path, lock = self._archive(root, elf64(62))
            lock["artifacts"]["arm64-v8a"]["sha256"] = hashlib.sha256(elf64(62)).hexdigest()
            lock_path.write_text(json.dumps(lock), encoding="utf-8")
            with self.assertRaisesRegex(validation.ValidationError, "ELF architecture"):
                validation.verify_archive(archive, lock_path, license_file)

    def test_rejects_license_hash_mismatch(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            archive, license_file, lock_path, lock = self._archive(root, elf64(183))
            license_file.write_text("different license", encoding="utf-8")
            with self.assertRaisesRegex(validation.ValidationError, "LICENSE.txt SHA-256"):
                validation.verify_archive(archive, lock_path, license_file)


class VulkanValidationSessionTests(unittest.TestCase):
    def _fake_adb(self, settings: dict, *, run_as_ok: bool = True):
        state = {"app_layer_exists": False}
        def call(adb, serial, *args, **kwargs):
            if args[:3] == ("shell", "run-as", "com.example.game"):
                tail = args[3:]
                if tail[:1] == ("pwd",):
                    return subprocess.CompletedProcess(["adb"], 0 if run_as_ok else 1, "/data/user/0\n", "")
                if tail[:1] == ("ls",):
                    return subprocess.CompletedProcess(["adb"], 0 if state["app_layer_exists"] else 1,
                        validation.LAYER_LIBRARY if state["app_layer_exists"] else "",
                        "" if state["app_layer_exists"] else "ls: No such file or directory")
                if tail[:1] == ("cp",):
                    state["app_layer_exists"] = True
                    return subprocess.CompletedProcess(["adb"], 0, "", "")
                if tail[:1] == ("chmod",):
                    return subprocess.CompletedProcess(["adb"], 0, "", "")
                if tail[:1] == ("rm",):
                    state["app_layer_exists"] = False
                    return subprocess.CompletedProcess(["adb"], 0, "", "")
            if args[:2] == ("shell", "rm"):
                return subprocess.CompletedProcess(["adb"], 0, "", "")
            if args[:3] == ("shell", "dumpsys", "package"):
                return subprocess.CompletedProcess(["adb"], 0, "primaryCpuAbi=arm64-v8a\\n", "")
            if args[:2] == ("shell", "pidof"):
                return subprocess.CompletedProcess(["adb"], 1, "", "")
            if args[:2] == ("shell", "settings"):
                operation, key = args[2], args[4]
                if operation == "get":
                    return subprocess.CompletedProcess(["adb"], 0, settings.get(key, "null") + "\n", "")
                if operation == "put":
                    settings[key] = args[5]
                    return subprocess.CompletedProcess(["adb"], 0, "", "")
                if operation == "delete":
                    settings.pop(key, None)
                    return subprocess.CompletedProcess(["adb"], 0, "", "")
            if args[0] == "push":
                return subprocess.CompletedProcess(["adb"], 0, "1 file pushed\n", "")
            raise AssertionError(args)
        return call, state

    def test_begin_and_end_restore_settings_and_remove_private_layer(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            project = root / "project"
            project.mkdir()
            session_path = root / "sessions/session.json"
            archive, license_file, lock_path, _ = VulkanValidationArchiveTests()._archive(root, elf64(183))
            settings = {
                "enable_gpu_debug_layers": "0",
                "gpu_debug_app": "com.other.app",
                "gpu_debug_layers": "OtherLayer",
                "gpu_debug_layer_app": "com.other.layer",
            }
            original = dict(settings)
            fake_adb, fake_state = self._fake_adb(settings)
            device = {"serial": "serial-1", "apiLevel": 35, "abis": ["arm64-v8a"],
                      "manufacturer": "Example", "model": "Phone"}
            with mock.patch.object(validation, "_toolchain_adb", return_value=(Path("adb"), {})), \
                 mock.patch.object(validation, "device_details", return_value=device), \
                 mock.patch.object(validation, "_adb", side_effect=fake_adb):
                started = validation.begin_session(project, "serial-1", "com.example.game",
                    archive, lock_path, license_file, session_path)
                self.assertEqual(started["state"], "active")
                self.assertTrue(fake_state["app_layer_exists"])
                self.assertEqual(settings["gpu_debug_app"], "com.example.game")
                finished = validation.end_session(project, "serial-1", session_path)
            self.assertEqual(finished["state"], "complete")
            self.assertEqual(settings, original)
            self.assertFalse(fake_state["app_layer_exists"])
            session = json.loads(session_path.read_text(encoding="utf-8"))
            self.assertEqual(session["state"], "complete")
            self.assertNotIn("serial-1", session_path.read_text(encoding="utf-8"))

    def test_begin_refuses_non_debuggable_target_before_mutating_settings(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            project = root / "project"
            project.mkdir()
            archive, license_file, lock_path, _ = VulkanValidationArchiveTests()._archive(root, elf64(183))
            session_path = root / "session.json"
            settings = {}
            fake_adb, fake_state = self._fake_adb(settings, run_as_ok=False)
            device = {"serial": "serial-1", "apiLevel": 35, "abis": ["arm64-v8a"]}
            with mock.patch.object(validation, "_toolchain_adb", return_value=(Path("adb"), {})), \
                 mock.patch.object(validation, "device_details", return_value=device), \
                 mock.patch.object(validation, "_adb", side_effect=fake_adb):
                with self.assertRaisesRegex(validation.ValidationError, "not installed and debuggable"):
                    validation.begin_session(project, "serial-1", "com.example.game",
                        archive, lock_path, license_file, session_path)
            self.assertEqual(settings, {})
            self.assertFalse(fake_state["app_layer_exists"])
            self.assertFalse(session_path.exists())

    def test_end_recovers_interrupted_provisioning_state(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            project = root / "project"
            project.mkdir()
            session_path = root / "session.json"
            original = {
                "enable_gpu_debug_layers": "0",
                "gpu_debug_app": "com.other.app",
                "gpu_debug_layers": "OtherLayer",
                "gpu_debug_layer_app": "com.other.layer",
            }
            settings = {
                "enable_gpu_debug_layers": "1",
                "gpu_debug_app": "com.example.game",
                "gpu_debug_layers": validation.LAYER_NAME,
                "gpu_debug_layer_app": "com.example.game",
            }
            session_path.write_text(json.dumps({
                "schema": validation.SESSION_SCHEMA,
                "state": "provisioning",
                "targetPackage": "com.example.game",
                "serialRef": hashlib.sha256(b"serial-1").hexdigest()[:16],
                "remoteTemporaryFile": "/data/local/tmp/gplatform-vulkan-validation-0123456789abcdef.so",
                "previousSettings": original,
                "localLayerFileInstalled": True,
            }), encoding="utf-8")
            fake_adb, fake_state = self._fake_adb(settings)
            fake_state["app_layer_exists"] = True
            with mock.patch.object(validation, "_toolchain_adb", return_value=(Path("adb"), {})), \
                 mock.patch.object(validation, "_adb", side_effect=fake_adb):
                result = validation.end_session(project, "serial-1", session_path)
            self.assertEqual(result["state"], "complete")
            self.assertEqual(settings, original)
            self.assertFalse(fake_state["app_layer_exists"])

    def test_end_rejects_a_different_physical_device_serial(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            session_path = root / "session.json"
            session_path.write_text(json.dumps({
                "schema": validation.SESSION_SCHEMA,
                "state": "active",
                "targetPackage": "com.example.game",
                "remoteTemporaryFile": "/data/local/tmp/gplatform-vulkan-validation-0123456789abcdef.so",
                "serialRef": hashlib.sha256(b"serial-1").hexdigest()[:16],
            }), encoding="utf-8")
            with self.assertRaisesRegex(validation.ValidationError, "does not match"):
                validation.end_session(root, "serial-2", session_path)


if __name__ == "__main__":
    unittest.main(verbosity=2)
