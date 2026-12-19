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

    def test_export_manifest_schema_is_closed_at_top_level(self):
        schema = contracts.load_schema("gplatform-android-export-manifest.v1.schema.json")
        self.assertIs(schema["additionalProperties"], False)
        self.assertIn("contentDocuments", schema["required"])
        self.assertIn("nativeLibraries", schema["required"])


if __name__ == "__main__":
    unittest.main()
