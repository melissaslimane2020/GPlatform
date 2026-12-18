import json
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock
import sys

ANDROID_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ANDROID_ROOT / "Exporter" / "python"))
CATALOG = ANDROID_ROOT / "Exporter" / "profiles" / "android-emulator-profiles.v1.json"
import gplatform_android_emulator as emu


class EmulatorCatalogTests(unittest.TestCase):
    def test_repository_profile_catalog_is_valid_and_profiles_are_distinct(self):
        catalog = emu._profiles(CATALOG)
        ids = [p["profileId"] for p in catalog["profiles"]]
        self.assertEqual(len(ids), len(set(ids)))
        self.assertIn("ci-headless-api36-x86_64", ids)
        self.assertTrue(all(p["systemImagePackage"].startswith("system-images;") for p in catalog["profiles"]))

    def test_catalog_rejects_invalid_image_package_and_gpu_policy(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "catalog.json"
            path.write_text(json.dumps({"schema": "gplatform.android-emulator-profiles.v1", "profiles": [
                {"profileId": "bad", "systemImagePackage": "../../escape", "graphics": {"gpu": "auto"}}
            ]}), encoding="utf-8")
            with self.assertRaises(emu.EmulatorError) as caught:
                emu._profiles(path)
            self.assertEqual(caught.exception.code, "ProfileCatalogInvalid")

    def test_system_image_inventory_uses_installed_package_metadata(self):
        with tempfile.TemporaryDirectory() as tmp:
            sdk = Path(tmp)
            package = sdk / "system-images/android-36/google_apis/x86_64"
            package.mkdir(parents=True)
            (package / "package.xml").write_text(
                '<repository><localPackage path="system-images;android-36;google_apis;x86_64"><revision><major>5</major><minor>1</minor><micro>0</micro></revision></localPackage></repository>',
                encoding="utf-8")
            result = emu._image_inventory(sdk)
            self.assertEqual(len(result), 1)
            self.assertEqual(result[0]["package"], "system-images;android-36;google_apis;x86_64")
            self.assertEqual(result[0]["revision"], "5.1.0")

    def test_existing_avd_with_incomplete_config_is_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            sdk = Path(tmp)
            package = sdk / "system-images/android-36/google_apis/x86_64"
            package.mkdir(parents=True)
            (package / "package.xml").write_text(
                '<repository><localPackage path="system-images;android-36;google_apis;x86_64"><revision><major>1</major></revision></localPackage></repository>',
                encoding="utf-8")
            profile = {"profileId": "test", "avdName": "GPlatform_Test", "minimumApi": 36,
                       "systemImagePackage": "system-images;android-36;google_apis;x86_64",
                       "graphics": {"gpu": "auto"}}
            with mock.patch.object(emu, "_list_avds", return_value=["GPlatform_Test"]), \
                 mock.patch.object(emu, "_avd_config", return_value={"abi.type": "x86_64"}):
                with self.assertRaises(emu.EmulatorError) as caught:
                    emu._resolve_profile(sdk, Path("emulator"), profile)
            self.assertEqual(caught.exception.code, "AvdConfigIncomplete")

    def test_missing_image_fails_closed_before_avd_mutation(self):
        profile = {"profileId": "test", "avdName": "GPlatform_Test", "minimumApi": 29,
                   "systemImagePackage": "system-images;android-36;google_apis;x86_64",
                   "graphics": {"gpu": "auto"}}
        with tempfile.TemporaryDirectory() as tmp:
            with mock.patch.object(emu, "_list_avds", return_value=[]):
                with self.assertRaises(emu.EmulatorError) as caught:
                    emu._resolve_profile(Path(tmp), Path("emulator"), profile)
            self.assertEqual(caught.exception.code, "SystemImageMissing")


class EmulatorReadinessTests(unittest.TestCase):
    def test_guest_readiness_requires_boot_api_and_primary_abi(self):
        def adb(_path, _serial, *args, **kwargs):
            key = args[-1]
            values = {"get-state": "device", "sys.boot_completed": "1",
                      "ro.build.version.sdk": "36", "ro.product.cpu.abi": "x86_64"}
            return subprocess.CompletedProcess([], 0, values[key], "")
        with mock.patch.object(emu, "_adb", side_effect=adb):
            result = emu._wait_guest(Path("adb"), "emulator-5554", 36, "x86_64", None, 1)
        self.assertTrue(result["bootCompleted"])
        self.assertEqual(result["apiLevel"], 36)

    def test_guest_api_mismatch_is_not_ready(self):
        def adb(_path, _serial, *args, **kwargs):
            key = args[-1]
            values = {"get-state": "device", "sys.boot_completed": "1",
                      "ro.build.version.sdk": "35", "ro.product.cpu.abi": "x86_64"}
            return subprocess.CompletedProcess([], 0, values[key], "")
        with mock.patch.object(emu, "_adb", side_effect=adb):
            with self.assertRaises(emu.EmulatorError) as caught:
                emu._wait_guest(Path("adb"), "emulator-5554", 36, "x86_64", None, 1)
        self.assertEqual(caught.exception.code, "GuestApiMismatch")

    def test_guest_abi_mismatch_is_not_ready(self):
        def adb(_path, _serial, *args, **kwargs):
            key = args[-1]
            values = {"get-state": "device", "sys.boot_completed": "1",
                      "ro.build.version.sdk": "36", "ro.product.cpu.abi": "arm64-v8a"}
            return subprocess.CompletedProcess([], 0, values[key], "")
        with mock.patch.object(emu, "_adb", side_effect=adb):
            with self.assertRaises(emu.EmulatorError) as caught:
                emu._wait_guest(Path("adb"), "emulator-5554", 36, "x86_64", None, 1)
        self.assertEqual(caught.exception.code, "GuestAbiMismatch")

    def test_acceleration_check_uses_hypervisor_text_not_numeric_accel_field(self):
        result = subprocess.CompletedProcess([], 0, "accel:\n0\nKVM (version 12) is installed and usable.\naccel\n", "")
        with mock.patch.object(emu, "_run", return_value=result):
            report = emu._acceleration(Path("emulator"))
        self.assertEqual(report["status"], "available")

    def test_port_must_be_even_and_in_supported_range(self):
        with mock.patch.object(emu, "_port_available", return_value=True):
            self.assertEqual(emu._choose_port(5556), 5556)
        with mock.patch.object(emu, "_port_available", return_value=False):
            with self.assertRaises(emu.EmulatorError) as caught:
                emu._choose_port(5556)
            self.assertEqual(caught.exception.code, "EmulatorPortInUse")
        for port in (5555, 5552, 5684):
            with self.subTest(port=port), self.assertRaises(emu.EmulatorError):
                emu._choose_port(port)

    def test_avd_lock_prevents_parallel_sessions_and_releases_only_its_owner(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            with mock.patch.object(emu, "_avd_home", return_value=root):
                lock = emu._acquire_avd_lock("GPlatform_Test", "session-one")
                with self.assertRaises(emu.EmulatorError) as caught:
                    emu._acquire_avd_lock("GPlatform_Test", "session-two")
                self.assertEqual(caught.exception.code, "AvdSessionBusy")
                with self.assertRaises(emu.EmulatorError) as mismatch:
                    emu._release_avd_lock(lock, "session-two")
                self.assertEqual(mismatch.exception.code, "AvdLockOwnershipMismatch")
                self.assertEqual(emu._release_avd_lock(lock, "session-one"), "released")
                self.assertFalse(lock.exists())

    def test_deploy_uses_only_the_session_owned_emulator_and_keeps_runtime_unverified(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            lock = root / ".gplatform-GPlatform_Test.session-lock.json"
            lock.write_text(json.dumps({"schema": "gplatform.android-avd-lock.v1", "sessionId": "session-one", "avdName": "GPlatform_Test"}), encoding="utf-8")
            session = root / "session.json"
            session.write_text(json.dumps({
                "schema": emu.SCHEMA, "sessionId": "session-one", "avdName": "GPlatform_Test",
                "process": {"pid": 123, "executable": "/sdk/emulator", "port": 5554, "ownedBySession": True},
                "device": {"serial": "emulator-5554"},
                "avdLock": {"path": str(lock), "sessionId": "session-one"},
                "stages": {"runtimeReady": "NOT_RUN", "testSuite": "NOT_RUN"}
            }), encoding="utf-8")
            deployed = {"status": "process_started_runtime_unverified", "deploymentSessionId": "deploy-one",
                        "stages": {"installSucceeded": True, "installVerified": True, "launchRequested": True}}
            with mock.patch.object(emu, "_process_matches", return_value=True), \
                 mock.patch.object(emu, "_avd_home", return_value=root), \
                 mock.patch.object(emu, "_toolchain_adb", return_value=(Path("adb"), {})), \
                 mock.patch.object(emu, "_adb", return_value=subprocess.CompletedProcess([], 0, "device", "")), \
                 mock.patch.object(emu, "deploy_apk", return_value=deployed) as deploy_call:
                result = emu.deploy_session(session, apk=root / "game.apk", expected_sha256="a" * 64,
                    build_report=root / "build.json", package="com.example.game", activity=".GameActivity",
                    variant="debug", report_path=root / "deploy.json")
            deploy_call.assert_called_once()
            self.assertEqual(result["deploymentStatus"], "process_started_runtime_unverified")
            updated = json.loads(session.read_text(encoding="utf-8"))
            self.assertTrue(updated["stages"]["artifactInstalled"])
            self.assertTrue(updated["stages"]["activityLaunched"])
            self.assertEqual(updated["stages"]["runtimeReady"], "NOT_RUN")
            self.assertEqual(updated["stages"]["testSuite"], "NOT_RUN")

    def test_stop_refuses_unowned_or_mismatched_process(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "session.json"
            path.write_text(json.dumps({"schema": emu.SCHEMA, "sessionId": "s",
                "avdName": "GPlatform_Test", "process": {"pid": 123, "executable": "/sdk/emulator",
                "port": 5554, "ownedBySession": True}}), encoding="utf-8")
            with mock.patch.object(emu, "_process_matches", return_value=False):
                with self.assertRaises(emu.EmulatorError) as caught:
                    emu.stop_session(path)
            self.assertEqual(caught.exception.code, "OwnedProcessNotFound")


if __name__ == "__main__":
    unittest.main(verbosity=2)
