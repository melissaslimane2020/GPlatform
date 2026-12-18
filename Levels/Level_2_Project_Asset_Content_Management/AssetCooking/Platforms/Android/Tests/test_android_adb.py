import hashlib
import json
import subprocess
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Exporter" / "python"))
import gplatform_android_adb as adb


PACKAGE = "com.example.gplatform"


class AdbContractTests(unittest.TestCase):
    def make_apk(self, root, libs=("arm64-v8a",)):
        path = Path(root) / "game.apk"
        with zipfile.ZipFile(path, "w") as archive:
            archive.writestr("AndroidManifest.xml", b"binary manifest fixture")
            for abi in libs:
                archive.writestr(f"lib/{abi}/libgplatform.so", b"fixture")
        return path


    def test_deploy_profile_report_derives_exact_apk_identity_and_launcher(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            apk = root / "profile.apk"
            apk.write_bytes(b"profile fixture")
            build_tools = root / "aapt2"
            build_tools.write_bytes(b"aapt2 fixture")
            report_path = root / "build-report.json"
            report = {
                "schema": "gplatform.android-build-report.v1", "status": "verified",
                "variant": "profile", "artifactKind": "apk", "buildId": "a" * 24,
                "exportId": "export-1",
                "artifact": {"kind": "apk", "path": str(apk), "sha256": "b" * 64,
                    "manifestPolicy": {"applicationId": PACKAGE, "minSdk": 26,
                        "debuggable": False, "profileable": True}},
            }
            report_path.write_text(json.dumps(report), encoding="utf-8")
            toolchain = {"components": [{"name": "android-sdk-build-tools",
                "executablePaths": {"aapt2": str(build_tools)}}]}
            with mock.patch.object(adb, "resolve_toolchain", return_value=toolchain), \
                 mock.patch.object(adb, "verify_apk_metadata", return_value={
                    "launchableActivity": PACKAGE + ".MainActivity"}) as metadata, \
                 mock.patch.object(adb, "deploy", return_value={"status": "runtime-ready"}) as deploy:
                result = adb.deploy_profile_build_report(report_path, serial="device-1",
                    output=root / "deployment.json", project_dir=root)
            self.assertEqual(result["status"], "runtime-ready")
            self.assertEqual(metadata.call_args.args[2], PACKAGE)
            self.assertEqual(deploy.call_args.kwargs["component"], PACKAGE + "/" + PACKAGE + ".MainActivity")
            self.assertEqual(deploy.call_args.kwargs["expected_sha256"], "b" * 64)
            self.assertTrue(deploy.call_args.kwargs["require_runtime_ready"])

    def test_deploy_profile_rejects_non_object_report_without_uncaught_attribute_error(self):
        with tempfile.TemporaryDirectory() as directory:
            report = Path(directory) / "build.json"
            report.write_text("[]", encoding="utf-8")
            with self.assertRaises(adb.AdbError) as error:
                adb.deploy_profile_build_report(report, serial="device-1",
                    output=Path(directory) / "deployment.json")
        self.assertEqual(error.exception.code, "BuildReportUnverified")

    def test_screenshot_capture_uses_explicit_serial_and_writes_verified_png(self):
        import struct
        import zlib
        def chunk(kind, data):
            return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff)
        png = (b"\x89PNG\r\n\x1a\n" +
               chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 3, 8, 6, 0, 0, 0)) +
               chunk(b"IDAT", zlib.compress(b"\0" + bytes((0, 0, 0, 255)) * 2 +
                                            b"\0" + bytes((0, 0, 0, 255)) * 2 +
                                            b"\0" + bytes((0, 0, 0, 255)) * 2)) +
               chunk(b"IEND", b""))
        display_results = [
            subprocess.CompletedProcess([], 0, "mCurrentOrientation=0", ""),
            subprocess.CompletedProcess([], 0, "1", ""),
            subprocess.CompletedProcess([], 0, "Physical size: 2x3", ""),
            subprocess.CompletedProcess([], 0, "Physical density: 320", ""),
        ]
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "capture.png"
            completed = subprocess.CompletedProcess(["adb"], 0, stdout=png, stderr=b"")
            with mock.patch.object(adb.subprocess, "run", return_value=completed) as run, \
                 mock.patch.object(adb, "_adb", side_effect=display_results), \
                 mock.patch.object(adb, "device_details", return_value={
                    "serial": "serial-123", "manufacturer": "Example", "model": "Phone",
                    "androidRelease": "15", "apiLevel": 35, "abis": ["arm64-v8a"], "hardware": "example"}):
                result = adb.capture_screenshot(Path("adb"), "serial-123", output, "main-menu")
            self.assertEqual(run.call_args.args[0], ["adb", "-s", "serial-123", "exec-out", "screencap", "-p"])
            self.assertFalse(run.call_args.kwargs["shell"])
            self.assertEqual(result["width"], 2)
            self.assertEqual(result["height"], 3)
            self.assertEqual(result["sha256"], hashlib.sha256(png).hexdigest())
            self.assertEqual(output.read_bytes(), png)
            sidecar = Path(str(output) + ".capture.json")
            metadata = json.loads(sidecar.read_text(encoding="utf-8"))
            self.assertEqual(metadata["schema"], "gplatform.android-screenshot.v1")
            self.assertEqual(metadata["serialRef"], result["serialRef"])
            self.assertEqual(metadata["device"]["model"], "Phone")
            self.assertEqual(metadata["scenarioId"], "main-menu")
            self.assertEqual(metadata["display"]["rotation"], 0)
            self.assertEqual(metadata["display"]["wmSize"], "Physical size: 2x3")
            self.assertEqual(set(item.name for item in Path(directory).iterdir()),
                             {output.name, sidecar.name})

    def test_screenshot_capture_rejects_non_png_and_invalid_serial(self):
        display_results = [
            subprocess.CompletedProcess([], 0, "mCurrentOrientation=0", ""),
            subprocess.CompletedProcess([], 0, "1", ""),
            subprocess.CompletedProcess([], 0, "Physical size: 2x3", ""),
            subprocess.CompletedProcess([], 0, "Physical density: 320", ""),
        ]
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "capture.png"
            completed = subprocess.CompletedProcess(["adb"], 0, stdout=b"not a PNG", stderr=b"")
            with mock.patch.object(adb.subprocess, "run", return_value=completed), \
                 mock.patch.object(adb, "_adb", side_effect=display_results), \
                 mock.patch.object(adb, "device_details", return_value={"serial": "serial-123", "manufacturer": "Example", "model": "Phone", "androidRelease": "15", "apiLevel": 35, "abis": ["arm64-v8a"], "hardware": "example"}):
                with self.assertRaises(adb.AdbError) as error:
                    adb.capture_screenshot(Path("adb"), "serial-123", output, "main-menu")
            self.assertEqual(error.exception.code, "ScreenshotInvalidPng")
            with self.assertRaises(adb.AdbError) as error:
                adb.capture_screenshot(Path("adb"), "bad serial", output, "main-menu")
            self.assertEqual(error.exception.code, "InvalidDeviceSerial")

    def test_build_report_binds_exact_apk_hash_package_version_and_ids(self):
        with tempfile.TemporaryDirectory() as tmp:
            apk = self.make_apk(tmp)
            digest = hashlib.sha256(apk.read_bytes()).hexdigest()
            signer = "a" * 64
            report_path = Path(tmp) / "android-build-report.json"
            report = {
                "schema": "gplatform.android-build-report.v1",
                "status": "verified",
                "buildId": "build-123",
                "exportId": "export-456",
                "variant": "debug",
                "artifactKind": "apk",
                "artifact": {
                    "path": str(apk.resolve()), "kind": "apk", "sha256": digest,
                    "manifestPolicy": {"applicationId": PACKAGE, "versionCode": 100, "versionName": "1.0", "minSdk": 29, "targetSdk": 36, "debuggable": True, "profileable": False},
                    "signature": {"certificateSha256": signer}
                }
            }
            report_path.write_text(json.dumps(report), encoding="utf-8")
            result = adb._validate_build_report(
                report_path, apk, expected_sha256=digest, package=PACKAGE,
                metadata={"versionCode": "100", "versionName": "1.0", "minSdk": 29, "targetSdk": 36}, variant="debug",
                signature={"certificateSha256": signer}, export_id=None,
                build_id=None, expected_cert_sha256=None)
            self.assertEqual(result["buildId"], "build-123")
            self.assertEqual(result["exportId"], "export-456")
            report["artifact"]["sha256"] = "0" * 64
            report_path.write_text(json.dumps(report), encoding="utf-8")
            with self.assertRaises(adb.AdbError) as error:
                adb._validate_build_report(
                    report_path, apk, expected_sha256=digest, package=PACKAGE,
                    metadata={"versionCode": "100", "minSdk": 29}, variant="debug",
                    signature={"certificateSha256": signer}, export_id=None,
                    build_id=None, expected_cert_sha256=None)
            self.assertEqual(error.exception.code, "BuildReportArtifactHashMismatch")


    def test_build_report_enforces_debuggable_and_profileable_policy_for_each_variant(self):
        with tempfile.TemporaryDirectory() as tmp:
            apk = self.make_apk(tmp)
            digest = hashlib.sha256(apk.read_bytes()).hexdigest()
            signer = "b" * 64
            report_path = Path(tmp) / "android-build-report.json"
            report = {
                "schema": "gplatform.android-build-report.v1", "status": "verified",
                "buildId": "build-profile", "exportId": "export-profile",
                "variant": "profile", "artifactKind": "apk",
                "artifact": {
                    "path": str(apk.resolve()), "kind": "apk", "sha256": digest,
                    "manifestPolicy": {"applicationId": PACKAGE, "versionCode": 100,
                        "versionName": "1.0", "minSdk": 29, "targetSdk": 36,
                        "debuggable": False, "profileable": True},
                    "signature": {"certificateSha256": signer},
                },
            }
            report_path.write_text(json.dumps(report), encoding="utf-8")
            arguments = dict(
                expected_sha256=digest, package=PACKAGE,
                metadata={"versionCode": "100", "versionName": "1.0", "minSdk": 29, "targetSdk": 36},
                signature={"certificateSha256": signer}, export_id=None, build_id=None,
                expected_cert_sha256=None)
            self.assertEqual(adb._validate_build_report(
                report_path, apk, variant="profile", **arguments)["variant"], "profile")
            report["artifact"]["manifestPolicy"]["debuggable"] = True
            report_path.write_text(json.dumps(report), encoding="utf-8")
            with self.assertRaises(adb.AdbError) as error:
                adb._validate_build_report(report_path, apk, variant="profile", **arguments)
            self.assertEqual(error.exception.code, "BuildReportDebuggableMismatch")
            report["artifact"]["manifestPolicy"]["debuggable"] = False
            report["artifact"]["manifestPolicy"]["profileable"] = False
            report_path.write_text(json.dumps(report), encoding="utf-8")
            with self.assertRaises(adb.AdbError) as error:
                adb._validate_build_report(report_path, apk, variant="profile", **arguments)
            self.assertEqual(error.exception.code, "BuildReportProfileableMismatch")
            report["artifact"]["manifestPolicy"]["profileable"] = True
            report_path.write_text(json.dumps(report), encoding="utf-8")
            self.assertEqual(adb._validate_build_report(
                report_path, apk, variant="profile", **arguments)["variant"], "profile")
            report["variant"] = "release"
            report["artifact"]["manifestPolicy"]["debuggable"] = True
            report["artifact"]["manifestPolicy"]["profileable"] = False
            report_path.write_text(json.dumps(report), encoding="utf-8")
            with self.assertRaises(adb.AdbError) as error:
                adb._validate_build_report(report_path, apk, variant="release", **arguments)
            self.assertEqual(error.exception.code, "BuildReportDebuggableMismatch")

    def test_apk_hash_and_abi_inventory_are_bound(self):
        with tempfile.TemporaryDirectory() as tmp:
            apk = self.make_apk(tmp)
            digest = hashlib.sha256(apk.read_bytes()).hexdigest()
            result = adb.inspect_apk(apk, expected_sha256=digest, expected_package=PACKAGE)
            self.assertEqual(result["abis"], ["arm64-v8a"])
            with self.assertRaisesRegex(adb.AdbError, "SHA-256"):
                adb.inspect_apk(apk, expected_sha256="0" * 64, expected_package=PACKAGE)

    def test_aab_and_non_apk_are_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "game.aab"
            path.write_bytes(b"bundle")
            with self.assertRaises(adb.AdbError) as error:
                adb.inspect_apk(path, expected_sha256=hashlib.sha256(b"bundle").hexdigest(),
                                expected_package=PACKAGE)
            self.assertEqual(error.exception.code, "UnsupportedArtifactType")

    def test_runtime_readiness_markers_are_bound_to_logcat_process_pid(self):
        log_data = (
            b"06-18 12:00:00.000  111  111 I GPlatformAndroid: GPLATFORM_ANDROID_SURFACE_FRAME_PRESENTED\n"
            b"06-18 12:00:00.001  222  222 I GPlatformAndroid: GPLATFORM_ANDROID_SURFACE_FRAME_PRESENTED\n"
            b"06-18 12:00:00.002  222  222 I GPlatformAndroid: GPLATFORM_ANDROID_RUNTIME_READY\n"
        )
        markers = adb._runtime_readiness_marker_pids(log_data)
        self.assertEqual(markers["surfaceFramePresented"], {"111", "222"})
        self.assertEqual(markers["runtimeReady"], {"222"})

    def test_package_id_and_explicit_component_validation(self):
        self.assertEqual(adb._launch_component(PACKAGE, ".GameActivity"),
                         PACKAGE + "/com.example.GameActivity")
        self.assertEqual(adb._launch_component(PACKAGE, PACKAGE + "/.GameActivity"),
                         PACKAGE + "/com.example.GameActivity")
        self.assertEqual(adb._launch_component(PACKAGE, PACKAGE + "/com.example.GameActivity"),
                         PACKAGE + "/com.example.GameActivity")
        for value in ("-n", "other.package/.Main", "com.example/Bad Activity", "../bad"):
            with self.subTest(value=value), self.assertRaises(adb.AdbError):
                adb._launch_component(PACKAGE, value)

    def test_device_requires_abi_intersection(self):
        device = {"apiLevel": 35, "abis": ["arm64-v8a"]}
        artifact = {"abis": ["x86_64"]}
        with self.assertRaises(adb.AdbError) as error:
            adb._device_compatible(device, artifact, {"minSdk": 29})
        self.assertEqual(error.exception.code, "NoMatchingAbi")

    def test_api_level_gate(self):
        with self.assertRaises(adb.AdbError) as error:
            adb._device_compatible({"apiLevel": 28, "abis": ["arm64-v8a"]},
                                   {"abis": ["arm64-v8a"]}, {"minSdk": 29})
        self.assertEqual(error.exception.code, "DeviceApiTooLow")

    def test_device_list_does_not_choose_first_and_keeps_authorization_state(self):
        fake = subprocess.CompletedProcess([], 0,
            "List of devices attached\nserial-unauthorized unauthorized usb:1\nemulator-5554 device product:sdk model:Pixel\n",
            "")
        with mock.patch.object(adb, "_run", side_effect=[
            subprocess.CompletedProcess([], 0, "Android Debug Bridge version 1.0.41\n", ""),
            fake
        ]):
            result = adb.list_devices(Path("adb"))
        self.assertEqual([x["serial"] for x in result], ["serial-unauthorized", "emulator-5554"])
        self.assertFalse(result[0]["selectable"])
        self.assertTrue(result[1]["selectable"])
        self.assertEqual(result[1]["transport"], "emulator")

    def test_transfer_paths_are_allowlisted(self):
        with tempfile.TemporaryDirectory() as tmp:
            local = Path(tmp) / "fixture.bin"
            local.write_bytes(b"fixture")
            with self.assertRaises(adb.AdbError) as error:
                adb.transfer(Path("adb"), "device", "push", local, "/sdcard/DCIM/private.bin")
            self.assertEqual(error.exception.code, "DevicePathNotAllowed")
            with self.assertRaises(adb.AdbError):
                adb.transfer(Path("adb"), "device", "push", local,
                             "/data/local/tmp/gplatform-test/../escape")

    def test_port_mapping_rejects_privileged_ports(self):
        with self.assertRaises(adb.AdbError) as error:
            adb.port_mapping(Path("adb"), "device", "forward", "add", 5037, 80)
        self.assertEqual(error.exception.code, "InvalidPort")



    def test_logcat_filter_keeps_game_and_android_crash_evidence(self):
        raw = (b"12-18 12:00:00.000 I OtherApp: unrelated\n"
               b"12-18 12:00:01.000 I com.example.gplatform: game boot\n"
               b"12-18 12:00:02.000 E AndroidRuntime: FATAL EXCEPTION\n"
               b"12-18 12:00:02.001 E AndroidRuntime: java.lang.RuntimeException: crash detail\n"
               b"12-18 12:00:02.002 E AndroidRuntime: at com.example.Game.run(Game.java:1)\n"
               b"12-18 12:00:03.000 I OtherApp: unrelated again\n")
        filtered = adb._filter_logcat(raw, PACKAGE)
        self.assertNotIn(b"OtherApp", filtered)
        self.assertIn(b"game boot", filtered)
        self.assertIn(b"crash detail", filtered)

    def test_logcat_redacts_secrets_and_email_addresses(self):
        raw = b"password=hunter2 authorization:BearerSecret user@example.com ordinary message"
        cleaned, count = adb._redact_logcat(raw)
        self.assertNotIn(b"hunter2", cleaned)
        self.assertNotIn(b"user@example.com", cleaned)
        self.assertIn(b"<redacted>", cleaned)
        self.assertGreaterEqual(count, 3)

    def test_invalid_serial_is_rejected_before_subprocess(self):
        with mock.patch.object(adb, "_run") as run:
            with self.assertRaises(adb.AdbError):
                adb._adb(Path("adb"), "bad serial", "get-state")
            run.assert_not_called()


if __name__ == "__main__":
    unittest.main()
