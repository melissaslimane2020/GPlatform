#!/usr/bin/env python3
"""Opt-in integration test for the generated AdMob Android build.

The test exports a real AdMob-enabled project and asks the pinned Gradle Wrapper
to merge the Android manifest, compile the generated Java bridge, and assemble
the debug APK. It does not install or launch the APK and does not claim that
Google Mobile Ads or UMP works at runtime.
"""
from __future__ import annotations

import os
import subprocess
import sys
import unittest
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(TESTS_DIR))

from test_android_exporter import AndroidExporterTests, exporter  # noqa: E402


class AndroidAdMobJavaCompilationTests(unittest.TestCase):
    @unittest.skipUnless(
        os.environ.get("GPLATFORM_ANDROID_ADMOB_JAVA_COMPILE") == "1",
        "set GPLATFORM_ANDROID_ADMOB_JAVA_COMPILE=1 to run the Android SDK/Gradle integration test",
    )
    def test_generated_admob_project_merges_manifest_compiles_and_assembles(self):
        sdk_root = os.environ.get("ANDROID_SDK_ROOT") or os.environ.get("ANDROID_HOME")
        if not sdk_root or not Path(sdk_root).is_dir():
            self.skipTest("ANDROID_SDK_ROOT or ANDROID_HOME must point to an installed Android SDK")

        fixture = AndroidExporterTests()
        fixture.setUp()
        fixture.wrapper_patch.stop()
        try:
            fixture.manifest["ads"] = fixture._valid_admob_config()
            fixture.save()
            output = fixture.root / "generated-admob-android-build"
            exporter.generate(fixture.manifest_path, output)

            env = os.environ.copy()
            env["ANDROID_SDK_ROOT"] = str(Path(sdk_root).resolve())
            env.setdefault("ANDROID_HOME", env["ANDROID_SDK_ROOT"])
            wrapper = output / ("gradlew.bat" if os.name == "nt" else "gradlew")
            self.assertTrue(wrapper.is_file(), "exporter must stage the Gradle Wrapper")
            command = [
                str(wrapper),
                ":app:processDebugMainManifest",
                ":app:compileDebugJavaWithJavac",
                ":app:compileDebugAndroidTestJavaWithJavac",
                ":app:assembleDebug",
                "--no-daemon",
                "--console=plain",
                "--stacktrace",
            ]
            if env.get("GPLATFORM_ANDROID_ADMOB_INSTRUMENTATION") == "1":
                command.insert(1, ":app:connectedDebugAndroidTest")
            if os.name == "nt":
                command = ["cmd.exe", "/d", "/c", *command]
            completed = subprocess.run(
                command,
                cwd=output,
                env=env,
                capture_output=True,
                text=True,
                timeout=1800,
                check=False,
            )
            self.assertEqual(
                completed.returncode,
                0,
                "Generated AdMob Android project failed manifest merge, Java compilation, "
                "or debug APK assembly.\n"
                f"Command: {' '.join(command)}\n"
                f"stdout:\n{completed.stdout[-20000:]}\n"
                f"stderr:\n{completed.stderr[-20000:]}",
            )

            merged_manifest_root = output / "app/build/intermediates/merged_manifest"
            merged_manifests = [
                path for path in merged_manifest_root.rglob("AndroidManifest.xml")
                if merged_manifest_root.is_dir()
            ] if merged_manifest_root.is_dir() else []
            self.assertTrue(
                merged_manifests,
                "Gradle completed but no merged AndroidManifest.xml was found",
            )
            merged_manifest = "\n".join(
                path.read_text(encoding="utf-8") for path in merged_manifests
            )
            self.assertIn(
                "com.gplatform.exportedgame.GPlatformGameActivity",
                merged_manifest,
                "merged manifest lost the exported game Activity",
            )
            self.assertIn(
                "android.intent.action.MAIN",
                merged_manifest,
                "merged manifest lost the launcher intent",
            )

            bridge = (
                output
                / "app/src/main/java/com/example/samplegame/GPlatformAdMobBridge.java"
            )
            self.assertTrue(bridge.is_file(), "generated AdMob bridge source is missing")

            apk_root = output / "app/build/outputs/apk/debug"
            apks = list(apk_root.glob("*.apk")) if apk_root.is_dir() else []
            self.assertTrue(apks, "assembleDebug completed without producing a debug APK")
            for apk in apks:
                self.assertGreater(apk.stat().st_size, 0, f"empty APK artifact: {apk}")
        finally:
            fixture.tearDown()


if __name__ == "__main__":
    unittest.main(verbosity=2)
