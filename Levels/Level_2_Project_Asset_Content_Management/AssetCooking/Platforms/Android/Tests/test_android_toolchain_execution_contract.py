"""Regression contracts for executable Android toolchain validation."""
from pathlib import Path
import ast
import unittest


ROOT = Path(__file__).resolve().parents[1]
RESOLVER = ROOT / "Exporter/python/gplatform_android_toolchain.py"


class AndroidToolchainExecutionContractTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = RESOLVER.read_text(encoding="utf-8")
        cls.tree = ast.parse(cls.source)

    def test_resolver_executes_sdk_build_tools(self):
        for marker in (
            "android-sdkmanager-execution",
            "aapt2-execution",
            "zipalign-execution",
            "apksigner-execution",
            "subprocess.run",
            "timeout=20",
        ):
            self.assertIn(marker, self.source)

    def test_ndk_compiler_is_probed_for_both_exported_abis(self):
        self.assertIn('("arm64-v8a", "aarch64-linux-android29")', self.source)
        self.assertIn('("x86_64", "x86_64-linux-android29")', self.source)
        self.assertIn("NdkTargetProbeFailed", self.source)
        self.assertIn('"--sysroot=" + str(ndk_prebuilt / "sysroot")', self.source)

    def test_cmake_must_configure_with_the_selected_ndk(self):
        self.assertIn("android-cmake-ndk-configure-smoke", self.source)
        self.assertIn('"-DCMAKE_TOOLCHAIN_FILE=" + str(ndk_cmake_toolchain)', self.source)
        self.assertIn("CMakeNdkConfigureFailed", self.source)
        self.assertIn("timeout=90", self.source)

    def test_resolver_remains_read_only_and_bounded(self):
        self.assertIn("resolverDownloadsPerformed", self.source)
        self.assertIn('"resolverDownloadsPerformed": False', self.source)
        self.assertNotIn("urllib.request", self.source)
        self.assertNotIn("requests.get(", self.source)


if __name__ == "__main__":
    unittest.main()
