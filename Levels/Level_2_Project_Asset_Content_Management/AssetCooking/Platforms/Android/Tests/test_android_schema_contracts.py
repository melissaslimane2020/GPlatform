"""Repository-wide Android JSON Schema contract regression tests."""
from pathlib import Path
import json
import sys
import unittest

PYTHON = Path(__file__).resolve().parents[1] / "Exporter" / "python"
sys.path.insert(0, str(PYTHON))
import gplatform_android_schema as contracts


class AndroidSchemaContractTests(unittest.TestCase):
    def test_every_checked_in_schema_is_valid_2020_12_and_local_refs_resolve(self):
        names = contracts.validate_catalog()
        self.assertGreaterEqual(len(names), 15)
        self.assertIn("gplatform-android-export-manifest.v1.schema.json", names)
        self.assertIn("gplatform-android-runtime-manifest.v1.schema.json", names)
        self.assertIn("gplatform-android-toolchain-report.v1.schema.json", names)

    def test_toolchain_report_schema_declares_runtime_probe_payloads(self):
        schema = contracts.load_schema("gplatform-android-toolchain-report.v1.schema.json")
        component = schema["properties"]["components"]["items"]["properties"]
        self.assertIn("probe", component)
        self.assertIn("abiProbes", component)
        self.assertIn("diagnosticCode", component)

    def test_toolchain_report_rejects_uncontracted_component_fields(self):
        schema = contracts.load_schema("gplatform-android-toolchain-report.v1.schema.json")
        component = schema["properties"]["components"]["items"]
        self.assertIs(component["additionalProperties"], False)
        self.assertIn("probe", component["properties"])
        self.assertIn("abiProbes", component["properties"])

    def test_apa_visual_profiler_and_symbol_producers_enforce_their_schemas(self):
        exporter_root = ROOT / "Exporter" / "python"
        contracts = {
            "gplatform_android_apa_provider.py": "gplatform-android-apa-session.v1.schema.json",
            "gplatform_android_gpu_profiling.py": "gplatform-android-gpu-profile-session.v1.schema.json",
            "gplatform_android_studio_profiler.py": "gplatform-android-studio-profiler-session.v1.schema.json",
            "compare_android_visual_baseline.py": "gplatform-android-visual-comparison.v1.schema.json",
            "gplatform_android_symbols.py": "gplatform-android-native-symbol-manifest.v1.schema.json",
        }
        for filename, schema_name in contracts.items():
            source = (exporter_root / filename).read_text(encoding="utf-8")
            self.assertIn("validate_instance", source, filename)
            self.assertIn(schema_name, source, filename)

    def test_ad_unit_frequency_cap_fields_are_bounded_and_optional(self):
        schema = contracts.load_schema("gplatform-android-export-manifest.v1.schema.json")
        unit_schema = schema["$defs"]["admobAdUnit"]["properties"]
        self.assertEqual(unit_schema["maxPresentationsPerSession"]["minimum"], 0)
        self.assertEqual(unit_schema["maxPresentationsPerSession"]["maximum"], 1000)
        self.assertEqual(unit_schema["minimumPresentationIntervalMs"]["minimum"], 0)
        self.assertEqual(unit_schema["minimumPresentationIntervalMs"]["maximum"], 86400000)
        self.assertNotIn("maxPresentationsPerSession", schema["$defs"]["admobAdUnit"]["required"])
        self.assertNotIn("minimumPresentationIntervalMs", schema["$defs"]["admobAdUnit"]["required"])

    def test_export_manifest_schema_is_closed_at_top_level(self):
        schema = contracts.load_schema("gplatform-android-export-manifest.v1.schema.json")
        self.assertIs(schema["additionalProperties"], False)
        self.assertIn("contentDocuments", schema["required"])
        self.assertIn("nativeLibraries", schema["required"])


if __name__ == "__main__":
    unittest.main()
