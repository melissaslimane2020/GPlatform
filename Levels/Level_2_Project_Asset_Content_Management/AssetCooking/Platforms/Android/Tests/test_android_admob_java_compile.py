#!/usr/bin/env python3
"""Opt-in integration test that compiles the generated AdMob Java bridge with the pinned Android/Google SDKs.

Run from the repository root with:
  GPLATFORM_ANDROID_ADMOB_JAVA_COMPILE=1 ANDROID_SDK_ROOT=<sdk> \
    python -m unittest discover -s Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Tests -p 'test_android_admob_java_compile.py' -v

The test intentionally uses the generated project's Gradle Wrapper and locked dependencies.
It does not rely on source-text assertions and does not require an emulator or live ad inventory.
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
        "set GPLATFORM_ANDROID_ADMOB_JAVA_COMPILE=1 to run the Android SDK compilation test",
    )
    def test_generated_admob_bridge_compiles_against_locked_google_and_android_sdks(self):
        sdk_root = os.environ.get("ANDROID_SDK_ROOT") or os.environ.get("ANDROID_HOME")
        if not sdk_root or not Path(sdk_root).is_dir():
            self.skipTest("ANDROID_SDK_ROOT or ANDROID_HOME must point to an installed Android SDK")

        fixture = AndroidExporterTests()
        fixture.setUp()
        fixture.wrapper_patch.stop()
        try:
            fixture.manifest["ads"] = fixture._valid_admob_config()
            fixture.save()
            output = fixture.root / "generated-admob-java-compile"
            exporter.generate(fixture.manifest_path, output)

            env = os.environ.copy()
            env["ANDROID_SDK_ROOT"] = str(Path(sdk_root).resolve())
            env.setdefault("ANDROID_HOME", env["ANDROID_SDK_ROOT"])
            wrapper = output / ("gradlew.bat" if os.name == "nt" else "gradlew")
            self.assertTrue(wrapper.is_file(), "exporter must stage the Gradle Wrapper")
            command = [
                str(wrapper),
                ":app:compileDebugJavaWithJavac",
                "--no-daemon",
                "--console=plain",
                "--stacktrace",
            ]
            if os.name == "nt":
                command = ["cmd.exe", "/d", "/c", *command]
            completed = subprocess.run(
                command,
                cwd=output,
                env=env,
                capture_output=True,
                text=True,
                timeout=900,
                check=False,
            )
            self.assertEqual(
                completed.returncode,
                0,
                "Generated AdMob Java failed Android/Google SDK compilation.\n"
                f"Command: {' '.join(command)}\n"
                f"stdout:\n{completed.stdout[-20000:]}\n"
                f"stderr:\n{completed.stderr[-20000:]}",
            )

            bridge = (
                output
                / "app/src/main/java/com/example/samplegame/GPlatformAdMobBridge.java"
            )
            self.assertTrue(bridge.is_file(), "generated AdMob bridge source is missing")
        finally:
            fixture.tearDown()


if __name__ == "__main__":
    unittest.main(verbosity=2)
