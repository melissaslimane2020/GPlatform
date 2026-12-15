from __future__ import annotations

import tempfile
import unittest
import sys
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import engine_release


class EngineReleaseTests(unittest.TestCase):
    def make_package(self, root: Path, marker: str) -> Path:
        package = root / ("package-" + marker)
        (package / "include" / "Engine").mkdir(parents=True)
        (package / "lib" / "cmake" / "Engine").mkdir(parents=True)
        (package / "lib" / "libEngine.a").write_bytes(("archive-" + marker).encode())
        (package / "include" / "Engine" / "Engine.hpp").write_text("#pragma once\n", encoding="utf-8")
        (package / "lib" / "cmake" / "Engine" / "EngineConfig.cmake").write_text(
            "# imported package config\n", encoding="utf-8")
        return package

    def test_stage_verify_activate_and_rollback(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            first = self.make_package(root, "one")
            second = self.make_package(root, "two")
            one = engine_release.stage(SimpleNamespace(
                root=root / "releases-root", package=first, version="1.0.0",
                target="linux-x86_64", revision="abc123"))
            two = engine_release.stage(SimpleNamespace(
                root=root / "releases-root", package=second, version="1.1.0",
                target="linux-x86_64", revision="def456"))
            self.assertEqual(one["status"], "staged")
            self.assertEqual(two["status"], "staged")
            engine_release.activate(SimpleNamespace(root=root / "releases-root",
                                                    release_id="1.0.0-linux-x86_64"))
            engine_release.activate(SimpleNamespace(root=root / "releases-root",
                                                    release_id="1.1.0-linux-x86_64"))
            self.assertEqual(engine_release.read_pointer(root / "releases-root", "CURRENT"),
                             "1.1.0-linux-x86_64")
            result = engine_release.rollback(SimpleNamespace(root=root / "releases-root"))
            self.assertEqual(result["active_release"], "1.0.0-linux-x86_64")
            self.assertEqual(engine_release.verify_release(
                root / "releases-root" / "releases" / "1.0.0-linux-x86_64")["version"], "1.0.0")

    def test_checksum_corruption_is_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            package = self.make_package(root, "corrupt")
            staged = engine_release.stage(SimpleNamespace(
                root=root / "release-root", package=package, version="2.0.0",
                target="test-target", revision="123"))
            library = Path(staged["path"]) / "lib" / "libEngine.a"
            library.write_bytes(b"tampered")
            with self.assertRaisesRegex(ValueError, "mismatch"):
                engine_release.verify_release(Path(staged["path"]))

    def test_duplicate_release_is_not_overwritten(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            package = self.make_package(root, "duplicate")
            args = SimpleNamespace(root=root / "release-root", package=package,
                                   version="3.0.0", target="test", revision="abc")
            engine_release.stage(args)
            with self.assertRaises(FileExistsError):
                engine_release.stage(args)


if __name__ == "__main__":
    unittest.main()
