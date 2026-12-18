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
    struct.pack_into("<H", header, 16, 3)  # ET_DYN
    struct.pack_into("<H", header, 18, machine)
    return bytes(header)


def fixture_lock(apk_bytes: bytes, binary: bytes) -> dict:
    return {
        "schema": validation.SCHEMA,
        "release": "v1.0.0",
        "upstream": "https://github.com/KhronosGroup/Vulkan-ValidationLayers",
        "assetUrl": "https://github.com/KhronosGroup/Vulkan-ValidationLayers/releases/download/v1.0.0/validation-layers.apk",
        "package": {
            "name": "com.khronos.validationlayer",
            "versionCode": 100,
            "sha256": hashlib.sha256(apk_bytes).hexdigest(),
            "certificateSha256": "a" * 64,
        },
        "license": {"spdxId": "Apache-2.0", "archivePath": "assets/LICENSE.txt"},
        "artifacts": {
            "arm64-v8a": {
                "path": "lib/arm64-v8a/libVkLayer_khronos_validation.so",
                "sha256": hashlib.sha256(binary).hexdigest(),
                "elfMachine": 183,
            }
        },
    }


class VulkanValidationLockTests(unittest.TestCase):
    def test_rejects_latest_release_alias(self):
        lock = fixture_lock(b"apk", elf64(183))
        lock["release"] = "latest"
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "lock.json"
            path.write_text(json.dumps(lock), encoding="utf-8")
            with self.assertRaisesRegex(validation.ValidationError, "immutable"):
                validation.load_lock(path)

    def test_rejects_non_khronos_asset_url(self):
        lock = fixture_lock(b"apk", elf64(183))
        lock["assetUrl"] = "https://example.com/validation.apk"
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "lock.json"
            path.write_text(json.dumps(lock), encoding="utf-8")
            with self.assertRaisesRegex(validation.ValidationError, "assetUrl"):
                validation.load_lock(path)

    def test_rejects_path_traversal_in_layer_binary_record(self):
        lock = fixture_lock(b"apk", elf64(183))
        lock["artifacts"]["arm64-v8a"]["path"] = "lib/arm64-v8a/../../evil.so"
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "lock.json"
            path.write_text(json.dumps(lock), encoding="utf-8")
            with self.assertRaisesRegex(validation.ValidationError, "binary record"):
                validation.load_lock(path)


class VulkanValidationPackageTests(unittest.TestCase):
    def _package(self, root: Path, binary: bytes):
        apk = root / "validation-layers.apk"
        manifest = {
            "layer": {
                "name": validation.LAYER_NAME,
                "library_path": validation.LAYER_LIBRARY,
            }
        }
        with zipfile.ZipFile(apk, "w") as archive:
            archive.writestr("lib/arm64-v8a/" + validation.LAYER_LIBRARY, binary)
            archive.writestr("assets/vulkan/explicit_layer.d/VkLayer_khronos_validation.json",
                             json.dumps(manifest))
            archive.writestr("assets/LICENSE.txt", "Apache License\nVersion 2.0\n")
        lock = fixture_lock(apk.read_bytes(), binary)
        lock_path = root / "lock.json"
        lock_path.write_text(json.dumps(lock), encoding="utf-8")
        return apk, lock_path, lock

    def test_verifies_pinned_package_hash_signature_manifest_license_and_elf(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            apk, lock_path, lock = self._package(root, elf64(183))
            aapt = subprocess.CompletedProcess(["aapt2"], 0,
                "package: name='com.khronos.validationlayer' versionCode='100' versionName='1.0'\n", "")
            signer = subprocess.CompletedProcess(["apksigner"], 0,
                "Signer #1 certificate SHA-256 digest: " + "a" * 64, "")
            with mock.patch.object(validation, "_tools", return_value=(Path("aapt2"), Path("apksigner"), None)), \
                 mock.patch.object(validation, "_run", side_effect=[aapt, signer]):
                report = validation.verify_package(apk, lock_path, root)
            self.assertEqual(report["status"], "verified")
            self.assertEqual(report["layerName"], validation.LAYER_NAME)
            self.assertEqual(report["artifacts"]["arm64-v8a"]["elfMachine"], 183)

    def test_rejects_wrong_binary_hash(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            apk, lock_path, lock = self._package(root, elf64(183))
            lock["artifacts"]["arm64-v8a"]["sha256"] = "b" * 64
            lock_path.write_text(json.dumps(lock), encoding="utf-8")
            aapt = subprocess.CompletedProcess(["aapt2"], 0,
                "package: name='com.khronos.validationlayer' versionCode='100'\n", "")
            signer = subprocess.CompletedProcess(["apksigner"], 0,
                "certificate SHA-256 digest: " + "a" * 64, "")
            with mock.patch.object(validation, "_tools", return_value=(Path("aapt2"), Path("apksigner"), None)), \
                 mock.patch.object(validation, "_run", side_effect=[aapt, signer]):
                with self.assertRaisesRegex(validation.ValidationError, "binary SHA-256"):
                    validation.verify_package(apk, lock_path, root)

    def test_rejects_wrong_elf_architecture(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            apk, lock_path, lock = self._package(root, elf64(62))
            lock["artifacts"]["arm64-v8a"]["sha256"] = hashlib.sha256(elf64(62)).hexdigest()
            lock_path.write_text(json.dumps(lock), encoding="utf-8")
            aapt = subprocess.CompletedProcess(["aapt2"], 0,
                "package: name='com.khronos.validationlayer' versionCode='100'\n", "")
            signer = subprocess.CompletedProcess(["apksigner"], 0,
                "certificate SHA-256 digest: " + "a" * 64, "")
            with mock.patch.object(validation, "_tools", return_value=(Path("aapt2"), Path("apksigner"), None)), \
                 mock.patch.object(validation, "_run", side_effect=[aapt, signer]):
                with self.assertRaisesRegex(validation.ValidationError, "ELF architecture"):
                    validation.verify_package(apk, lock_path, root)


class VulkanValidationSessionTests(unittest.TestCase):
    def _fake_adb(self, settings: dict, *, run_as_ok: bool = True):
        def call(adb, serial, *args, **kwargs):
            if args[:3] == ("shell", "run-as", "com.example.game"):
                return subprocess.CompletedProcess(["adb"], 0 if run_as_ok else 1, "/data/user/0\n", "")
            if args[:3] == ("shell", "pm", "path"):
                return subprocess.CompletedProcess(["adb"], 0, "", "")
            if args[:2] == ("shell", "settings"):
                operation, scope, key = args[2], args[3], args[4]
                if operation == "get":
                    return subprocess.CompletedProcess(["adb"], 0, settings.get(key, "null") + "\n", "")
                if operation == "put":
                    settings[key] = args[5]
                    return subprocess.CompletedProcess(["adb"], 0, "", "")
                if operation == "delete":
                    settings.pop(key, None)
                    return subprocess.CompletedProcess(["adb"], 0, "", "")
            if args[0] == "install":
                return subprocess.CompletedProcess(["adb"], 0, "Success\n", "")
            if args[0] == "uninstall":
                return subprocess.CompletedProcess(["adb"], 0, "Success\n", "")
            raise AssertionError(args)
        return call

    def test_begin_and_end_restore_all_preexisting_gpu_settings_and_uninstall_temporary_package(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            project = root / "project"
            project.mkdir()
            session_path = root / "sessions/session.json"
            settings = {
                "enable_gpu_debug_layers": "0",
                "gpu_debug_app": "com.other.app",
                "gpu_debug_layers": "OtherLayer",
                "gpu_debug_layer_app": "com.other.layer",
            }
            original = dict(settings)
            provenance = {
                "release": "v1.0.0",
                "package": "com.khronos.validationlayer",
                "packageSha256": "c" * 64,
                "certificateSha256": "a" * 64,
                "artifacts": {"arm64-v8a": {"path": "lib/arm64-v8a/" + validation.LAYER_LIBRARY}},
            }
            device = {"serial": "serial-1", "apiLevel": 35, "abis": ["arm64-v8a"],
                      "manufacturer": "Example", "model": "Phone"}
            with mock.patch.object(validation, "verify_package", return_value=provenance), \
                 mock.patch.object(validation, "_toolchain_adb", return_value=(Path("adb"), {})), \
                 mock.patch.object(validation, "device_details", return_value=device), \
                 mock.patch.object(validation, "load_lock", return_value={"package": {"name": "com.khronos.validationlayer"}}), \
                 mock.patch.object(validation, "_adb", side_effect=self._fake_adb(settings)):
                started = validation.begin_session(project, "serial-1", "com.example.game",
                    root / "layer.apk", root / "lock.json", session_path)
                self.assertEqual(started["state"], "active")
                self.assertEqual(settings["gpu_debug_app"], "com.example.game")
                finished = validation.end_session(project, "serial-1", session_path)
            self.assertEqual(finished["state"], "complete")
            self.assertEqual(settings, original)
            session = json.loads(session_path.read_text(encoding="utf-8"))
            self.assertEqual(session["state"], "complete")
            self.assertNotIn("serial-1", session_path.read_text(encoding="utf-8"))

    def test_begin_refuses_non_debuggable_target_before_installing_or_mutating_settings(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            project = root / "project"
            project.mkdir()
            session_path = root / "session.json"
            settings = {}
            provenance = {"release": "v1.0.0", "package": "com.khronos.validationlayer",
                          "packageSha256": "c" * 64, "certificateSha256": "a" * 64,
                          "artifacts": {"arm64-v8a": {}}}
            device = {"serial": "serial-1", "apiLevel": 35, "abis": ["arm64-v8a"]}
            with mock.patch.object(validation, "verify_package", return_value=provenance), \
                 mock.patch.object(validation, "_toolchain_adb", return_value=(Path("adb"), {})), \
                 mock.patch.object(validation, "device_details", return_value=device), \
                 mock.patch.object(validation, "load_lock", return_value={"package": {"name": "com.khronos.validationlayer"}}), \
                 mock.patch.object(validation, "_adb", side_effect=self._fake_adb(settings, run_as_ok=False)):
                with self.assertRaisesRegex(validation.ValidationError, "not installed and debuggable"):
                    validation.begin_session(project, "serial-1", "com.example.game",
                        root / "layer.apk", root / "lock.json", session_path)
            self.assertEqual(settings, {})
            self.assertFalse(session_path.exists())

    def test_end_rejects_a_different_physical_device_serial(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            session_path = root / "session.json"
            session_path.write_text(json.dumps({
                "schema": "gplatform.android-vulkan-validation-session.v1",
                "state": "active",
                "serialRef": hashlib.sha256(b"serial-1").hexdigest()[:16],
            }), encoding="utf-8")
            with self.assertRaisesRegex(validation.ValidationError, "does not match"):
                validation.end_session(root, "serial-2", session_path)


if __name__ == "__main__":
    unittest.main(verbosity=2)
