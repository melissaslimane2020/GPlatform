#!/usr/bin/env python3
import json
import sys
import tempfile
import unittest
from pathlib import Path

EXPORTER = Path(__file__).resolve().parents[1] / "Exporter" / "python"
sys.path.insert(0, str(EXPORTER))
import gplatform_android_gles_shader_pipeline as pipeline


class AndroidGlesShaderPipelineTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.project = self.root / "project"
        (self.project / "Shaders" / "Common").mkdir(parents=True)
        (self.project / "Shaders" / "Common" / "color.glsl").write_text(
            "const vec3 kTint = vec3(1.0, 0.5, 0.25);\n", encoding="utf-8")
        self.vertex = self.project / "Shaders" / "basic.vert"
        self.vertex.write_text(
            '#version 300 es\nprecision highp float;\n#include "Common/color.glsl"\n'
            "layout(location=0) in vec3 aPosition;\n"
            "void main() { gl_Position = vec4(aPosition * kTint, 1.0); }\n",
            encoding="utf-8")
        self.fragment = self.project / "Shaders" / "basic.frag"
        self.fragment.write_text(
            "#version 300 es\nprecision mediump float;\n"
            "out vec4 fragColor;\nvoid main() { fragColor = vec4(1.0); }\n",
            encoding="utf-8")
        self.manifest = self.root / "gles-build.json"
        self._write_manifest()
        self.out = self.root / "out"
        self.cache = self.root / "cache"

    def tearDown(self):
        self.temp.cleanup()

    def _write_manifest(self, variants=None):
        self.manifest.write_text(json.dumps({
            "schema": pipeline.BUILD_SCHEMA,
            "projectRoot": "project",
            "includeDirectories": ["Shaders"],
            "variants": variants if variants is not None else [
                {"id": "basic_vertex", "backend": "opengles", "source": "Shaders/basic.vert",
                 "stage": "vert", "entryPoint": "main", "defines": {"QUALITY": 2}},
                {"id": "basic_fragment", "backend": "opengles", "source": "Shaders/basic.frag",
                 "stage": "frag"}
            ]
        }), encoding="utf-8")

    def _run(self):
        return pipeline.prepare_manifest(self.manifest, self.out, self.cache)

    def test_prepares_vertex_and_fragment_sources_without_claiming_driver_compile(self):
        result = self._run()
        self.assertEqual(result["status"], "source-prepared")
        self.assertTrue(result["runtimeCompilationRequired"])
        self.assertEqual(result["validationLevel"], "source-policy-only")
        self.assertEqual({x["stage"] for x in result["artifacts"]}, {"vert", "frag"})
        vertex = next(x for x in result["artifacts"] if x["stage"] == "vert")
        self.assertEqual(vertex["backend"], "opengles")
        self.assertIn("const vec3 kTint", (self.out / "basic_vertex.glsl").read_text(encoding="utf-8"))
        self.assertIn("#define QUALITY 2", (self.out / "basic_vertex.glsl").read_text(encoding="utf-8"))
        self.assertRegex(vertex["sha256"], r"^[0-9a-f]{64}$")
        self.assertEqual(vertex["languageVersion"], "300 es")

    def test_content_addressed_cache_is_reused(self):
        first = self._run()
        second = self._run()
        self.assertFalse(first["artifacts"][0]["cacheHit"])
        self.assertTrue(second["artifacts"][0]["cacheHit"])

    def test_include_change_invalidates_build_key(self):
        first = self._run()
        include = self.project / "Shaders" / "Common" / "color.glsl"
        include.write_text("const vec3 kTint = vec3(0.2);\n", encoding="utf-8")
        second = self._run()
        self.assertNotEqual(first["artifacts"][0]["buildKey"], second["artifacts"][0]["buildKey"])

    def test_missing_include_fails(self):
        self.vertex.write_text('#version 300 es\n#include "missing.glsl"\nvoid main() {}\n', encoding="utf-8")
        with self.assertRaises(pipeline.GlesShaderPipelineError):
            self._run()

    def test_include_cycle_fails(self):
        (self.project / "Shaders" / "a.glsl").write_text('#include "b.glsl"\n', encoding="utf-8")
        (self.project / "Shaders" / "b.glsl").write_text('#include "a.glsl"\n', encoding="utf-8")
        self.vertex.write_text('#version 300 es\n#include "a.glsl"\nvoid main() {}\n', encoding="utf-8")
        with self.assertRaises(pipeline.GlesShaderPipelineError):
            self._run()

    def test_path_traversal_fails(self):
        self._write_manifest([{"id": "bad", "source": "../outside.vert", "stage": "vert"}])
        with self.assertRaises(pipeline.GlesShaderPipelineError):
            self._run()

    def test_wrong_backend_fails(self):
        self._write_manifest([{"id": "bad", "backend": "vulkan", "source": "Shaders/basic.vert", "stage": "vert"}])
        with self.assertRaises(pipeline.GlesShaderPipelineError):
            self._run()

    def test_non_main_entry_point_fails(self):
        self._write_manifest([{"id": "bad", "source": "Shaders/basic.vert", "stage": "vert", "entryPoint": "VSMain"}])
        with self.assertRaises(pipeline.GlesShaderPipelineError):
            self._run()

    def test_missing_main_fails(self):
        self.vertex.write_text("#version 300 es\nvoid helper() {}\n", encoding="utf-8")
        with self.assertRaises(pipeline.GlesShaderPipelineError):
            self._run()

    def test_unbalanced_source_fails(self):
        self.vertex.write_text("#version 300 es\nvoid main() { gl_Position = vec4(1.0;\n", encoding="utf-8")
        with self.assertRaises(pipeline.GlesShaderPipelineError):
            self._run()

    def test_version_directive_must_be_first_source_line(self):
        self.vertex.write_text("precision highp float;\n#version 300 es\nvoid main() {}\n", encoding="utf-8")
        with self.assertRaises(pipeline.GlesShaderPipelineError):
            self._run()

    def test_glsl_version_without_es_profile_fails(self):
        self.vertex.write_text("#version 450\nvoid main() {}\n", encoding="utf-8")
        with self.assertRaises(pipeline.GlesShaderPipelineError):
            self._run()

    def test_include_directive_inside_block_comment_is_ignored(self):
        self.vertex.write_text(
            '#version 300 es\n/*\n#include "missing.glsl"\n*/\nvoid main() { gl_Position = vec4(0.0); }\n',
            encoding="utf-8")
        result = self._run()
        self.assertEqual(result["status"], "source-prepared")

    def test_define_values_cannot_inject_preprocessor_directives(self):
        self._write_manifest([{"id": "bad", "source": "Shaders/basic.vert", "stage": "vert",
                               "defines": {"QUALITY": "1\n#include \"outside.glsl\""}}])
        with self.assertRaises(pipeline.GlesShaderPipelineError):
            self._run()

    def test_windows_project_root_traversal_is_rejected(self):
        data = json.loads(self.manifest.read_text(encoding="utf-8"))
        data["projectRoot"] = r"..\\outside"
        self.manifest.write_text(json.dumps(data), encoding="utf-8")
        with self.assertRaises(pipeline.GlesShaderPipelineError):
            self._run()

    def test_required_capabilities_must_be_strings(self):
        self._write_manifest([{"id": "bad", "source": "Shaders/basic.vert", "stage": "vert",
                               "requiredCapabilities": [{"not": "a string"}]}])
        with self.assertRaises(pipeline.GlesShaderPipelineError):
            self._run()


if __name__ == "__main__":
    unittest.main(verbosity=2)
