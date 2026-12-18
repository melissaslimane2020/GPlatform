from __future__ import annotations
import json
import hashlib
import os
import sys
from unittest import mock
import tempfile
import unittest
from pathlib import Path

EXPORTER = Path(__file__).resolve().parents[1] / "Exporter" / "python"
sys.path.insert(0, str(EXPORTER))
import gplatform_android_shader_pipeline as pipeline
LOCK = EXPORTER.parent / "toolchain" / "android-shader-toolchain.lock.json"


class AndroidShaderPipelineTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.project = self.root / "project"
        self.project.mkdir()
        self.ndk = self.root / "ndk"
        (self.ndk / "shader-tools").mkdir(parents=True)
        (self.ndk / "source.properties").write_text("Pkg.Revision = 28.2.13676358\n", encoding="utf-8")
        self.glslc = self._tool(self.ndk / "shader-tools/glslc", '''
import pathlib, sys
if "--version" in sys.argv:
 print("Glslc test compiler 1.0"); raise SystemExit(0)
out = pathlib.Path(sys.argv[sys.argv.index("-o") + 1])
out.write_bytes(bytes.fromhex("03022307") + bytes(16))
''')
        self.validator = self._tool(self.root / "spirv-val", '''
import pathlib, sys
if "--version" in sys.argv:
 print("SPIRV-Tools vtest-1.0"); raise SystemExit(0)
p = pathlib.Path(sys.argv[-1])
if not p.is_file() or p.read_bytes()[:4] != bytes.fromhex("03022307"):
 print("invalid SPIR-V"); raise SystemExit(1)
''')
        self.reflector = self._tool(self.root / "spirv-cross", '''
import json, sys
if "--version" in sys.argv:
 print("SPIRV-Cross test-1.0"); raise SystemExit(0)
print(json.dumps({"entryPoints": [{"name": "main", "mode": "vert"}], "types": {}}))
''')
        (self.project / "Shaders/Common").mkdir(parents=True)
        (self.project / "Shaders/Common/defines.glsl").write_text("#define COLOR_SCALE 1.0\n", encoding="utf-8")
        (self.project / "Shaders/triangle.vert").write_text('#version 450\n#extension GL_GOOGLE_include_directive : require\n#include "Common/defines.glsl"\nvoid main() {}\n', encoding="utf-8")
        self.manifest = self.root / "shader-build.json"
        self.reflection = {"entryPoints": [{"name": "main", "mode": "vert"}], "types": {}}
        self.contract_path = self.project / "Shaders/triangle_vertex.interface.json"
        self._write_contract()
        self._write_manifest()
        self.env = dict(os.environ, GPLATFORM_SPIRV_VAL=str(self.validator), GPLATFORM_SPIRV_CROSS=str(self.reflector))
        self.identity_patch = mock.patch.object(
            pipeline, "tool_identity",
            side_effect=lambda path, timeout: {"path": str(path), "version": "fixture-pinned-test-version",
                                               "sha256": pipeline.digest(path)})
        self.identity_patch.start()

    def tearDown(self):
        self.identity_patch.stop()
        self.temp.cleanup()

    def _tool(self, path: Path, body: str) -> Path:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("#!/usr/bin/env python3\n" + body, encoding="utf-8")
        path.chmod(0o755)
        return path

    def _write_contract(self, reflection=None):
        expected = reflection if reflection is not None else self.reflection
        canonical = json.dumps(expected, sort_keys=True, separators=(",", ":")).encode()
        self.contract_path.write_text(json.dumps({
            "schema": "gplatform.shader-interface-contract.v1",
            "shaderId": "triangle_vertex",
            "backend": "vulkan",
            "stage": "vert",
            "entryPoint": "main",
            "engineShaderAbiVersion": "renderer-abi-v1",
            "expectedInterfaceHash": hashlib.sha256(canonical).hexdigest(),
            "expectedReflection": expected,
            "requiredCapabilities": ["shaderInt16"]
        }), encoding="utf-8")

    def _write_manifest(self):
        self.manifest.write_text(json.dumps({
            "schema": "gplatform.android-shader-build.v1",
            "projectRoot": "project",
            "includeDirectories": ["Shaders"],
            "variants": [{"id": "triangle_vertex", "backend": "vulkan", "source": "Shaders/triangle.vert",
                          "stage": "vert", "entryPoint": "main", "defines": {"QUALITY": 2},
                          "requiredCapabilities": ["shaderInt16"],
                          "interfaceContract": "Shaders/triangle_vertex.interface.json"}]
        }), encoding="utf-8")

    def _run(self, *extra, expect=0):
        optimize = "--optimize" in extra
        with mock.patch.dict(os.environ, self.env, clear=False):
            if expect == 0:
                return pipeline.compile_manifest(self.manifest, self.root / "out", LOCK,
                                                  str(self.ndk), self.root / "cache", optimize)
            with self.assertRaises(pipeline.ShaderPipelineError) as failure:
                pipeline.compile_manifest(self.manifest, self.root / "out", LOCK,
                                          str(self.ndk), self.root / "cache", optimize)
            return str(failure.exception)

    def test_compiles_validates_reflects_and_emits_exporter_metadata(self):
        result = self._run()
        self.assertEqual(result["status"], "validated")
        self.assertEqual(result["ndkRevision"], "28.2.13676358")
        artifact = result["artifacts"][0]
        self.assertEqual(artifact["backend"], "vulkan")
        self.assertEqual(artifact["stage"], "vert")
        self.assertEqual(artifact["targetEnvironment"], "vulkan1.1")
        self.assertEqual(artifact["spirvVersion"], "spv1.3")
        self.assertRegex(artifact["sourceHash"], r"^[0-9a-f]{64}$")
        self.assertRegex(artifact["interfaceHash"], r"^[0-9a-f]{64}$")
        self.assertEqual(artifact["interfaceContractSchema"], "gplatform.shader-interface-contract.v1")
        self.assertEqual(artifact["engineShaderAbiVersion"], "renderer-abi-v1")
        self.assertRegex(artifact["interfaceContractSha256"], r"^[0-9a-f]{64}$")
        self.assertEqual(artifact["reflection"]["entryPoints"][0]["name"], "main")
        self.assertTrue((self.root / "out/triangle_vertex.spv").is_file())
        self.assertRegex(artifact["compilerBinarySha256"], r"^[0-9a-f]{64}$")

    def test_content_addressed_cache_is_reused(self):
        first = self._run()
        second = self._run()
        self.assertFalse(first["artifacts"][0]["cacheHit"])
        self.assertTrue(second["artifacts"][0]["cacheHit"])

    def test_include_changes_invalidate_build_key(self):
        first = self._run()
        (self.project / "Shaders/Common/defines.glsl").write_text("#define COLOR_SCALE 0.5\n", encoding="utf-8")
        second = self._run()
        self.assertNotEqual(first["artifacts"][0]["buildKey"], second["artifacts"][0]["buildKey"])

    def test_missing_include_fails_closed(self):
        (self.project / "Shaders/triangle.vert").write_text('#version 450\n#include "missing.glsl"\n', encoding="utf-8")
        self._run(expect=2)

    def test_include_cycle_is_rejected(self):
        (self.project / "Shaders/a.glsl").write_text('#include "b.glsl"\n', encoding="utf-8")
        (self.project / "Shaders/b.glsl").write_text('#include "a.glsl"\n', encoding="utf-8")
        (self.project / "Shaders/triangle.vert").write_text('#include "a.glsl"\n', encoding="utf-8")
        self._run(expect=2)

    def test_manifest_path_traversal_is_rejected(self):
        data = json.loads(self.manifest.read_text())
        data["variants"][0]["source"] = "../outside.vert"
        self.manifest.write_text(json.dumps(data), encoding="utf-8")
        self._run(expect=2)

    def test_ndk_revision_mismatch_is_rejected(self):
        (self.ndk / "source.properties").write_text("Pkg.Revision = 27.0.0\n", encoding="utf-8")
        self._run(expect=2)

    def test_missing_validator_is_rejected(self):
        self.env.pop("GPLATFORM_SPIRV_VAL")
        self._run(expect=2)

    def test_validator_failure_prevents_artifact_publication(self):
        self.validator.write_text("#!/usr/bin/env python3\nimport sys\nif '--version' in sys.argv: print('SPIRV-Tools test'); raise SystemExit(0)\nprint('rejected'); raise SystemExit(1)\n", encoding="utf-8")
        self.validator.chmod(0o755)
        self._run(expect=2)
        self.assertFalse((self.root / "out/triangle_vertex.spv").exists())


    def test_missing_interface_contract_fails_closed(self):
        data = json.loads(self.manifest.read_text(encoding="utf-8"))
        data["variants"][0].pop("interfaceContract")
        self.manifest.write_text(json.dumps(data), encoding="utf-8")
        self._run(expect=2)

    def test_interface_contract_change_invalidates_build_key(self):
        first = self._run()
        contract = json.loads(self.contract_path.read_text(encoding="utf-8"))
        contract["engineShaderAbiVersion"] = "renderer-abi-v2"
        self.contract_path.write_text(json.dumps(contract), encoding="utf-8")
        second = self._run()
        self.assertNotEqual(first["artifacts"][0]["buildKey"], second["artifacts"][0]["buildKey"])
        self.assertEqual(second["artifacts"][0]["engineShaderAbiVersion"], "renderer-abi-v2")

    def test_reflection_mismatch_fails_level5_interface_contract(self):
        wrong = {"entryPoints": [{"name": "not_main", "mode": "vert"}], "types": {}}
        self._write_contract(wrong)
        self._run(expect=2)

    def test_interface_contract_stage_mismatch_fails_before_compilation(self):
        contract = json.loads(self.contract_path.read_text(encoding="utf-8"))
        contract["stage"] = "frag"
        self.contract_path.write_text(json.dumps(contract), encoding="utf-8")
        self._run(expect=2)

    def test_gles_artifact_cannot_be_miscompiled_as_spirv(self):
        data = json.loads(self.manifest.read_text())
        data["variants"][0]["backend"] = "opengles"
        self.manifest.write_text(json.dumps(data), encoding="utf-8")
        self._run(expect=2)


if __name__ == "__main__":
    unittest.main(verbosity=2)
