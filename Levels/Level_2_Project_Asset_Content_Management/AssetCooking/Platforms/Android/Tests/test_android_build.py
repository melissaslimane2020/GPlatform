#!/usr/bin/env python3
"""Unit tests for Android artifact inspection primitives."""
from __future__ import annotations
import hashlib
import json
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
    def _validation_archive(self, root: Path, entries: dict[str, bytes]):
        artifact = root / "release.apk"
        with zipfile.ZipFile(artifact, "w") as archive:
            for name, payload in entries.items():
                archive.writestr(name, payload)
        return artifact

    def test_release_audit_passes_when_layer_payload_and_injection_metadata_are_absent(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            artifact = self._validation_archive(root, {
                "AndroidManifest.xml": b"binary manifest",
                "lib/arm64-v8a/libgplatform_renderer.so": b"native",
            })
            aapt2 = root / "aapt2"
            aapt2.write_text("fixture", encoding="utf-8")
            completed = subprocess.CompletedProcess(
                ["aapt2"], 0, "E: manifest\n  E: application\n", "")
            with zipfile.ZipFile(artifact) as archive, mock.patch.object(build, "_run", return_value=completed):
                report = build._verify_release_validation_exclusion(
                    archive, set(archive.namelist()), kind="apk", artifact=artifact,
                    aapt2=aapt2, bundletool=None, java=None, cwd=root, env={}, timeout=10)
            self.assertEqual(report["status"], "passed")
            self.assertEqual(report["externalInjectionMetadata"], "absent")

    def test_release_audit_rejects_khronos_validation_shared_library(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            artifact = self._validation_archive(root, {
                "lib/arm64-v8a/libVkLayer_khronos_validation.so": b"layer",
            })
            with zipfile.ZipFile(artifact) as archive:
                with self.assertRaisesRegex(build.BuildError, "validation-layer payload"):
                    build._verify_release_validation_exclusion(
                        archive, set(archive.namelist()), kind="apk", artifact=artifact,
                        aapt2=None, bundletool=None, java=None, cwd=root, env={}, timeout=10)

    def test_release_audit_rejects_validation_layer_manifest(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            artifact = self._validation_archive(root, {
                "assets/VkLayer_khronos_validation.json": b'{"layer":"VK_LAYER_KHRONOS_validation"}',
            })
            with zipfile.ZipFile(artifact) as archive:
                with self.assertRaisesRegex(build.BuildError, "validation-layer payload"):
                    build._verify_release_validation_exclusion(
                        archive, set(archive.namelist()), kind="aab", artifact=artifact,
                        aapt2=None, bundletool=None, java=None, cwd=root, env={}, timeout=10)

    def test_release_apk_audit_rejects_external_injection_manifest_metadata(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            artifact = self._validation_archive(root, {"AndroidManifest.xml": b"binary"})
            aapt2 = root / "aapt2"
            aapt2.write_text("fixture", encoding="utf-8")
            output = ('E: meta-data\n  A: android:name="com.android.graphics.injectLayers.enable"\n')
            completed = subprocess.CompletedProcess(["aapt2"], 0, output, "")
            with zipfile.ZipFile(artifact) as archive, mock.patch.object(build, "_run", return_value=completed):
                with self.assertRaisesRegex(build.BuildError, "injection metadata"):
                    build._verify_release_validation_exclusion(
                        archive, set(archive.namelist()), kind="apk", artifact=artifact,
                        aapt2=aapt2, bundletool=None, java=None, cwd=root, env={}, timeout=10)

    def test_release_aab_audit_rejects_external_injection_manifest_metadata(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            artifact = self._validation_archive(root, {
                "base/manifest/AndroidManifest.xml": b"base-protobuf",
                "feature/manifest/AndroidManifest.xml": b"feature-protobuf",
            })
            bundletool = root / "bundletool.jar"
            java = root / "java"
            bundletool.write_text("fixture", encoding="utf-8")
            java.write_text("fixture", encoding="utf-8")
            version = subprocess.CompletedProcess(["bundletool"], 0, "1.18.2", "")
            clean_base = '<manifest xmlns:android="http://schemas.android.com/apk/res/android"><application/></manifest>'
            decoded_xml = ('<manifest xmlns:android="http://schemas.android.com/apk/res/android">'
                           '<application><meta-data android:name="com.android.graphics.injectLayers.enable" '
                           'android:value="true"/></application></manifest>')
            decoded_base = subprocess.CompletedProcess(["bundletool"], 0, clean_base, "")
            decoded_feature = subprocess.CompletedProcess(["bundletool"], 0, decoded_xml, "")
            with zipfile.ZipFile(artifact) as archive, mock.patch.object(build, "_run", side_effect=[version, decoded_base, decoded_feature]):
                with self.assertRaisesRegex(build.BuildError, "injection metadata"):
                    build._verify_release_validation_exclusion(
                        archive, set(archive.namelist()), kind="aab", artifact=artifact,
                        aapt2=None, bundletool=bundletool, java=java,
                        cwd=root, env={"GPLATFORM_ANDROID_BUNDLETOOL_VERSION": "1.18.2"}, timeout=10)

    def test_release_aab_audit_accepts_clean_module_manifests(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            artifact = self._validation_archive(root, {
                "base/manifest/AndroidManifest.xml": b"base-protobuf",
                "feature/manifest/AndroidManifest.xml": b"feature-protobuf",
            })
            bundletool = root / "bundletool.jar"
            java = root / "java"
            bundletool.write_text("fixture", encoding="utf-8")
            java.write_text("fixture", encoding="utf-8")
            version = subprocess.CompletedProcess(["bundletool"], 0, "1.18.2", "")
            decoded_xml = '<manifest xmlns:android="http://schemas.android.com/apk/res/android"><application/></manifest>'
            decoded = subprocess.CompletedProcess(["bundletool"], 0, decoded_xml, "")
            decoded_feature = subprocess.CompletedProcess(["bundletool"], 0, decoded_xml, "")
            with zipfile.ZipFile(artifact) as archive, mock.patch.object(build, "_run", side_effect=[version, decoded, decoded_feature]):
                report = build._verify_release_validation_exclusion(
                    archive, set(archive.namelist()), kind="aab", artifact=artifact,
                    aapt2=None, bundletool=bundletool, java=java,
                    cwd=root, env={"GPLATFORM_ANDROID_BUNDLETOOL_VERSION": "1.18.2"}, timeout=10)
            self.assertEqual(report["manifestAudit"], "bundletool-protobuf-decoded")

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
            output = ("package: name='com.example.game' versionCode='1' versionName='1.0'\n"
                      "sdkVersion:'29'\n"
                      "targetSdkVersion:'36'\n"
                      "uses-permission: name='android.permission.INTERNET'\n")
            completed = subprocess.CompletedProcess(["aapt2"], 0, output, "")
            with mock.patch.object(build, "_run", return_value=completed):
                report = build._verify_apk_manifest_policy(
                    apk, Path("aapt2"), expected_package="com.example.game",
                    expected_permissions=["android.permission.INTERNET"],
                    cwd=Path(temporary), env={}, timeout=10)
            self.assertEqual(report["leastPrivilegePolicy"], "exact-match")
            self.assertEqual(report["versionCode"], 1)
            self.assertEqual(report["versionName"], "1.0")
            self.assertEqual(report["minSdk"], 29)
            self.assertEqual(report["targetSdk"], 36)
            with mock.patch.object(build, "_run", return_value=completed):
                with self.assertRaises(build.BuildError):
                    build._verify_apk_manifest_policy(
                        apk, Path("aapt2"), expected_package="com.example.game",
                        expected_permissions=[], cwd=Path(temporary), env={}, timeout=10)

    def test_debug_profile_and_release_manifest_capabilities_are_distinct(self):
        self.assertTrue(build._variant_requires_debuggable("debug"))
        self.assertFalse(build._variant_requires_debuggable("profile"))
        self.assertFalse(build._variant_requires_debuggable("release"))
        self.assertFalse(build._variant_requires_profileable("debug"))
        self.assertTrue(build._variant_requires_profileable("profile"))
        self.assertFalse(build._variant_requires_profileable("release"))

    def test_profileable_manifest_policy_requires_shell_true(self):
        with tempfile.TemporaryDirectory() as temporary:
            apk = Path(temporary) / "game.apk"
            apk.write_bytes(b"apk")
            badging = subprocess.CompletedProcess(
                ["aapt2"], 0,
                "package: name='com.example.game' versionCode='1' versionName='1.0'\n"
                "sdkVersion:'29'\ntargetSdkVersion:'36'\n", "")
            xmltree = subprocess.CompletedProcess(
                ["aapt2"], 0,
                "E: manifest\n  E: application\n    E: profileable\n"
                "      A: android:shell(0x0101062f)=(type 0x12)0xffffffff\n", "")
            with mock.patch.object(build, "_run", side_effect=[badging, xmltree]):
                report = build._verify_apk_manifest_policy(
                    apk, Path("aapt2"), expected_package="com.example.game",
                    expected_permissions=[], expected_debuggable=False,
                    expected_profileable=True, cwd=Path(temporary), env={}, timeout=10)
            self.assertFalse(report["debuggable"])
            self.assertTrue(report["profileable"])
            missing_profileable = subprocess.CompletedProcess(
                ["aapt2"], 0, "E: manifest\n  E: application\n", "")
            with mock.patch.object(build, "_run", side_effect=[badging, missing_profileable]):
                with self.assertRaisesRegex(build.BuildError, "exactly one <profileable android:shell="):
                    build._verify_apk_manifest_policy(
                        apk, Path("aapt2"), expected_package="com.example.game",
                        expected_permissions=[], expected_debuggable=False,
                        expected_profileable=True, cwd=Path(temporary), env={}, timeout=10)
            with mock.patch.object(build, "_run", side_effect=[badging, missing_profileable]):
                report = build._verify_apk_manifest_policy(
                    apk, Path("aapt2"), expected_package="com.example.game",
                    expected_permissions=[], expected_debuggable=False,
                    expected_profileable=False, cwd=Path(temporary), env={}, timeout=10)
            self.assertFalse(report["profileable"])
            with mock.patch.object(build, "_run", side_effect=[badging, xmltree]):
                with self.assertRaisesRegex(build.BuildError, "must not contain a profileable element"):
                    build._verify_apk_manifest_policy(
                        apk, Path("aapt2"), expected_package="com.example.game",
                        expected_permissions=[], expected_debuggable=False,
                        expected_profileable=False, cwd=Path(temporary), env={}, timeout=10)

    def test_android_variant_application_ids_are_isolated(self):
        self.assertEqual(build._variant_application_id("com.example.game", "debug"),
                         "com.example.game.debug")
        self.assertEqual(build._variant_application_id("com.example.game", "profile"),
                         "com.example.game.profile")
        self.assertEqual(build._variant_application_id("com.example.game", "release"),
                         "com.example.game")

    def test_apk_manifest_policy_enforces_debuggable_flag_by_variant(self):
        with tempfile.TemporaryDirectory() as temporary:
            apk = Path(temporary) / "game.apk"
            apk.write_bytes(b"apk")
            base = ("package: name='com.example.game' versionCode='1' versionName='1.0'\n"
                    "sdkVersion:'29'\n"
                    "targetSdkVersion:'36'\n")
            debug_output = base + "application-debuggable\n"
            debug_result = subprocess.CompletedProcess(["aapt2"], 0, debug_output, "")
            release_result = subprocess.CompletedProcess(["aapt2"], 0, base, "")
            with mock.patch.object(build, "_run", return_value=debug_result):
                report = build._verify_apk_manifest_policy(
                    apk, Path("aapt2"), expected_package="com.example.game",
                    expected_permissions=[], expected_debuggable=True,
                    cwd=Path(temporary), env={}, timeout=10)
            self.assertTrue(report["debuggable"])
            with mock.patch.object(build, "_run", return_value=release_result):
                report = build._verify_apk_manifest_policy(
                    apk, Path("aapt2"), expected_package="com.example.game",
                    expected_permissions=[], expected_debuggable=False,
                    cwd=Path(temporary), env={}, timeout=10)
            self.assertFalse(report["debuggable"])
            with mock.patch.object(build, "_run", return_value=debug_result):
                with self.assertRaisesRegex(build.BuildError, "debuggable flag mismatch"):
                    build._verify_apk_manifest_policy(
                        apk, Path("aapt2"), expected_package="com.example.game",
                        expected_permissions=[], expected_debuggable=False,
                        cwd=Path(temporary), env={}, timeout=10)

    def test_aab_signature_verification_extracts_certificate_fingerprint(self):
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

    def test_agp_output_metadata_resolves_apk_without_filename_guessing(self):
        with tempfile.TemporaryDirectory() as temporary:
            project = Path(temporary)
            output = project / "app/build/outputs/apk/debug"
            output.mkdir(parents=True)
            (output / "app-debug.apk").write_bytes(b"apk")
            (output / "output-metadata.json").write_text(json.dumps({
                "artifactType": {"type": "APK", "kind": "Directory"},
                "variantName": "debug",
                "elements": [{"type": "SINGLE", "filters": [], "outputFile": "app-debug.apk"}]
            }), encoding="utf-8")
            self.assertEqual(build._discover_gradle_artifact(
                project, kind="apk", variant="debug", abi=None), (output / "app-debug.apk").resolve())

    def test_agp_output_metadata_selects_requested_abi(self):
        with tempfile.TemporaryDirectory() as temporary:
            project = Path(temporary)
            output = project / "app/build/outputs/apk/release"
            output.mkdir(parents=True)
            (output / "arm64.apk").write_bytes(b"arm")
            (output / "x64.apk").write_bytes(b"x64")
            (output / "output-metadata.json").write_text(json.dumps({
                "artifactType": {"type": "APK", "kind": "Directory"},
                "variantName": "release",
                "elements": [
                    {"filters": [{"filterType": "ABI", "value": "arm64-v8a"}], "outputFile": "arm64.apk"},
                    {"filters": [{"filterType": "ABI", "value": "x86_64"}], "outputFile": "x64.apk"}
                ]
            }), encoding="utf-8")
            self.assertEqual(build._discover_gradle_artifact(
                project, kind="apk", variant="release", abi="x86_64"), (output / "x64.apk").resolve())

    def test_agp_output_metadata_rejects_ambiguous_outputs(self):
        with tempfile.TemporaryDirectory() as temporary:
            project = Path(temporary)
            output = project / "app/build/outputs/apk/debug"
            output.mkdir(parents=True)
            for name in ("one.apk", "two.apk"):
                (output / name).write_bytes(b"apk")
            (output / "output-metadata.json").write_text(json.dumps({
                "artifactType": {"type": "APK", "kind": "Directory"},
                "variantName": "debug",
                "elements": [{"filters": [], "outputFile": "one.apk"},
                             {"filters": [], "outputFile": "two.apk"}]
            }), encoding="utf-8")
            with self.assertRaises(build.BuildError):
                build._discover_gradle_artifact(project, kind="apk", variant="debug", abi=None)

    def test_agp_output_metadata_rejects_path_traversal(self):
        with tempfile.TemporaryDirectory() as temporary:
            project = Path(temporary)
            output = project / "app/build/outputs/bundle/release"
            output.mkdir(parents=True)
            outside = project / "escape.aab"
            outside.write_bytes(b"bundle")
            (output / "output-metadata.json").write_text(json.dumps({
                "artifactType": {"type": "AAB", "kind": "Directory"},
                "variantName": "release",
                "elements": [{"filters": [], "outputFile": "../../../escape.aab"}]
            }), encoding="utf-8")
            with self.assertRaises(build.BuildError):
                build._discover_gradle_artifact(project, kind="aab", variant="release", abi=None)

    def test_runtime_manifest_content_hashes_are_checked(self):
        with tempfile.TemporaryDirectory() as temporary:
            entries = {
                "assets/gplatform/assets/Textures/texture.bin": b"texture-data",
                "assets/gplatform/project/Project.gproj": b"project-data",
                "assets/gplatform/shaders/basic.spv": b"shader-data",
                "lib/arm64-v8a/libgame.so": b"native-data",
            }
            with zipfile.ZipFile(Path(temporary) / "payload.zip", "w") as archive:
                for name, data in entries.items():
                    archive.writestr(name, data)
            runtime = {
                "assets": {"dependencies": [{
                    "packagedPath": "assets/Textures/texture.bin",
                    "sha256": hashlib.sha256(entries["assets/gplatform/assets/Textures/texture.bin"]).hexdigest(),
                    "sizeBytes": len(entries["assets/gplatform/assets/Textures/texture.bin"])
                }]},
                "contentDocuments": [{
                    "packagedPath": "project/Project.gproj",
                    "sha256": hashlib.sha256(entries["assets/gplatform/project/Project.gproj"]).hexdigest()
                }],
                "shaderArtifacts": [{
                    "path": "shaders/basic.spv",
                    "sha256": hashlib.sha256(entries["assets/gplatform/shaders/basic.spv"]).hexdigest()
                }],
                "nativeLibraries": {"arm64-v8a": [{
                    "name": "libgame.so",
                    "sha256": hashlib.sha256(entries["lib/arm64-v8a/libgame.so"]).hexdigest()
                }]}
            }
            with zipfile.ZipFile(Path(temporary) / "payload.zip") as archive:
                report = build._verify_runtime_content(
                    archive, set(archive.namelist()), runtime,
                    module_prefix="assets/gplatform/", native_prefix="lib/",
                    required_abis={"arm64-v8a"})
            self.assertEqual(report["assets"], 1)
            self.assertEqual(report["contentDocuments"], 1)
            self.assertEqual(report["shaders"], 1)
            self.assertEqual(len(report["nativeLibraries"]), 1)

    def test_runtime_manifest_content_verification_rejects_missing_assets(self):
        with tempfile.TemporaryDirectory() as temporary:
            archive_path = Path(temporary) / "empty.zip"
            with zipfile.ZipFile(archive_path, "w"):
                pass
            runtime = {
                "assets": {"dependencies": [{"packagedPath": "assets/missing.bin", "sha256": "0" * 64}]},
                "contentDocuments": [], "shaderArtifacts": [],
                "nativeLibraries": {"arm64-v8a": [{"name": "libgame.so", "sha256": "0" * 64}]}
            }
            with zipfile.ZipFile(archive_path) as archive:
                with self.assertRaises(build.BuildError):
                    build._verify_runtime_content(
                        archive, set(archive.namelist()), runtime,
                        module_prefix="assets/gplatform/", native_prefix="lib/",
                        required_abis={"arm64-v8a"})

    def test_aab_requires_explicit_bundletool_configuration(self):
        with tempfile.TemporaryDirectory() as temporary:
            project = Path(temporary)
            bundle = project / "game.aab"
            bundle.write_bytes(b"bundle")
            with self.assertRaisesRegex(build.BuildError, "GPLATFORM_ANDROID_BUNDLETOOL"):
                build._build_and_verify_aab_apk_set(
                    bundle, project=project, manifest={}, tools={"java": "java"},
                    env={}, timeout=10)

    def test_bundletool_apk_set_is_created_and_universal_apk_verified(self):
        with tempfile.TemporaryDirectory() as temporary:
            project = Path(temporary)
            bundle = project / "game.aab"
            bundle.write_bytes(b"bundle")
            tool = project / "bundletool.jar"
            tool.write_bytes(b"jar")
            java = project / "java"
            java.write_bytes(b"java")
            def run(command, *, cwd, env, timeout):
                if command[-1] == "version":
                    return subprocess.CompletedProcess(command, 0, "1.0.0", "")
                output = Path(next(item.split("=", 1)[1] for item in command if item.startswith("--output=")))
                output.parent.mkdir(parents=True, exist_ok=True)
                with zipfile.ZipFile(output, "w") as archive:
                    archive.writestr("universal.apk", b"apk-payload")
                return subprocess.CompletedProcess(command, 0, "", "")
            with mock.patch.object(build, "_run", side_effect=run), \\
                 mock.patch.object(build, "inspect_artifact", return_value={"kind": "apk", "sha256": "a" * 64}) as inspect:
                report = build._build_and_verify_aab_apk_set(
                    bundle, project=project, manifest={"android": {}},
                    tools={"java": str(java)}, env={"GPLATFORM_ANDROID_BUNDLETOOL": str(tool), "GPLATFORM_ANDROID_BUNDLETOOL_VERSION": "1.0.0"},
                    timeout=10)
            self.assertEqual(report["status"], "generated-and-verified")
            self.assertEqual(report["bundletool"]["version"], "1.0.0")
            self.assertTrue(Path(report["apkSet"]["path"]).is_file())
            self.assertEqual(report["universalApk"]["kind"], "apk")
            self.assertEqual(inspect.call_args.kwargs["kind"], "apk")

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
