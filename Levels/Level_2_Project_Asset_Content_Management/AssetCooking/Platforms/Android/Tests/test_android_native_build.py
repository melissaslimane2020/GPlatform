from __future__ import annotations

import hashlib
import struct
import tempfile
import unittest
from pathlib import Path
from unittest import mock
import subprocess
import sys

MODULE_DIR = Path(__file__).resolve().parents[1] / "Exporter" / "python"
sys.path.insert(0, str(MODULE_DIR))
import gplatform_android_native_build as native
import compose_android_export_manifest as composer


def elf64(machine: int, alignment: int = 16384) -> bytes:
    header = bytearray(64)
    header[:7] = b"\x7fELF" + bytes((2, 1, 1))
    struct.pack_into("<H", header, 18, machine)
    struct.pack_into("<Q", header, 32, 64)
    struct.pack_into("<HH", header, 54, 56, 1)
    program = struct.pack("<IIQQQQQQ", 1, 5, 0, 0, 0, 0, 0, alignment)
    return bytes(header) + program


class AndroidNativeBuildTests(unittest.TestCase):
    def test_elf_machine_matches_supported_android_abis(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "libsample.so"
            path.write_bytes(elf64(183))
            self.assertEqual(native._elf_machine(path), 183)
            path.write_bytes(elf64(62))
            self.assertEqual(native._elf_machine(path), 62)

    def test_rejects_wrong_elf_machine_for_selected_abi(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "libsample.so"
            path.write_bytes(elf64(62))
            with self.assertRaises(native.NativeBuildError):
                native.require(native._elf_machine(path) == native.SUPPORTED_ABIS["arm64-v8a"],
                               "ABI mismatch")

    def test_rejects_elf_without_16k_load_alignment(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "libsample.so"
            path.write_bytes(elf64(183, 4096))
            from gplatform_android_build import _elf_load_alignment
            self.assertEqual(_elf_load_alignment(path), [4096])
            self.assertFalse(all(value >= 16384 for value in _elf_load_alignment(path)))

    def test_rejects_unsupported_abi_before_invoking_toolchain(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "CMakeLists.txt").write_text("project(test)", encoding="utf-8")
            with self.assertRaises(native.NativeBuildError):
                native.build(root, root / "out", abis=["armeabi-v7a"], variant="debug",
                             min_sdk=29, miniaudio_include=root, timeout=1)

    def test_rejects_profile_min_sdk_that_differs_from_lock(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "CMakeLists.txt").write_text("project(test)", encoding="utf-8")
            with self.assertRaises(native.NativeBuildError):
                native.build(root, root / "out", abis=["arm64-v8a"], variant="debug",
                             min_sdk=28, miniaudio_include=root, timeout=1)

    def test_builds_each_abi_in_an_isolated_cache_and_emits_hashed_artifacts(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "source"
            root.mkdir()
            (root / "CMakeLists.txt").write_text("project(test)", encoding="utf-8")
            include = root / "miniaudio"
            include.mkdir()
            (include / "miniaudio.h").write_text("/* fixture */", encoding="utf-8")
            ndk = root / "ndk"
            (ndk / "build/cmake").mkdir(parents=True)
            (ndk / "build/cmake/android.toolchain.cmake").write_text("# fixture", encoding="utf-8")
            from gplatform_android_toolchain import load_lock
            (ndk / "source.properties").write_text(
                "Pkg.Revision = " + load_lock()["ndk"]["version"] + "\n", encoding="utf-8")
            cmake = root / "cmake/bin/cmake"
            cmake.parent.mkdir(parents=True)
            cmake.write_text("", encoding="utf-8")
            ninja = cmake.parent / "ninja"
            ninja.write_text("", encoding="utf-8")
            output = Path(temporary) / "native"
            fake_report = {"components": [
                {"name": "android-ndk", "status": "compatible", "resolvedPath": str(ndk)},
                {"name": "android-ndk-toolchain", "status": "compatible", "resolvedPath": str(ndk)},
                {"name": "cmake", "status": "compatible", "resolvedPath": str(cmake)},
            ]}

            configure_commands = []
            def fake_checked(command, *, cwd, timeout, label, log):
                if "--build" in command:
                    build_dir = Path(command[2])
                    for target, filename, role, owner in native.TARGETS:
                        abi = next(abi for abi in native.SUPPORTED_ABIS if abi in str(build_dir))
                        destination = build_dir / target / filename
                        destination.parent.mkdir(parents=True, exist_ok=True)
                        destination.write_bytes(elf64(native.SUPPORTED_ABIS[abi]))
                else:
                    configure_commands.append(command)
                log.parent.mkdir(parents=True, exist_ok=True)
                log.write_text("fixture success", encoding="utf-8")
                return "fixture success"

            git_results = [
                subprocess.CompletedProcess(["git", "rev-parse", "HEAD"], 0, "a" * 40 + "\n", ""),
                subprocess.CompletedProcess(["git", "status", "--porcelain"], 0, "", ""),
            ]
            with mock.patch.object(native, "_resolve_tools", return_value=(cmake, ndk, ninja, fake_report)), \
                 mock.patch.object(native, "_run", side_effect=git_results), \
                 mock.patch.object(native, "_checked", side_effect=fake_checked):
                report = native.build(root, output, abis=["arm64-v8a", "x86_64"],
                                      variant="debug", min_sdk=29, miniaudio_include=include, timeout=10)

            self.assertEqual(report["status"], "built")
            self.assertEqual(report["abis"], ["arm64-v8a", "x86_64"])
            self.assertEqual(report["toolchain"]["sourcePathMapping"],
                             {"sourceRoot": ".", "method": "-ffile-prefix-map"})
            self.assertEqual(len(configure_commands), 2)
            for command in configure_commands:
                self.assertIn(f"-DCMAKE_C_FLAGS=-ffile-prefix-map={root.as_posix()}=.", command)
                self.assertIn(f"-DCMAKE_CXX_FLAGS=-ffile-prefix-map={root.as_posix()}=.", command)
            for abi, machine in native.SUPPORTED_ABIS.items():
                records = report["nativeLibraries"][abi]
                self.assertEqual({item["role"] for item in records}, {"renderer", "audio"})
                for item in records:
                    artifact = output / item["path"]
                    self.assertTrue(artifact.is_file())
                    self.assertEqual(hashlib.sha256(artifact.read_bytes()).hexdigest(), item["sha256"])
                    self.assertEqual(item["elfMachine"], machine)
                    self.assertTrue(item["pageSize16kValidated"])
            self.assertTrue((output / "gplatform-native-build-manifest.json").is_file())
            self.assertFalse((output / ".cmake/arm64-v8a/debug").exists())


    def test_failed_native_build_preserves_logs_and_keeps_output_unpublished(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "source"
            root.mkdir()
            (root / "CMakeLists.txt").write_text("project(test)", encoding="utf-8")
            include = root / "miniaudio"
            include.mkdir()
            (include / "miniaudio.h").write_text("/* fixture */", encoding="utf-8")
            ndk = root / "ndk"
            (ndk / "source.properties").parent.mkdir(parents=True)
            from gplatform_android_toolchain import load_lock
            (ndk / "source.properties").write_text(
                "Pkg.Revision = " + load_lock()["ndk"]["version"] + "\\n", encoding="utf-8")
            cmake = root / "cmake"
            cmake.write_text("", encoding="utf-8")
            ninja = root / "ninja"
            ninja.write_text("", encoding="utf-8")
            output = Path(temporary) / "native"
            output.mkdir()
            fake_report = {"components": []}
            git_results = [
                subprocess.CompletedProcess(["git", "rev-parse", "HEAD"], 0, "b" * 40 + "\\n", ""),
                subprocess.CompletedProcess(["git", "status", "--porcelain"], 0, "", ""),
            ]

            def failed_configure(command, *, cwd, timeout, label, log):
                log.parent.mkdir(parents=True, exist_ok=True)
                log.write_text("intentional configure failure", encoding="utf-8")
                raise native.NativeBuildError("configure failed")

            with mock.patch.object(native, "_resolve_tools", return_value=(cmake, ndk, ninja, fake_report)), \
                 mock.patch.object(native, "_run", side_effect=git_results), \
                 mock.patch.object(native, "_checked", side_effect=failed_configure):
                with self.assertRaises(native.NativeBuildError):
                    native.build(root, output, abis=["arm64-v8a"], variant="debug",
                                 min_sdk=29, miniaudio_include=include, timeout=10)

            self.assertEqual(list(output.iterdir()), [])
            failed_roots = list(Path(temporary).glob("native.failed-logs-*"))
            self.assertEqual(len(failed_roots), 1)
            self.assertTrue((failed_roots[0] / "logs/arm64-v8a-configure.log").is_file())


class AndroidNativeManifestCompositionTests(unittest.TestCase):
    def test_composer_merges_cmake_renderer_and_audio_artifacts(self):
        with tempfile.TemporaryDirectory() as temporary:
            workspace = Path(temporary)
            assets = workspace / "assets"
            native_root = workspace / "native"
            shaders = workspace / "shaders"
            for folder in (assets / "Scenes", assets / "Timelines", native_root / "arm64-v8a", shaders):
                folder.mkdir(parents=True, exist_ok=True)
            (assets / "Project.gproj").write_text("project", encoding="utf-8")
            (assets / "Scenes/main.gscene").write_text("scene", encoding="utf-8")
            (assets / "Timelines/main.gtimeline").write_text("timeline", encoding="utf-8")
            project = {"schema": "gplatform.export-manifest.v1", "projectId": "p1",
                       "projectName": "Native composition fixture", "package": "fixture.gpack",
                       "dependencies": []}
            (assets / "GPlatformExportManifest.json").write_text(
                __import__("json").dumps(project), encoding="utf-8")
            runtime = native_root / "arm64-v8a/libruntime.so"
            runtime.write_bytes(elf64(183))
            runtime_record = {"artifactId": "runtime-core", "name": runtime.name,
                              "path": "arm64-v8a/libruntime.so",
                              "sha256": hashlib.sha256(runtime.read_bytes()).hexdigest(),
                              "sizeBytes": runtime.stat().st_size, "role": "runtime", "ownerLevel": 6}
            built = []
            for role, name, owner, target in (
                ("renderer", "libgplatform_renderer.so", 5, "GPlatformAndroidGraphicsBackend"),
                ("audio", "libgplatform_audio.so", 7, "GPlatformAndroidAudio"),
            ):
                artifact = native_root / "arm64-v8a" / name
                artifact.write_bytes(elf64(183))
                built.append({"artifactId": f"gplatform-{role}", "name": name,
                              "path": f"arm64-v8a/{name}",
                              "sha256": hashlib.sha256(artifact.read_bytes()).hexdigest(),
                              "sizeBytes": artifact.stat().st_size, "role": role,
                              "ownerLevel": owner, "cmakeTarget": target})
            native_report = {"schema": "gplatform.android-native-build.v1", "status": "built",
                             "sourceRevision": "a" * 40, "variant": "debug", "minSdk": 29,
                             "abis": ["arm64-v8a"],
                             "toolchain": {"ndk": "28.2.13676358", "cmake": "3.31.6"},
                             "nativeLibraries": {"arm64-v8a": built}}
            (native_root / "gplatform-native-build-manifest.json").write_text(
                __import__("json").dumps(native_report), encoding="utf-8")
            profile = {
                "schema": "gplatform.android-profile.v1", "exportId": "e1",
                "projectVersion": "1.0.0", "entrySceneId": "scene1",
                "runtime": {"apiVersion": "1.0"},
                "renderer": {"backend": "vulkan", "requiredCapabilities": []},
                "android": {"applicationId": "com.example.fixture", "abis": ["arm64-v8a"],
                            "sdkPolicy": {"minSdk": 29, "targetSdk": 36, "compileSdk": 36},
                            "toolchain": {"jdk": "17", "gradle": "9.6.0", "agp": "9.4.0",
                                          "ndk": "28.2.13676358", "cmake": "3.31.6"}},
                "build": {"variant": "debug", "signingPolicy": "debug"},
                "nativeArtifactsRoot": "native", "shaderArtifactsRoot": "shaders",
                "nativeBuild": {"enabled": True},
                "nativeLibraries": {"arm64-v8a": [runtime_record]},
                "shaderArtifacts": [],
                "integration": {
                    "level2": {"exporterVersion": "1.0.0"},
                    "level5": {"rendererBackend": "vulkan", "rendererArtifactIds": []},
                    "level6": {"runtimeApiVersion": "1.0", "hostContractVersion": "1.0",
                               "runtimeArtifactIds": ["runtime-core"]},
                    "level7": {"audioArtifactIds": []},
                    "level10": {"requestId": "request1"},
                },
            }
            project_path = workspace / "ProjectExport.json"
            project_path.write_text(__import__("json").dumps(project), encoding="utf-8")
            profile_path = workspace / "android-profile.json"
            profile_path.write_text(__import__("json").dumps(profile), encoding="utf-8")
            output = workspace / "android-export.json"
            manifest = composer.compose(project_path, profile_path, assets, output)
            records = manifest["nativeLibraries"]["arm64-v8a"]
            self.assertEqual({record["role"] for record in records},
                             {"runtime", "renderer", "audio"})
            self.assertEqual(manifest["integration"]["level5"]["rendererArtifactIds"],
                             ["gplatform-renderer"])
            self.assertEqual(manifest["integration"]["level7"]["audioArtifactIds"],
                             ["gplatform-audio"])


class AndroidNativeGraphTests(unittest.TestCase):
    def test_android_native_graph_builds_and_exports_level6_localization(self):
        android_root = Path(__file__).resolve().parents[1]
        graph = (android_root / "BuildSystem/CMake/GPlatformAndroidNative/CMakeLists.txt").read_text(
            encoding="utf-8")
        localization_path = (
            "${PROJECT_SOURCE_DIR}/Levels/Level_6_Game_Runtime_and_Execution/LocalizationRuntime")
        self.assertIn(localization_path, graph)
        self.assertIn("GPlatformLocalizationRuntime", graph)
        native_interface = graph.split("add_library(GPlatformAndroidNative INTERFACE)", 1)[1]
        self.assertIn("GPlatformLocalizationRuntime)", native_interface)
        artifact_target = graph.split("add_custom_target(GPlatformAndroidNativeArtifacts", 1)[1]
        self.assertIn("GPlatformLocalizationRuntime)", artifact_target)

if __name__ == "__main__":
    unittest.main(verbosity=2)
