#!/usr/bin/env python3
"""Static regression tests for the generated Android Gradle native-artifact gate."""
from __future__ import annotations

import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[6]
ANDROID_TEMPLATE = ROOT / "Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate"
TEMPLATE = ANDROID_TEMPLATE / "app/build.gradle.kts"
JAVA_BRIDGE = ANDROID_TEMPLATE / "app/src/main/java/com/gplatform/configuration/ConfigurationSecretBridge.java"
NATIVE_HOST = ANDROID_TEMPLATE / "app/src/main/cpp/GameActivityHost.cpp"


class AndroidGradleContractTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.script = TEMPLATE.read_text(encoding="utf-8")

    def test_agp_uses_locked_native_toolchain_and_real_cmake_project(self):
        self.assertIn('ndkVersion = "28.2.13676358"', self.script)
        self.assertIn('version = "3.31.6"', self.script)
        self.assertIn('path = file("src/main/cpp/CMakeLists.txt")', self.script)
        self.assertIn('implementation("androidx.games:games-activity:4.4.2")', self.script)

    def test_keystore_bridge_is_in_the_real_application_main_source_set(self):
        self.assertTrue(JAVA_BRIDGE.is_file(), "Keystore bridge must be packaged from app/src/main/java")
        self.assertNotIn("sourceSets", self.script,
                         "Custom source sets require an explicit bridge inclusion contract")

    def test_native_keystore_initialization_precedes_runtime_creation(self):
        native = NATIVE_HOST.read_text(encoding="utf-8")
        initialize = native.find("initializeConfigurationSecretBridge(app)")
        create_runtime = native.find("api->create(&hostInfo, &runtime)")
        self.assertGreaterEqual(initialize, 0)
        self.assertGreater(create_runtime, initialize,
                           "JNI Keystore initialization must precede runtime configuration loading")
        self.assertIn("secret configuration operations will fail closed", native)

    def test_profile_variant_is_release_optimized_but_debuggable(self):
        self.assertIn('create("profile")', self.script)
        self.assertIn('initWith(getByName("release"))', self.script)
        self.assertIn('applicationIdSuffix = ".profile"', self.script)
        self.assertIn("isDebuggable = true", self.script)
        self.assertIn("isJniDebuggable = true", self.script)
        self.assertIn('signingConfig = signingConfigs.getByName("debug")', self.script)
        self.assertIn('cppFlags += listOf("-O2", "-g", "-DGPLATFORM_GPU_PROFILING=1")', self.script)
        self.assertIn('matchingFallbacks += listOf("release")', self.script)

    def test_native_integrity_gate_is_a_prebuild_dependency(self):
        self.assertIn('tasks.register("verifyGPlatformNativeArtifacts")', self.script)
        self.assertIn('tasks.configureEach {', self.script)
        self.assertIn('if (name == "preBuild")', self.script)
        self.assertIn('dependsOn(verifyGPlatformNativeArtifacts)', self.script)

    def test_gate_checks_abi_set_paths_and_sha256(self):
        self.assertIn('librariesByAbi.keys.filterIsInstance<String>().toSet() != expectedAbis', self.script)
        self.assertIn('packagedPath != "jniLibs/$abi/$name"', self.script)
        self.assertIn('MessageDigest.getInstance("SHA-256")', self.script)
        self.assertIn('actualDigest != digest', self.script)
        self.assertIn('actualFiles != expectedFiles', self.script)

    def test_gate_fails_closed_when_manifest_or_native_payload_is_missing(self):
        self.assertIn('Missing GPlatform runtime manifest', self.script)
        self.assertIn('Native library is missing or escapes jniLibs', self.script)
        self.assertIn('Native library SHA-256 mismatch', self.script)


if __name__ == "__main__":
    unittest.main(verbosity=2)
