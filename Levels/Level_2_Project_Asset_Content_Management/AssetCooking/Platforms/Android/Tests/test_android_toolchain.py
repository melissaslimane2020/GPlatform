#!/usr/bin/env python3
"""Deterministic tests for the Android toolchain lock and read-only resolver."""
from __future__ import annotations
import json
import sys
import tempfile
import unittest
import hashlib
import zipfile
from pathlib import Path
from unittest import mock

EXPORTER = Path(__file__).resolve().parents[1] / "Exporter" / "python"
sys.path.insert(0, str(EXPORTER))
import gplatform_android_toolchain as resolver


class AndroidToolchainTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.sdk = self.root / "sdk"
        self.project = self.root / "generated"
        self.project.mkdir()
        platform_dir = self.sdk / "platforms/android-36"
        platform_dir.mkdir(parents=True)
        (platform_dir / "android.jar").write_bytes(b"android platform stub")
        build_tools = self.sdk / "build-tools/36.0.0"
        build_tools.mkdir(parents=True)
        (build_tools / "source.properties").write_text("Pkg.Revision = 36.0.0\n", encoding="utf-8")
        (build_tools / "lib").mkdir()
        (build_tools / "lib/apksigner.jar").write_bytes(b"apksigner test JAR")
        for tool in ("aapt2", "zipalign", "apksigner", "aapt2.exe", "zipalign.exe", "apksigner.bat"):
            path = build_tools / tool
            path.write_text("test tool")
            if sys.platform != "win32" and path.suffix == "":
                path.chmod(0o755)
        (self.sdk / "platform-tools").mkdir()
        (self.sdk / "platform-tools/adb").write_text("test executable")
        (self.sdk / "platform-tools/adb.exe").write_text("test executable")
        if sys.platform != "win32":
            (self.sdk / "platform-tools/adb").chmod(0o755)
        (self.sdk / "cmdline-tools/latest/bin").mkdir(parents=True)
        (self.sdk / "cmdline-tools/latest/bin/sdkmanager").write_text("test executable")
        (self.sdk / "cmdline-tools/latest/bin/sdkmanager.bat").write_text("@echo off")
        (self.sdk / "cmdline-tools/latest/source.properties").write_text("Pkg.Revision = 19.0.0\n")
        ndk = self.sdk / "ndk/28.2.13676358"
        ndk.mkdir(parents=True)
        (ndk / "source.properties").write_text("Pkg.Revision = 28.2.13676358\n")
        prebuilt = ndk / "toolchains/llvm/prebuilt" / resolver._ndk_host_tags(resolver._host())[0]
        (prebuilt / "bin").mkdir(parents=True)
        for tool in ("clang", "clang++", "ld.lld"):
            (prebuilt / "bin" / (tool + (".exe" if resolver._host()["os"] == "windows" else ""))).write_text("test NDK tool")
        lldb_launcher = "lldb.exe" if resolver._host()["os"] == "windows" else "lldb.sh"
        lldb_path = prebuilt / "bin" / lldb_launcher
        lldb_path.write_text("test LLDB launcher")
        if resolver._host()["os"] != "windows":
            lldb_path.chmod(0o755)
        for server_arch in ("aarch64", "x86_64"):
            server = prebuilt / "lib/clang/19/lib/linux" / server_arch / "lldb-server"
            server.parent.mkdir(parents=True, exist_ok=True)
            server.write_text("test lldb-server")
        (ndk / ("ndk-stack.cmd" if resolver._host()["os"] == "windows" else "ndk-stack")).write_text("test ndk-stack")
        (prebuilt / "sysroot/usr/include").mkdir(parents=True)
        (ndk / "build/cmake").mkdir(parents=True)
        (ndk / "build/cmake/android.toolchain.cmake").write_text("# NDK toolchain fixture\n")
        cmake = self.sdk / "cmake/3.31.6/bin"
        cmake.mkdir(parents=True)
        (cmake / "cmake").write_text("test executable")
        (cmake / "cmake.exe").write_text("test executable")
        java = self.root / "jdk/bin"
        java.mkdir(parents=True)
        (java / "java").write_text("test executable")
        (java / "java.exe").write_text("test executable")
        for tool in ("javac", "jar", "javadoc", "jarsigner", "keytool"):
            (java / tool).write_text("test JDK tool")
            (java / (tool + ".exe")).write_text("test JDK tool")
        (self.project / "local.properties").write_text("sdk.dir=" + str(self.sdk).replace("\\", "\\\\") + "\n")
        wrapper = self.project / "gradle/wrapper"
        wrapper.mkdir(parents=True)
        (self.project / "gradle/gradle-daemon-jvm.properties").write_text("toolchainVersion=17\ntoolchainVendor=ADOPTIUM\n", encoding="utf-8")
        jar_path = wrapper / "gradle-wrapper.jar"
        with zipfile.ZipFile(jar_path, "w") as archive:
            archive.writestr("org/gradle/wrapper/GradleWrapperMain.class", b"test fixture only")
        lock_path = EXPORTER.parent / "toolchain/android-toolchain.lock.json"
        self.lock = json.loads(lock_path.read_text(encoding="utf-8"))
        self.lock["gradle"]["wrapperJarSha256"] = hashlib.sha256(jar_path.read_bytes()).hexdigest()
        self.lock_path = self.root / "android-toolchain.lock.json"
        self.lock_path.write_text(json.dumps(self.lock), encoding="utf-8")
        (wrapper / "gradle-wrapper.properties").write_text(
            "distributionUrl=https\\://services.gradle.org/distributions/gradle-9.6.0-bin.zip\n"
            f"distributionSha256Sum={self.lock['gradle']['distributionSha256Sum']}\n"
        )
        (self.project / "gradlew").write_text("test wrapper")
        (self.project / "gradlew.bat").write_text("@echo off")
        if sys.platform != "win32":
            (self.project / "gradlew").chmod(0o755)
        (self.project / "settings.gradle.kts").write_text(
            "pluginManagement {\n    repositories {\n        google()\n    }\n}\n"
            "dependencyResolutionManagement {\n"
            "    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)\n"
            "    repositories {\n        google()\n        mavenCentral()\n    }\n}\n"
        )
        (self.project / "build.gradle.kts").write_text(
            'plugins { id("com.android.application") version "9.4.0" apply false }\n'
        )
        (self.project / "app").mkdir()
        (self.project / "app/build.gradle.kts").write_text(
            'plugins { id("com.android.application") }\n'
            'dependencies { implementation("androidx.games:games-activity:4.4.2") }\n'
        )
        studio_root = self.root / "AndroidStudio"
        (studio_root / "bin").mkdir(parents=True)
        self.studio = studio_root / "bin/studio"
        self.studio.write_text("test IDE executable")
        (studio_root / "bin/studio64.exe").write_text("test IDE executable")
        (studio_root / "product-info.json").write_text(json.dumps({
            "version": "2026.1.4", "buildNumber": "AI-261.0000"
        }))
        alternate_sdk = self.root / "alternate-sdk"
        alternate_sdk.mkdir()
        self.env = {
            "ANDROID_STUDIO": str(studio_root),
            "JAVA_HOME": str(self.root / "jdk"),
            "ANDROID_SDK_ROOT": str(alternate_sdk),
        }

    def tearDown(self):
        self.temp.cleanup()

    def fake_run_version(self, command, patterns, timeout=12):
        command = Path(command[0]).stem
        if command == "adb":
            return "35.0.2"
        if command == "cmake":
            return "3.31.6"
        if command in ("lldb", "lldb.sh"):
            return "lldb version 19.1.0"
        if command == "javac":
            return "17.0.13"
        if "java.vendor" in patterns[0]:
            return "Eclipse Adoptium"
        if "os.arch" in patterns[0]:
            return "aarch64" if resolver._host()["architecture"] == "aarch64" else "amd64"
        return None

    def test_locked_stack_is_coherent(self):
        lock = resolver.load_lock()
        self.assertEqual(lock["agp"]["version"], "9.4.0")
        self.assertEqual(lock["gradle"]["version"], "9.6.0")
        self.assertEqual(lock["gradle"]["minimumForAgp"], "9.6.0")
        self.assertEqual(lock["jdk"]["version"], "17")
        self.assertEqual(lock["jdk"]["runtime"]["featureVersion"], 17)
        self.assertTrue(lock["jdk"]["runtime"]["daemonJvmCriteriaRequired"])
        self.assertEqual(lock["jdk"]["runtime"]["vendorPolicy"], "ADOPTIUM")
        self.assertEqual(lock["jdk"]["javaCompiler"]["featureVersion"], 17)
        self.assertEqual(lock["ndk"]["version"], "28.2.13676358")
        self.assertEqual(lock["cmake"]["version"], "3.31.6")
        self.assertEqual(lock["sdk"]["buildTools"], "36.0.0")
        self.assertEqual(lock["admob"]["gmaNextGenSdk"], "1.7.0")
        self.assertEqual(lock["admob"]["umpSdk"], "4.0.0")
        self.assertEqual(lock["repositories"]["pluginManagement"], ["google"])
        self.assertEqual(lock["repositories"]["dependencyResolutionManagement"], ["google", "mavenCentral"])
        self.assertEqual(lock["androidStudio"]["maximumVersion"], "2026.2.3")
        self.assertEqual(lock["androidStudio"]["agpCompatibility"]["minimum"], "7.1.0")
        self.assertEqual(lock["androidStudio"]["agpCompatibility"]["maximum"], "9.4.x")
        self.assertEqual(lock["supportedHostPlatforms"], [
            "windows-x86_64", "macos-x86_64", "macos-aarch64", "linux-x86_64"
        ])
        self.assertEqual(resolver._ndk_host_tags({"os": "macos", "architecture": "aarch64"}), ("darwin-x86_64",))
        self.assertEqual(resolver._ndk_host_tags({"os": "linux", "architecture": "aarch64"}), ())
        self.assertEqual(resolver._ndk_host_tags({"os": "windows", "architecture": "aarch64"}), ())
        self.assertTrue(resolver._within_version_range("9.4.7", "9.4.0", "9.4.x"))
        self.assertFalse(resolver._within_version_range("9.5.0", "9.4.0", "9.4.x"))
        self.assertGreaterEqual(
            resolver._version_tuple(lock["androidStudio"]["minimumVersion"]),
            (2026, 1, 4),
        )

    def test_legacy_v1_toolchain_lock_without_admob_remains_valid(self):
        legacy = dict(self.lock)
        legacy.pop("admob", None)
        legacy_path = self.root / "legacy-android-toolchain.lock.json"
        legacy_path.write_text(json.dumps(legacy), encoding="utf-8")
        loaded = resolver.load_lock(legacy_path)
        self.assertNotIn("admob", loaded)

    def test_lock_rejects_unapproved_gradle_plugin_repository(self):
        self.lock["repositories"]["pluginManagement"].append("gradlePluginPortal")
        self.lock_path.write_text(json.dumps(self.lock), encoding="utf-8")
        with self.assertRaisesRegex(resolver.ToolchainError, "plugin repositories"):
            resolver.load_lock(self.lock_path)

    def test_local_properties_and_exact_toolchain_are_resolved(self):
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        self.assertTrue(report["ready"], report)
        self.assertEqual(report["androidSdk"]["resolutionSource"], f"local.properties:{self.project / 'local.properties'}")
        components = {item["name"]: item for item in report["components"]}
        for name in ("host-platform", "android-studio", "android-sdk-platform",
                     "android-sdk-build-tools", "android-platform-tools",
                     "android-command-line-tools", "android-ndk", "android-ndk-toolchain", "cmake",
                     "gradle-jdk", "java-compiler-and-jdk-tools", "gradle-daemon-jvm-criteria",
                     "gradle-wrapper", "android-gradle-plugin",
                     "android-gradle-repository-policy", "android-application-plugin-wiring",
                     "android-sdk-root", "android-game-activity"):
            self.assertEqual(components[name]["status"], "compatible", components[name])
        self.assertEqual(components["android-studio"]["detectedVersion"], "2026.1.4")
        self.assertEqual(components["android-command-line-tools"]["detectedVersion"], "19.0.0")
        self.assertEqual(components["gradle-jdk"]["resolutionSource"], "environment:JAVA_HOME")
        self.assertEqual(components["gradle-jdk"]["vendor"], "Eclipse Adoptium")
        self.assertEqual(components["gradle-jdk"]["jdkArchitecture"], "aarch64" if resolver._host()["architecture"] == "aarch64" else "amd64")
        self.assertEqual(components["java-compiler-and-jdk-tools"]["detectedVersion"], "17.0.13")
        self.assertEqual(components["gradle-daemon-jvm-criteria"]["detectedVersion"], "17")
        self.assertEqual(components["gradle-daemon-jvm-criteria"]["vendor"], "ADOPTIUM")
        self.assertEqual(components["gradle-wrapper"]["detectedVersion"], "9.6.0")
        self.assertEqual(components["android-gradle-plugin"]["detectedVersion"], "9.4.0")
        report_schema_path = EXPORTER.parent / "schema/gplatform-android-toolchain-report.v1.schema.json"
        report_schema = json.loads(report_schema_path.read_text(encoding="utf-8"))
        self.assertEqual(report_schema["properties"]["schema"]["const"], report["schema"])
        self.assertTrue(set(report_schema["required"]).issubset(report))
        component_required = set(report_schema["properties"]["components"]["items"]["required"])
        self.assertTrue(all(component_required.issubset(item) for item in report["components"]))
        self.assertEqual(components["android-game-activity"]["detectedVersion"], "4.4.2")
        self.assertEqual(components["android-sdk-root"]["status"], "compatible")
        self.assertEqual(components["gradle-wrapper"]["hostOS"], resolver._host()["os"])

    def test_unapproved_jdk_vendor_is_rejected(self):
        with mock.patch.object(resolver, "_run_version", side_effect=lambda command, patterns, timeout=12:
                               "Oracle Corporation" if "java.vendor" in patterns[0] else
                               self.fake_run_version(command, patterns, timeout)), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        component = next(x for x in report["components"] if x["name"] == "gradle-jdk")
        self.assertEqual(component["status"], "incompatible")
        self.assertEqual(component["vendor"], "Oracle Corporation")
        self.assertFalse(report["ready"])

    def test_jdk_architecture_must_match_host_architecture(self):
        with mock.patch.object(resolver, "_run_version", side_effect=lambda command, patterns, timeout=12:
                               "Eclipse Adoptium" if "java.vendor" in patterns[0] else
                               ("aarch64" if resolver._host()["architecture"] != "aarch64" else "amd64")
                               if "os.arch" in patterns[0] else self.fake_run_version(command, patterns, timeout)), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        component = next(x for x in report["components"] if x["name"] == "gradle-jdk")
        self.assertEqual(component["status"], "incompatible")
        self.assertFalse(report["ready"])

    def test_missing_javac_makes_runtime_jdk_incomplete(self):
        suffix = ".exe" if resolver._host()["os"] == "windows" else ""
        (self.root / "jdk/bin" / ("javac" + suffix)).unlink()
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        component = next(x for x in report["components"] if x["name"] == "java-compiler-and-jdk-tools")
        self.assertEqual(component["status"], "missing")
        self.assertIn("javac", component["remediation"])

    def test_invalid_explicit_java_home_does_not_fall_back_to_path(self):
        invalid = self.root / "missing-jdk"
        env = dict(self.env, JAVA_HOME=str(invalid))
        with mock.patch.object(resolver, "shutil") as shutil_mock:
            shutil_mock.which.return_value = str(self.root / "jdk/bin/java")
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=env)
        component = next(x for x in report["components"] if x["name"] == "gradle-jdk")
        self.assertEqual(component["resolvedPath"], str(invalid))
        self.assertEqual(component["resolutionSource"], "environment:JAVA_HOME")
        self.assertEqual(component["status"], "missing")

    def test_wrong_gradle_daemon_jvm_criteria_is_rejected(self):
        criteria = self.project / "gradle/gradle-daemon-jvm.properties"
        criteria.write_text("toolchainVersion=21\n", encoding="utf-8")
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        component = next(x for x in report["components"] if x["name"] == "gradle-daemon-jvm-criteria")
        self.assertEqual(component["status"], "incompatible")
        self.assertFalse(report["ready"])

    def test_missing_gradle_daemon_jvm_criteria_is_reported_not_crashed(self):
        (self.project / "gradle/gradle-daemon-jvm.properties").unlink()
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        component = next(x for x in report["components"] if x["name"] == "gradle-daemon-jvm-criteria")
        self.assertEqual(component["status"], "missing")
        self.assertFalse(report["ready"])

    def test_daemon_jvm_criteria_rejects_wrong_vendor(self):
        criteria = self.project / "gradle/gradle-daemon-jvm.properties"
        criteria.write_text("toolchainVersion=17\ntoolchainVendor=ORACLE\n", encoding="utf-8")
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        component = next(x for x in report["components"] if x["name"] == "gradle-daemon-jvm-criteria")
        self.assertEqual(component["status"], "incompatible")

    def test_daemon_jvm_criteria_rejects_implicit_download_urls(self):
        criteria = self.project / "gradle/gradle-daemon-jvm.properties"
        criteria.write_text("toolchainVersion=17\ntoolchainUrl.LINUX.X86_64=https\\://example.invalid/jdk\n", encoding="utf-8")
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        component = next(x for x in report["components"] if x["name"] == "gradle-daemon-jvm-criteria")
        self.assertEqual(component["status"], "incompatible")

    def test_unapproved_plugin_repository_is_rejected(self):
        settings = self.project / "settings.gradle.kts"
        settings.write_text(settings.read_text().replace("google()", "google()\n        gradlePluginPortal()", 1))
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        components = {item["name"]: item for item in report["components"]}
        self.assertEqual(components["android-gradle-repository-policy"]["status"], "incompatible")
        self.assertEqual(components["android-gradle-plugin"]["status"], "incompatible")
        self.assertFalse(report["ready"])

    def test_module_cannot_redeclare_android_plugin_version(self):
        app_build = self.project / "app/build.gradle.kts"
        app_build.write_text('plugins { id("com.android.application") version "9.4.0" }\n')
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        component = next(x for x in report["components"] if x["name"] == "android-application-plugin-wiring")
        self.assertEqual(component["status"], "incompatible")
        self.assertFalse(report["ready"])

    def test_wrong_wrapper_version_is_incompatible(self):
        props = self.project / "gradle/wrapper/gradle-wrapper.properties"
        props.write_text("distributionUrl=https\\://services.gradle.org/distributions/gradle-9.5.0-bin.zip\n")
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        wrapper = next(x for x in report["components"] if x["name"] == "gradle-wrapper")
        self.assertEqual(wrapper["status"], "incompatible")
        self.assertFalse(report["ready"])

    def test_wrapper_jar_tampering_is_incompatible(self):
        jar = self.project / "gradle/wrapper/gradle-wrapper.jar"
        with zipfile.ZipFile(jar, "w") as archive:
            archive.writestr("org/gradle/wrapper/GradleWrapperMain.class", b"tampered fixture")
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        wrapper = next(x for x in report["components"] if x["name"] == "gradle-wrapper")
        self.assertEqual(wrapper["status"], "incompatible")
        self.assertIn("SHA-256", wrapper["remediation"])

    def test_missing_or_wrong_distribution_checksum_is_incompatible(self):
        props = self.project / "gradle/wrapper/gradle-wrapper.properties"
        props.write_text(props.read_text().replace(self.lock["gradle"]["distributionSha256Sum"], "0" * 64))
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        wrapper = next(x for x in report["components"] if x["name"] == "gradle-wrapper")
        self.assertEqual(wrapper["status"], "incompatible")
        self.assertIn("distributionSha256Sum", wrapper["remediation"])

    def test_android_studio_and_emulator_are_optional_for_cli(self):
        env = {"JAVA_HOME": str(self.root / "jdk"), "ANDROID_SDK_ROOT": str(self.sdk)}
        with mock.patch.object(resolver, "_studio_candidates", return_value=[]), \
             mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=env)
        components = {item["name"]: item for item in report["components"]}
        self.assertEqual(components["android-studio"]["status"], "missing")
        self.assertFalse(components["android-studio"]["required"])
        self.assertFalse(components["android-emulator"]["required"])
        self.assertTrue(report["ready"])

    def test_environment_ndk_path_is_validated_not_trusted(self):
        wrong = self.root / "wrong-ndk"
        wrong.mkdir()
        (wrong / "source.properties").write_text("Pkg.Revision = 27.0.0\n")
        (wrong / "toolchains/llvm").mkdir(parents=True)
        env = dict(self.env, ANDROID_NDK_HOME=str(wrong))
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=env)
        ndk = next(x for x in report["components"] if x["name"] == "android-ndk")
        self.assertEqual(ndk["status"], "incompatible")
        self.assertEqual(ndk["detectedVersion"], "27.0.0")
        self.assertIn("ANDROID_NDK_HOME", ndk["resolutionSource"])
        self.assertFalse(report["ready"])

    def test_missing_ndk_compiler_is_incompatible_even_when_revision_matches(self):
        prebuilt = self.sdk / "ndk/28.2.13676358/toolchains/llvm/prebuilt" / resolver._ndk_host_tags(resolver._host())[0]
        compiler = prebuilt / "bin" / ("clang++" + (".exe" if resolver._host()["os"] == "windows" else ""))
        compiler.unlink()
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version):
            with mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
                report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        components = {item["name"]: item for item in report["components"]}
        self.assertEqual(components["android-ndk"]["status"], "compatible")
        self.assertEqual(components["android-ndk-toolchain"]["status"], "incompatible")
        self.assertFalse(report["ready"])

    def test_explicit_ndk_environment_override_is_selected_and_version_checked(self):
        explicit = self.root / "explicit-ndk"
        explicit.mkdir()
        (explicit / "source.properties").write_text("Pkg.Revision = 28.2.13676358\n")
        prebuilt = explicit / "toolchains/llvm/prebuilt" / resolver._ndk_host_tags(resolver._host())[0]
        (prebuilt / "bin").mkdir(parents=True)
        for tool in ("clang", "clang++", "ld.lld"):
            (prebuilt / "bin" / (tool + (".exe" if resolver._host()["os"] == "windows" else ""))).write_text("test NDK tool")
        (prebuilt / "sysroot/usr/include").mkdir(parents=True)
        (explicit / "build/cmake").mkdir(parents=True)
        (explicit / "build/cmake/android.toolchain.cmake").write_text("# NDK toolchain fixture\n")
        env = dict(self.env, ANDROID_NDK_HOME=str(explicit))
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version):
            with mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
                report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=env)
        components = {item["name"]: item for item in report["components"]}
        self.assertEqual(components["android-ndk"]["resolvedPath"], str(explicit.resolve()))
        self.assertEqual(components["android-ndk"]["resolutionSource"], "environment:ANDROID_NDK_HOME")
        self.assertEqual(components["android-ndk-toolchain"]["status"], "compatible")

    def test_android_studio_sdk_path_option_is_parsed(self):
        config = self.root / "other.xml"
        config.write_text(
            '<application><component name="AndroidSdkSettings"><option name="sdkPath" value="' +
            str(self.sdk) + '" /></component></application>'
        )
        with mock.patch.object(resolver, "_sdk_config_candidates", return_value=[config]):
            sdk, source = resolver._sdk_from_studio_config(resolver._host())
        self.assertEqual(sdk, self.sdk)
        self.assertIn("android-studio-config:", source)

    def test_android_studio_saved_sdk_location_is_used_after_project_and_environment(self):
        (self.project / "local.properties").unlink()
        env = {}
        host = resolver._host()
        with mock.patch.object(resolver, "_sdk_from_studio_config", return_value=(self.sdk, "android-studio-config:test")):
            sdk, source = resolver._resolve_sdk(self.project, env, host)
        self.assertEqual(sdk, self.sdk.resolve())
        self.assertEqual(source, "android-studio-config:test")

    def test_android_studio_gradle_jdk_selection_is_separate_from_ide_jbr(self):
        studio_root = Path(self.env["ANDROID_STUDIO"])
        jbr = studio_root / "jbr/bin"
        jbr.mkdir(parents=True)
        (jbr / "java").write_text("IDE JBR")
        selected_jdk = self.root / "selected-jdk/bin"
        selected_jdk.mkdir(parents=True)
        (selected_jdk / "java").write_text("Gradle JDK")
        (self.project / ".idea").mkdir()
        (self.project / ".idea/gradle.xml").write_text(
            '<project><component><option name="gradleJvm" value="#GRADLE_LOCAL_JAVA_HOME" /></component></project>'
        )
        (self.project / ".gradle").mkdir()
        (self.project / ".gradle/config.properties").write_text("java.home=" + str(selected_jdk.parent) + "\n")
        def java_version(java):
            return "21.0.1" if "selected-jdk" in str(java) else "17.0.13"
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", side_effect=java_version):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        components = {item["name"]: item for item in report["components"]}
        self.assertEqual(components["gradle-jdk"]["resolvedPath"], str((self.root / "jdk").resolve()))
        self.assertEqual(components["gradle-jdk"]["status"], "compatible")
        self.assertEqual(components["android-studio-gradle-jdk"]["resolvedPath"], str(selected_jdk.parent.resolve()))
        self.assertIn(".gradle/config.properties", components["android-studio-gradle-jdk"]["resolutionSource"])
        self.assertEqual(components["android-studio-gradle-jdk"]["status"], "incompatible")
        self.assertEqual(components["android-studio-jbr"]["detectedVersion"], "17.0.13")


    def test_platform_tools_resolver_reports_executable_version_and_digest(self):
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        component = next(item for item in report["components"] if item["name"] == "android-platform-tools")
        self.assertEqual(component["status"], "compatible")
        self.assertEqual(component["diagnosticCode"], "compatible")
        self.assertTrue(component["executable"])
        self.assertRegex(component["sha256"], r"^[0-9a-f]{64}$")


    def test_platform_tools_resolver_reports_missing_adb_executable(self):
        adb = self.sdk / "platform-tools" / ("adb.exe" if resolver._host()["os"] == "windows" else "adb")
        adb.unlink()
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        component = next(item for item in report["components"] if item["name"] == "android-platform-tools")
        self.assertEqual(component["status"], "missing")
        self.assertEqual(component["diagnosticCode"], "MissingExecutable")
        self.assertFalse(component["executable"])

    def test_build_tools_resolver_checks_revision_and_executable_paths(self):
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        component = next(item for item in report["components"] if item["name"] == "android-sdk-build-tools")
        self.assertEqual(component["status"], "compatible")
        self.assertEqual(component["packageRevision"], "36.0.0")
        self.assertEqual(set(component["executablePaths"]), {"aapt2", "zipalign", "apksigner"})
        self.assertEqual(component["missingExecutables"], [])

    def test_resolver_reports_ndk_lldb_and_ndk_stack(self):
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        components = {item["name"]: item for item in report["components"]}
        self.assertEqual(components["android-lldb"]["status"], "compatible")
        self.assertEqual(components["android-lldb-server"]["status"], "compatible")
        self.assertEqual(set(components["android-lldb-server"]["serverPathsByAbi"]), {"arm64-v8a", "x86_64"})
        self.assertEqual(components["android-ndk-stack"]["status"], "compatible")
        self.assertTrue(components["android-lldb"]["verification"].startswith("The selected NDK"))

    def test_resolver_reports_missing_lldb_without_claiming_debugger_ready(self):
        lldb = (self.sdk / "ndk/28.2.13676358/toolchains/llvm/prebuilt" /
                resolver._ndk_host_tags(resolver._host())[0] / "bin" /
                ("lldb.exe" if resolver._host()["os"] == "windows" else "lldb.sh"))
        lldb.unlink()
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        component = next(item for item in report["components"] if item["name"] == "android-lldb")
        self.assertEqual(component["status"], "missing")
        self.assertEqual(component["diagnosticCode"], "DebuggerUnavailable")

    def test_build_tools_resolver_rejects_revision_mismatch(self):
        properties = self.sdk / "build-tools/36.0.0/source.properties"
        properties.write_text("Pkg.Revision = 35.0.0\n", encoding="utf-8")
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        component = next(item for item in report["components"] if item["name"] == "android-sdk-build-tools")
        self.assertEqual(component["status"], "incompatible")
        self.assertEqual(component["diagnosticCode"], "RevisionMismatch")

    def test_build_tools_resolver_reports_missing_executable(self):
        (self.sdk / "build-tools/36.0.0" /
         ("aapt2.exe" if resolver._host()["os"] == "windows" else "aapt2")).unlink(missing_ok=True)
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        component = next(item for item in report["components"] if item["name"] == "android-sdk-build-tools")
        self.assertEqual(component["status"], "incompatible")
        self.assertEqual(component["diagnosticCode"], "MissingExecutable")
        self.assertIn("aapt2", component["missingExecutables"])

    def test_report_never_mutates_environment_or_downloads(self):
        before = dict(self.env)
        with mock.patch.object(resolver, "_run_version", side_effect=self.fake_run_version), \
             mock.patch.object(resolver, "_java_version", return_value="17.0.13"):
            report = resolver.resolve_toolchain(lock_path=self.lock_path, project_dir=self.project, env=self.env)
        self.assertEqual(self.env, before)
        self.assertFalse(report["diagnostics"]["resolverDownloadsPerformed"])
        self.assertFalse(report["diagnostics"]["sdkOrPathMutated"])
        self.assertFalse(report["diagnostics"]["signingSecretsRead"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
