#!/usr/bin/env python3
"""Tests for the Gradle JVM preflight report parser."""
from __future__ import annotations

import sys
import unittest
from pathlib import Path

EXPORTER = Path(__file__).resolve().parents[1] / "Exporter" / "python"
sys.path.insert(0, str(EXPORTER))
from gplatform_android_build import BuildError, _gradle_jvm_metadata


class GradleJvmMetadataTests(unittest.TestCase):
    def test_reports_launcher_jvm_and_daemon_criteria(self):
        output = (
            "Gradle 9.6.0\n"
            "Launcher JVM: 17.0.13 (Eclipse Adoptium 17.0.13+11)\n"
            "Daemon JVM: Compatible with Java 17, Adoptium vendor, nativeImageCapable=false "
            "(from gradle/gradle-daemon-jvm.properties)\n"
        )
        report = _gradle_jvm_metadata(output, 17)
        self.assertEqual(report["gradleVersion"], "9.6.0")
        self.assertEqual(report["launcherJvm"], "17.0.13 (Eclipse Adoptium 17.0.13+11)")
        self.assertIn("Compatible with Java 17", report["daemonJvmCriteria"])

    def test_rejects_launcher_jvm_outside_lock(self):
        output = (
            "Gradle 9.6.0\n"
            "Launcher JVM: 21.0.1 (Oracle)\n"
            "Daemon JVM: Compatible with Java 17, Adoptium vendor\n"
        )
        with self.assertRaisesRegex(BuildError, "Launcher JVM"):
            _gradle_jvm_metadata(output, 17)

    def test_rejects_daemon_vendor_outside_lock(self):
        output = (
            "Gradle 9.6.0\\n"
            "Launcher JVM: 17.0.13 (Eclipse Adoptium)\\n"
            "Daemon JVM: Compatible with Java 17, Oracle vendor\\n"
        )
        with self.assertRaisesRegex(BuildError, "vendor"):
            _gradle_jvm_metadata(output, 17)

    def test_rejects_daemon_criteria_outside_lock(self):
        output = (
            "Gradle 9.6.0\n"
            "Launcher JVM: 17.0.13 (Eclipse Adoptium)\n"
            "Daemon JVM: Compatible with Java 21, Adoptium vendor\n"
        )
        with self.assertRaisesRegex(BuildError, "Daemon JVM criteria"):
            _gradle_jvm_metadata(output, 17)


if __name__ == "__main__":
    unittest.main(verbosity=2)
