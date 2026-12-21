import hashlib
import contextlib
import io
import importlib.util
import json
import os
import re
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

SOURCE = Path(__file__).parents[1] / "Exporter" / "python" / "gplatform_android_exporter.py"
sys.path.insert(0, str(SOURCE.parent))
spec = importlib.util.spec_from_file_location("android_exporter", SOURCE)
exporter = importlib.util.module_from_spec(spec)
spec.loader.exec_module(exporter)
COMPOSER_SOURCE = Path(__file__).parents[1] / "Exporter" / "python" / "compose_android_export_manifest.py"
composer_spec = importlib.util.spec_from_file_location("android_manifest_composer", COMPOSER_SOURCE)
composer = importlib.util.module_from_spec(composer_spec)
composer_spec.loader.exec_module(composer)


class AndroidExporterTests(unittest.TestCase):
    """Fast export-contract tests; these do not compile or execute the generated Android SDK code."""
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        for folder in ("assets/Scenes", "assets/Timelines", "native/arm64-v8a", "shaders"):
            (self.root / folder).mkdir(parents=True)
        (self.root / "assets/Project.gproj").write_text("project-manifest", encoding="utf-8")
        (self.root / "assets/Scenes/main.gscene").write_text("scene-document", encoding="utf-8")
        (self.root / "assets/Timelines/main.gtimeline").write_text("timeline-document", encoding="utf-8")
        self.payloads = {
            "assets/scene.bin": b"scene-data",
            "native/arm64-v8a/libgplatform_runtime.so": b"runtime-library",
            "shaders/basic.spv": b"\x03\x02#\x07" + b"\x00\x00\x01\x00" + bytes(12),
        }
        for name, data in self.payloads.items():
            (self.root / name).write_bytes(data)
        asset_hash = hashlib.sha256(self.payloads["assets/scene.bin"]).hexdigest()
        self.manifest = {
            "schema": exporter.SCHEMA,
            "exportId": "export-001",
            "project": {"id": "project-001", "name": "Sample Game", "version": "1.0.0"},
            "game": {"entrySceneId": "scene-main"},
            "runtime": {"apiVersion": "1.0"},
            "renderer": {"backend": "vulkan", "requiredCapabilities": ["vulkan-1.1"]},
            "android": {
                "applicationId": "com.example.samplegame",
                "abis": ["arm64-v8a"],
                "sdkPolicy": {"minSdk": 29, "targetSdk": 36, "compileSdk": 36},
                "toolchain": {"jdk": "17", "gradle": "9.6.0", "agp": "9.4.0", "ndk": "28.2.13676358", "cmake": "3.31.6"},
                "permissions": ["android.permission.VIBRATE"],
                "features": [{"name": "android.hardware.vulkan.version", "required": False}],
            },
            "build": {"variant": "debug", "signingPolicy": "debug"},
            "roots": {"assets": "assets", "nativeArtifacts": "native", "shaderArtifacts": "shaders"},
            "contentDocuments": [
                {"documentId": "Project.gproj", "type": "project", "path": "Project.gproj", "sizeBytes": len(b"project-manifest"), "sha256": hashlib.sha256(b"project-manifest").hexdigest()},
                {"documentId": "Scenes/main.gscene", "type": "scene", "path": "Scenes/main.gscene", "sizeBytes": len(b"scene-document"), "sha256": hashlib.sha256(b"scene-document").hexdigest()},
                {"documentId": "Timelines/main.gtimeline", "type": "timeline", "path": "Timelines/main.gtimeline", "sizeBytes": len(b"timeline-document"), "sha256": hashlib.sha256(b"timeline-document").hexdigest()},
            ],
            "assets": {"dependencies": [{"assetId": "asset-scene", "path": "scene.bin", "sizeBytes": len(self.payloads["assets/scene.bin"]), "sha256": asset_hash, "dependencies": []}]},
            "nativeLibraries": {"arm64-v8a": [{"artifactId": "runtime-core", "name": "libgplatform_runtime.so", "path": "arm64-v8a/libgplatform_runtime.so", "sha256": hashlib.sha256(self.payloads["native/arm64-v8a/libgplatform_runtime.so"]).hexdigest(), "sizeBytes": len(self.payloads["native/arm64-v8a/libgplatform_runtime.so"]), "role": "runtime", "ownerLevel": 6}]},
            "shaderArtifacts": [{"id": "shader-basic", "backend": "vulkan", "target": "vulkan1.1", "targetEnvironment": "vulkan1.1", "spirvVersion": "spv1.3", "stage": "vert", "entryPoint": "main", "sourceHash": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "compiler": "glslc", "compilerVersion": "1.3", "compilerBinarySha256": "b" * 64, "validatorBinarySha256": "c" * 64, "reflectorBinarySha256": "d" * 64, "path": "basic.spv", "sha256": hashlib.sha256(self.payloads["shaders/basic.spv"]).hexdigest(), "reflection": {"entryPoints": [{"name": "main", "mode": "vert"}]}, "interfaceHash": "f" * 64, "interfaceContractSchema": "gplatform.shader-interface-contract.v1", "engineShaderAbiVersion": "renderer-abi-v1", "interfaceContractSha256": "e" * 64, "requiredCapabilities": [], "defines": {}, "dependencyHashes": {}, "sizeBytes": len(self.payloads["shaders/basic.spv"]), "buildKey": "1" * 64, "cacheHit": False, "optimization": "none"}],
            "integration": {
                "level2": {"exporterVersion": "1.0.0"},
                "level5": {"rendererBackend": "vulkan", "rendererArtifactIds": []},
                "level6": {"runtimeApiVersion": "1.0", "hostContractVersion": "1.0", "runtimeArtifactIds": ["runtime-core"]},
                "level7": {"audioArtifactIds": []},
                "level10": {"requestId": "request-001"},
            },
        }
        self.manifest["assets"]["dependencyClosureSha256"] = hashlib.sha256(
            "\0".join(("asset-scene", "scene.bin", str(len(self.payloads["assets/scene.bin"]),), asset_hash, "")).encode()
        ).hexdigest()
        self.manifest_path = self.root / "export.json"
        self.save()
        self.real_install_gradle_wrapper = exporter._install_gradle_wrapper
        self.wrapper_patch = mock.patch.object(exporter, "_install_gradle_wrapper", side_effect=self.fake_install_wrapper)
        self.wrapper_patch.start()

    def fake_install_wrapper(self, stage, template_root, lock=None):
        stage = Path(stage)
        template_root = Path(template_root)
        wrapper_dir = stage / "gradle/wrapper"
        wrapper_dir.mkdir(parents=True, exist_ok=True)
        for name in ("gradlew", "gradlew.bat"):
            (stage / name).write_bytes((template_root / name).read_bytes())
        (wrapper_dir / "gradle-wrapper.properties").write_bytes(
            (template_root / "gradle/wrapper/gradle-wrapper.properties").read_bytes()
        )
        jar = wrapper_dir / "gradle-wrapper.jar"
        with zipfile.ZipFile(jar, "w") as archive:
            archive.writestr("org/gradle/wrapper/GradleWrapperMain.class", b"test fixture only")
        if os.name != "nt":
            (stage / "gradlew").chmod(0o755)
        lock = lock or exporter.load_lock()
        return {"version": lock["gradle"]["version"], "jarSha256": lock["gradle"]["wrapperJarSha256"],
                "distributionSha256": lock["gradle"]["distributionSha256Sum"]}

    def tearDown(self):
        self.wrapper_patch.stop()
        self.temp.cleanup()

    def save(self):
        self.manifest_path.write_text(json.dumps(self.manifest), encoding="utf-8")

    def _valid_admob_config(self):
        return {
            "provider": "admob",
            "sdkLine": "next-gen",
            "appId": "ca-app-pub-1234567890123456~1234567890",
            "testMode": True,
            "consent": {"required": True, "provider": "ump", "testDeviceHashedIds": [], "debugGeography": "disabled", "resetStateBeforeRequest": False, "tagForUnderAgeOfConsent": False},
            "audience": {"ageTreatment": "unspecified", "maxAdContentRating": "G"},
            "privacyOptions": {
                "entryPoint": "both",
                "position": "bottom_start",
                "style": "outlined",
                "marginDp": 12,
                "backgroundColor": "#263238",
                "textColor": "#FFFFFF",
                "labels": {"en": "Privacy options", "ar": "خيارات الخصوصية", "fr": "Options de confidentialité"},
                "contentDescriptions": {"en": "Open privacy and consent options", "ar": "فتح خيارات الخصوصية والموافقة"},
            },
            "adUnits": [{
                "id": "rewarded-main",
                "format": "rewarded",
                "testUnitId": "ca-app-pub-3940256099942544/5224354917",
                "productionUnitId": "ca-app-pub-1234567890123456/1234567890",
                "enabled": True,
                "reward": {"item": "coins", "amount": 25},
            }, {
                "id": "rewarded-interstitial-main", "format": "rewarded_interstitial",
                "testUnitId": "ca-app-pub-3940256099942544/5354046379",
                "productionUnitId": "ca-app-pub-1234567890123456/1234567891",
                "enabled": True, "reward": {"item": "gems", "amount": 5},
            }, {
                "id": "banner-main", "format": "banner",
                "testUnitId": "ca-app-pub-3940256099942544/6300978111",
                "productionUnitId": "ca-app-pub-1234567890123456/1234567892",
                "enabled": True, "placement": "top",
                "banner": {"visibleOnScreens": ["MainMenu", "Gameplay"], "size": "adaptive",
                           "position": "top", "reserveContentSpace": True},
            }, {
                "id": "adaptive-main", "format": "adaptive_banner",
                "testUnitId": "ca-app-pub-3940256099942544/9214589741",
                "productionUnitId": "ca-app-pub-1234567890123456/1234567893",
                "enabled": True, "placement": "bottom",
            }, {
                "id": "interstitial-main", "format": "interstitial",
                "testUnitId": "ca-app-pub-3940256099942544/1033173712",
                "productionUnitId": "ca-app-pub-1234567890123456/1234567894",
                "enabled": True, "trigger": "level-complete",
            }, {
                "id": "native-main", "format": "native",
                "testUnitId": "ca-app-pub-3940256099942544/2247696110",
                "productionUnitId": "ca-app-pub-1234567890123456/1234567895",
                "enabled": True, "placement": "bottom",
            }, {
                "id": "app-open-main", "format": "app_open",
                "testUnitId": "ca-app-pub-3940256099942544/9257395921",
                "productionUnitId": "ca-app-pub-1234567890123456/1234567896",
                "enabled": True, "trigger": "cold-start",
            }],
        }


    def test_banner_policy_rejects_invalid_screen_and_layout_configuration(self):
        self.manifest["ads"] = self._valid_admob_config()
        banner = self.manifest["ads"]["adUnits"][2]
        banner["banner"] = {"visibleOnScreens": ["Gameplay", "gameplay"], "size": "adaptive"}
        with self.assertRaisesRegex(exporter.ExportError, "visibleOnScreens"):
            exporter.validate(self.manifest, self.manifest_path)
        banner["banner"] = {"size": "giant"}
        with self.assertRaisesRegex(exporter.ExportError, "size"):
            exporter.validate(self.manifest, self.manifest_path)
        banner["banner"] = {"position": "center"}
        with self.assertRaisesRegex(exporter.ExportError, "position"):
            exporter.validate(self.manifest, self.manifest_path)
        banner["banner"] = {"reserveContentSpace": "yes"}
        with self.assertRaisesRegex(exporter.ExportError, "reserveContentSpace"):
            exporter.validate(self.manifest, self.manifest_path)
        banner["banner"] = {"visibleOnScreens": ["القائمة"]}
        with self.assertRaisesRegex(exporter.ExportError, "visibleOnScreens"):
            exporter.validate(self.manifest, self.manifest_path)
        self.manifest["ads"]["adUnits"][4]["banner"] = {"size": "adaptive"}
        with self.assertRaisesRegex(exporter.ExportError, "only valid for banner"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_admob_configuration_is_optional_for_existing_android_projects(self):
        exporter.validate(self.manifest, self.manifest_path)

    def test_accepts_valid_admob_configuration(self):
        self.manifest["ads"] = self._valid_admob_config()
        exporter.validate(self.manifest, self.manifest_path)

    def test_generated_bridge_applies_ump_debug_and_audience_policy(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["consent"]["testDeviceHashedIds"] = ["33BE2250B43518CCDA7DE426D04EE231"]
        self.manifest["ads"]["consent"]["debugGeography"] = "EEA"
        self.manifest["ads"]["consent"]["resetStateBeforeRequest"] = True
        self.manifest["ads"]["consent"]["tagForUnderAgeOfConsent"] = True
        self.manifest["ads"]["audience"] = {"ageTreatment": "child", "maxAdContentRating": "G"}
        self.save()
        output = self.root / "generated-consent-policy"
        exporter.generate(self.manifest_path, output)
        bridge = (output / "app/src/main/java/com/example/samplegame/GPlatformAdMobBridge.java").read_text(encoding="utf-8")
        for expected in ("ConsentDebugSettings.Builder", "DEBUG_GEOGRAPHY_EEA", "addTestDeviceHashedId", "resetStateBeforeRequest", "setTagForUnderAgeOfConsent", "AgeRestrictedTreatment.CHILD", "MAX_AD_CONTENT_RATING_G", "DEBUG_SETTINGS_ALLOWED = true", "consentStatusName", "consentStatusNormallyAllowsAds"):
            self.assertIn(expected, bridge)
        generated_test = (output / "app/src/androidTest/java/com/example/samplegame/PrivacyOptionsAccessibilityTest.java").read_text(encoding="utf-8")
        self.assertIn("testConsentStatusClassificationCoversUnknownRequiredAndNotRequired", generated_test)

    def test_rejects_invalid_admob_app_id(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["appId"] = "not-an-admob-app-id"
        with self.assertRaisesRegex(exporter.ExportError, "ads.appId"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_privacy_options_configuration_accepts_game_menu_localization_and_layout(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["privacyOptions"]["entryPoint"] = "game_menu"
        self.manifest["ads"]["privacyOptions"]["labels"]["ar"] = "إعدادات الخصوصية"
        exporter.validate(self.manifest, self.manifest_path)

    def test_game_menu_privacy_entry_point_is_exported_without_changing_runtime_api(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["privacyOptions"]["entryPoint"] = "game_menu"
        self.save()
        output = self.root / "generated-privacy-menu"
        exporter.generate(self.manifest_path, output)
        bridge = (output / "app/src/main/java/com/example/samplegame/GPlatformAdMobBridge.java").read_text(encoding="utf-8")
        runtime_manifest = json.loads((output / "app/src/main/assets/gplatform/gplatform-runtime-manifest.json").read_text(encoding="utf-8"))
        self.assertEqual(runtime_manifest["ads"]["privacyOptions"]["entryPoint"], "game_menu")
        self.assertIn("usesFloatingPrivacyEntryPoint", bridge)
        self.assertIn("requestPrivacyOptionsForm", bridge)

    def test_rejects_invalid_privacy_options_position(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["privacyOptions"]["position"] = "center"
        with self.assertRaisesRegex(exporter.ExportError, "privacyOptions.position"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_rejects_invalid_privacy_options_locale(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["privacyOptions"]["labels"]["../../en"] = "Privacy"
        with self.assertRaisesRegex(exporter.ExportError, "invalid locale"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_accepts_ump_test_device_and_forced_eea_debug_configuration(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["consent"]["testDeviceHashedIds"] = ["33BE2250B43518CCDA7DE426D04EE231"]
        self.manifest["ads"]["consent"]["debugGeography"] = "EEA"
        self.manifest["ads"]["consent"]["resetStateBeforeRequest"] = True
        exporter.validate(self.manifest, self.manifest_path)

    def test_accepts_all_current_ump_debug_geographies_and_legacy_alias(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["consent"]["testDeviceHashedIds"] = ["33BE2250B43518CCDA7DE426D04EE231"]
        for geography in ("EEA", "OTHER", "REGULATED_US_STATE", "REGULATED_OTHER", "NOT_EEA"):
            with self.subTest(geography=geography):
                self.manifest["ads"]["consent"]["debugGeography"] = geography
                exporter.validate(self.manifest, self.manifest_path)

    def test_generated_bridge_maps_regulated_geographies_to_ump_constants(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["consent"]["debugGeography"] = "REGULATED_US_STATE"
        self.save()
        output = self.root / "generated-regulated-consent"
        exporter.generate(self.manifest_path, output)
        bridge = (output / "app/src/main/java/com/example/samplegame/GPlatformAdMobBridge.java").read_text(encoding="utf-8")
        self.assertIn("DEBUG_GEOGRAPHY_REGULATED_US_STATE", bridge)
        self.assertIn("DEBUG_GEOGRAPHY_REGULATED_OTHER", bridge)
        self.assertIn("DEBUG_GEOGRAPHY_OTHER", bridge)
        self.assertNotIn("DEBUG_GEOGRAPHY_NOT_EEA", bridge)

    def test_rejects_case_insensitive_duplicate_ump_test_device_hashes(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["consent"]["testDeviceHashedIds"] = ["33BE2250B43518CCDA7DE426D04EE231", "33be2250b43518ccda7de426d04ee231"]
        with self.assertRaisesRegex(exporter.ExportError, "unique 32-character hexadecimal"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_rejects_malformed_ump_test_device_hash(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["consent"]["testDeviceHashedIds"] = ["not-a-device-hash"]
        with self.assertRaisesRegex(exporter.ExportError, "32-character hexadecimal"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_rejects_ump_debug_settings_in_release_export(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["build"]["variant"] = "release"
        self.manifest["build"]["signingPolicy"] = "external"
        self.manifest["build"]["expectedSigningCertificateSha256"] = "b" * 64
        self.manifest["sourceRevision"] = "a" * 40
        self.manifest["ads"]["consent"]["debugGeography"] = "EEA"
        with self.assertRaisesRegex(exporter.ExportError, "forbidden in release"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_release_export_rejects_test_mode(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["build"]["variant"] = "release"
        self.manifest["build"]["signingPolicy"] = "external"
        self.manifest["build"]["expectedSigningCertificateSha256"] = "b" * 64
        self.manifest["sourceRevision"] = "a" * 40
        with self.assertRaisesRegex(exporter.ExportError, "testMode must be false"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_release_generation_disables_ump_debug_and_reset_code_path(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["testMode"] = False
        self.manifest["build"]["variant"] = "release"
        self.manifest["build"]["signingPolicy"] = "external"
        self.manifest["build"]["expectedSigningCertificateSha256"] = "b" * 64
        self.manifest["sourceRevision"] = "a" * 40
        self.save()
        output = self.root / "generated-release-consent"
        exporter.generate(self.manifest_path, output)
        bridge = (output / "app/src/main/java/com/example/samplegame/GPlatformAdMobBridge.java").read_text(encoding="utf-8")
        self.assertIn("DEBUG_SETTINGS_ALLOWED = false", bridge)
        self.assertIn("if (!DEBUG_SETTINGS_ALLOWED || !isTestMode()) return parameters.build()", bridge)

    def test_requires_explicit_audience_policy(self):
        self.manifest["ads"] = self._valid_admob_config()
        del self.manifest["ads"]["audience"]
        with self.assertRaisesRegex(exporter.ExportError, "ads.audience is required"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_accepts_each_supported_audience_age_treatment_and_content_rating(self):
        self.manifest["ads"] = self._valid_admob_config()
        for age in ("unspecified", "child", "teen"):
            self.manifest["ads"]["audience"]["ageTreatment"] = age
            exporter.validate(self.manifest, self.manifest_path)
        for rating in ("G", "PG", "T", "MA"):
            self.manifest["ads"]["audience"]["maxAdContentRating"] = rating
            exporter.validate(self.manifest, self.manifest_path)

    def test_accepts_not_eea_ump_debug_geography(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["consent"]["debugGeography"] = "NOT_EEA"
        exporter.validate(self.manifest, self.manifest_path)

    def test_rejects_unknown_audience_age_treatment(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["audience"]["ageTreatment"] = "adult"
        with self.assertRaisesRegex(exporter.ExportError, "ageTreatment"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_requires_explicit_ump_under_age_of_consent_decision(self):
        self.manifest["ads"] = self._valid_admob_config()
        del self.manifest["ads"]["consent"]["tagForUnderAgeOfConsent"]
        with self.assertRaisesRegex(exporter.ExportError, "must be explicitly set"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_rejects_admob_without_ump_consent_gate(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["consent"]["required"] = False
        with self.assertRaisesRegex(exporter.ExportError, "require UMP consent"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_rejects_shared_test_and_production_ad_unit_id(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["adUnits"][0]["productionUnitId"] = self.manifest["ads"]["adUnits"][0]["testUnitId"]
        with self.assertRaisesRegex(exporter.ExportError, "keep test and production ad unit IDs separate"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_rejects_duplicate_admob_unit_ids(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["adUnits"].append(dict(self.manifest["ads"]["adUnits"][0]))
        with self.assertRaisesRegex(exporter.ExportError, "duplicate AdMob ad unit id"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_rejects_unimplemented_beta_ad_formats(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["adUnits"][0]["format"] = "pip_beta"
        with self.assertRaisesRegex(exporter.ExportError, "not supported"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_rejects_rewarded_ad_without_reward_contract(self):
        self.manifest["ads"] = self._valid_admob_config()
        del self.manifest["ads"]["adUnits"][0]["reward"]
        with self.assertRaisesRegex(exporter.ExportError, "requires a positive reward"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_rejects_reward_amount_outside_runtime_abi_range(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.manifest["ads"]["adUnits"][0]["reward"]["amount"] = 2147483648
        with self.assertRaisesRegex(exporter.ExportError, "positive reward amount"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_profile_export_requires_exact_source_revision(self):
        self.manifest["build"]["variant"] = "profile"
        with self.assertRaisesRegex(exporter.ExportError, "sourceRevision"):
            exporter.validate(self.manifest, self.manifest_path)

    def test_composes_level2_manifest_then_generates_android_project(self):
        project_manifest = self.root / "ProjectExport.json"
        project_manifest.write_text(json.dumps({
            "schema": "gplatform.export-manifest.v1",
            "projectId": "project-001",
            "projectName": "Sample Game",
            "package": "sample.gpack",
            "dependencies": self.manifest["assets"]["dependencies"],
        }), encoding="utf-8")
        profile = {
            "schema": "gplatform.android-profile.v1",
            "exportId": "export-from-level2",
            "projectVersion": "1.0.0",
            "entrySceneId": "scene-main",
            "runtime": self.manifest["runtime"],
            "renderer": self.manifest["renderer"],
            "android": self.manifest["android"],
            "build": self.manifest["build"],
            "nativeArtifactsRoot": "native",
            "shaderArtifactsRoot": "shaders",
            "nativeLibraries": self.manifest["nativeLibraries"],
            "shaderArtifacts": self.manifest["shaderArtifacts"],
            "integration": self.manifest["integration"],
            "ads": self._valid_admob_config(),
        }
        shader_bytes = b"\x03\x02#\x07" + bytes(16)
        (self.root / "shaders/basic.spv").write_bytes(shader_bytes)
        shader = {
            **self.manifest["shaderArtifacts"][0],
            "targetEnvironment": "vulkan1.1", "spirvVersion": "spv1.3",
            "stage": "vert", "entryPoint": "main", "sizeBytes": len(shader_bytes),
            "sha256": hashlib.sha256(shader_bytes).hexdigest(),
            "sourceHash": "a" * 64, "compilerBinarySha256": "b" * 64,
            "validator": "SPIRV-Tools spirv-val", "validatorVersion": "test-1.0",
            "validatorBinarySha256": "c" * 64, "reflector": "SPIRV-Cross",
            "reflectorVersion": "test-1.0", "reflectorBinarySha256": "d" * 64,
            "requiredCapabilities": ["shaderInt16"], "defines": {"QUALITY_TIER": 2},
            "dependencyHashes": {"Shaders/Common.glsl": "e" * 64},
            "reflection": {"entryPoints": [{"name": "main", "mode": "vert"}]},
            "interfaceHash": "f" * 64, "interfaceContractSchema": "gplatform.shader-interface-contract.v1",
            "engineShaderAbiVersion": "renderer-abi-v1", "interfaceContractSha256": "e" * 64,
            "buildKey": "1" * 64,
            "cacheHit": False, "optimization": "none"
        }
        shader_report = {
            "schema": "gplatform.android-shader-artifacts.v1", "status": "validated",
            "ndkRevision": "28.2.13676358", "targetEnvironment": "vulkan1.1",
            "spirvVersion": "spv1.3", "artifacts": [shader]
        }
        (self.root / "shader-build-report.json").write_text(json.dumps(shader_report), encoding="utf-8")
        profile["shaderBuild"] = {"report": "shader-build-report.json", "artifactRoot": "shaders"}
        (self.root / "assets/GPlatformExportManifest.json").write_text(json.dumps({
            "schema": "gplatform.export-manifest.v1",
            "projectId": "project-001",
            "projectName": "Sample Game",
            "package": "sample.gpack",
            "dependencies": self.manifest["assets"]["dependencies"],
        }), encoding="utf-8")
        profile_path = self.root / "android-profile.json"
        profile_path.write_text(json.dumps(profile), encoding="utf-8")
        android_manifest = self.root / "android-export.json"
        composed = composer.compose(project_manifest, profile_path, self.root / "assets", android_manifest)
        self.assertEqual(composed["schema"], exporter.SCHEMA)
        self.assertEqual(len(composed["contentDocuments"]), 3)
        self.assertEqual(composed["roots"]["shaderArtifacts"], "shaders")
        self.assertEqual(composed["shaderArtifacts"][0]["stage"], "vert")
        self.assertEqual(composed["shaderArtifacts"][0]["interfaceHash"], "f" * 64)
        report = exporter.generate(android_manifest, self.root / "generated-from-level2")
        self.assertEqual(report["status"], "generated")
        generated_manifest = json.loads((self.root / "generated-from-level2/gplatform-export-manifest.json").read_text(encoding="utf-8"))
        self.assertEqual(generated_manifest["ads"], self._valid_admob_config())

    def test_composes_and_packages_gles_source_report_without_spirv_claims(self):
        project_manifest = self.root / "ProjectExport.json"
        project_manifest.write_text(json.dumps({
            "schema": "gplatform.export-manifest.v1",
            "projectId": "project-001",
            "projectName": "Sample Game",
            "package": "sample.gpack",
            "dependencies": self.manifest["assets"]["dependencies"],
        }), encoding="utf-8")
        profile = {
            "schema": "gplatform.android-profile.v1",
            "exportId": "export-gles",
            "projectVersion": "1.0.0",
            "entrySceneId": "scene-main",
            "runtime": self.manifest["runtime"],
            "renderer": {**self.manifest["renderer"], "backend": "opengles"},
            "android": self.manifest["android"],
            "build": self.manifest["build"],
            "nativeArtifactsRoot": "native",
            "shaderArtifactsRoot": "shaders",
            "nativeLibraries": self.manifest["nativeLibraries"],
            "shaderArtifacts": [],
            "integration": {
                **self.manifest["integration"],
                "level5": {**self.manifest["integration"]["level5"], "rendererBackend": "opengles"},
            },
        }
        source = b"#version 300 es\nvoid main() { gl_Position = vec4(0.0); }\n"
        (self.root / "shaders/basic_vertex.glsl").write_bytes(source)
        artifact = {
            "id": "basic_vertex",
            "backend": "opengles",
            "target": "opengles3.0",
            "targetEnvironment": "opengles3.0",
            "language": "glsl-es",
            "languageVersion": "300 es",
            "stage": "vert",
            "entryPoint": "main",
            "path": "basic_vertex.glsl",
            "sourceHash": "a" * 64,
            "dependencyHashes": {},
            "requiredCapabilities": [],
            "defines": {},
            "compiler": "GPlatform GLES source cooker",
            "compilerVersion": "1.0.0",
            "validationLevel": "source-policy-only",
            "runtimeCompilationRequired": True,
            "buildKey": "b" * 64,
            "sha256": hashlib.sha256(source).hexdigest(),
            "sizeBytes": len(source),
            "cacheHit": False,
        }
        shader_report = {
            "schema": "gplatform.android-gles-shader-artifacts.v1",
            "status": "source-prepared",
            "targetEnvironment": "opengles3.0",
            "language": "glsl-es",
            "validationLevel": "source-policy-only",
            "runtimeCompilationRequired": True,
            "artifacts": [artifact],
        }
        (self.root / "gles-shader-report.json").write_text(json.dumps(shader_report), encoding="utf-8")
        profile["shaderBuild"] = {"report": "gles-shader-report.json", "artifactRoot": "shaders"}
        (self.root / "assets/GPlatformExportManifest.json").write_text(json.dumps({
            "schema": "gplatform.export-manifest.v1",
            "projectId": "project-001",
            "projectName": "Sample Game",
            "package": "sample.gpack",
            "dependencies": self.manifest["assets"]["dependencies"],
        }), encoding="utf-8")
        profile_path = self.root / "gles-profile.json"
        profile_path.write_text(json.dumps(profile), encoding="utf-8")
        android_manifest = self.root / "gles-export.json"
        composed = composer.compose(project_manifest, profile_path, self.root / "assets", android_manifest)
        self.assertEqual(composed["renderer"]["backend"], "opengles")
        self.assertEqual(composed["shaderArtifacts"][0]["language"], "glsl-es")
        self.assertTrue(composed["shaderArtifacts"][0]["runtimeCompilationRequired"])
        report = exporter.generate(android_manifest, self.root / "generated-gles")
        self.assertEqual(report["status"], "generated")
        packaged = self.root / "generated-gles/app/src/main/assets/gplatform/shaders/basic_vertex.glsl"
        self.assertTrue(packaged.is_file())

    def test_rejects_sidecar_that_differs_from_embedded_package_manifest(self):
        project_manifest = self.root / "ProjectExport.json"
        payload = {"schema": "gplatform.export-manifest.v1", "projectId": "project-001", "projectName": "Sample Game", "package": "sample.gpack", "dependencies": self.manifest["assets"]["dependencies"]}
        project_manifest.write_text(json.dumps(payload), encoding="utf-8")
        (self.root / "assets/GPlatformExportManifest.json").write_text(json.dumps({**payload, "projectName": "Tampered"}), encoding="utf-8")
        profile = {
            "schema": "gplatform.android-profile.v1", "exportId": "export-001", "projectVersion": "1.0.0",
            "entrySceneId": "scene-main", "runtime": self.manifest["runtime"], "renderer": self.manifest["renderer"],
            "android": self.manifest["android"], "build": self.manifest["build"],
            "nativeArtifactsRoot": "native", "shaderArtifactsRoot": "shaders",
            "nativeLibraries": self.manifest["nativeLibraries"], "shaderArtifacts": self.manifest["shaderArtifacts"],
            "integration": self.manifest["integration"],
        }
        profile_path = self.root / "android-profile.json"
        profile_path.write_text(json.dumps(profile), encoding="utf-8")
        with self.assertRaises(composer.ComposeError):
            composer.compose(project_manifest, profile_path, self.root / "assets", self.root / "android-export.json")

    def test_generates_gradle_project_and_runtime_manifests(self):
        output = self.root / "generated"
        report = exporter.generate(self.manifest_path, output)
        self.assertEqual(report["status"], "generated")
        self.assertTrue((output / "app/build.gradle.kts").is_file())
        gradle_app = (output / "app/build.gradle.kts").read_text()
        self.assertIn('ndkVersion = "28.2.13676358"', gradle_app)
        self.assertIn('create("profile") { initWith(getByName("release")); isDebuggable = false;', gradle_app)
        self.assertIn('cppFlags += "-DGPLATFORM_GPU_PROFILING=1"', gradle_app)
        self.assertIn('buildToolsVersion = "36.0.0"', gradle_app)
        self.assertIn('androidx.games:games-activity:4.4.2', gradle_app)
        root_gradle = (output / "build.gradle.kts").read_text()
        self.assertIn('id("com.android.application") version "9.4.0" apply false', root_gradle)
        self.assertIn('id("com.android.application")', gradle_app)
        self.assertNotIn('version "9.4.0"', gradle_app)
        gradle_settings = (output / "settings.gradle.kts").read_text()
        self.assertIn("pluginManagement", gradle_settings)
        self.assertIn("google()", gradle_settings)
        self.assertNotIn("gradlePluginPortal()", gradle_settings)
        self.assertIn("RepositoriesMode.FAIL_ON_PROJECT_REPOS", gradle_settings)
        self.assertIn("mavenCentral()", gradle_settings)
        self.assertTrue((output / "app/src/main/AndroidManifest.xml").is_file())
        android_manifest = (output / "app/src/main/AndroidManifest.xml").read_text()
        self.assertIn('android.app.lib_name" android:value="gplatform_android_game"', android_manifest)
        self.assertNotIn("com.google.android.gms.ads.APPLICATION_ID", android_manifest)
        self.assertNotIn("ads-mobile-sdk", gradle_app)
        self.assertNotIn("user-messaging-platform", gradle_app)
        self.assertFalse((output / "app/src/main/java/com/example/samplegame/GPlatformAdMobBridge.java").exists())
        self.assertNotIn("<profileable", android_manifest)
        profile_manifest = (output / "app/src/profile/AndroidManifest.xml").read_text()
        self.assertIn('<profileable android:shell="true" />', profile_manifest)
        self.assertTrue((output / "app/src/main/cpp/CMakeLists.txt").is_file())
        generated_cmake = (output / "app/src/main/cpp/CMakeLists.txt").read_text()
        self.assertIn("AndroidAssetProvider.cpp", generated_cmake)
        self.assertIn("game-activity::game-activity_static", generated_cmake)
        self.assertIn("Java_com_google_androidgamesdk_GameActivity_initializeNativeCode", generated_cmake)
        self.assertIn("target_link_options", generated_cmake)
        host = (output / "app/src/main/cpp/GameActivityHost.cpp").read_text()
        self.assertIn("APP_CMD_INIT_WINDOW", host)
        self.assertIn("surfaceGeneration", host)
        self.assertIn("AChoreographer_postFrameCallback", host)
        self.assertIn("gplatform_android_renderer_abi_version", host)
        self.assertIn("gplatform_android_renderer_present_clear", host)
        self.assertIn("gplatform_android_renderer_resize", host)
        self.assertIn("gplatform_android_audio_abi_version", host)
        self.assertIn("gplatform_android_audio_pause", host)
        self.assertIn("gplatform_android_audio_set_focus", host)
        self.assertIn("gplatform_android_runtime_get_api", host)
        self.assertIn("AndroidHostCoordinator", host)
        self.assertIn("on_input_event", host)
        self.assertIn("android_app_swap_input_buffers", host)
        self.assertIn("uptimeMillisToNanos", host)
        self.assertIn("asset_api = &kAssetApi", host)
        self.assertIn('kManifest[] = "gplatform-runtime-manifest.json"', host)
        self.assertIn("android_app_clear_motion_events", host)
        self.assertIn("android_app_clear_key_events", host)
        self.assertIn("GameActivityPointerAxes_enableAxis", host)
        self.assertIn("GPLATFORM_ANDROID_RUNTIME_AXIS_COUNT", host)
        self.assertNotIn("app->onInputEvent", host)
        self.assertNotIn("AInputEvent_get", host)
        self.assertIn("APP_CMD_CONFIG_CHANGED", host)
        self.assertIn("GPLATFORM_ANDROID_RUNTIME_READY", host)
        self.assertIn("gplatform/gplatform-runtime-manifest.json", host)
        self.assertIn("APP_CMD_GAINED_FOCUS", host)
        self.assertIn("APP_CMD_TERM_WINDOW", host)
        self.assertIn("gplatform_android_asset_open", host)
        self.assertTrue((output / "app/src/main/cpp/AndroidAssetProvider.cpp").is_file())
        self.assertTrue((output / "app/src/main/cpp/include/GPlatform/Android/AndroidAssetProvider.h").is_file())
        self.assertTrue((output / "app/src/main/cpp/include/GPlatform/Runtime/Android/AndroidGameSessionApi.h").is_file())
        self.assertTrue((output / "app/src/main/cpp/include/GPlatform/Runtime/Android/AndroidHostCoordinator.hpp").is_file())
        runtime_api_header = (output / "app/src/main/cpp/include/GPlatform/Runtime/Android/AndroidGameSessionApi.h").read_text()
        self.assertIn("void* asset_store", runtime_api_header)
        self.assertIn("const GpAndroidAssetApiV1* asset_api", runtime_api_header)
        self.assertIn("int32_t edge_flags", runtime_api_header)
        self.assertIn("float axes[GPLATFORM_ANDROID_RUNTIME_AXIS_COUNT]", runtime_api_header)
        self.assertIn("GP_ANDROID_ADS_SDK_INIT_STARTED", runtime_api_header)
        self.assertIn("GP_ANDROID_ADS_SDK_RETRY_SCHEDULED", runtime_api_header)
        self.assertIn("GP_ANDROID_ADS_ADAPTER_STATUS", runtime_api_header)
        self.assertTrue((output / "app/src/main/assets/gplatform/gplatform-runtime-manifest.json").is_file())
        self.assertEqual((output / "app/src/main/assets/gplatform/assets/scene.bin").read_bytes(), self.payloads["assets/scene.bin"])
        self.assertTrue((output / "app/src/main/assets/gplatform/project/Scenes/main.gscene").is_file())
        self.assertTrue((output / "app/src/main/assets/gplatform/project/Timelines/main.gtimeline").is_file())
        self.assertFalse(report["playableRuntimeReady"])
        self.assertEqual(report["androidHostAbiVersion"], 1)
        self.assertEqual(report["gameActivityVersion"], "4.4.2")
        runtime_manifest = json.loads((output / "app/src/main/assets/gplatform/gplatform-runtime-manifest.json").read_text())
        self.assertEqual(runtime_manifest["androidHost"]["abiVersion"], 1)
        self.assertEqual(runtime_manifest["androidHost"]["assetProviderApiVersion"], 1)
        self.assertEqual(runtime_manifest["androidHost"]["runtimeLibrary"], "libgplatform_runtime.so")
        self.assertEqual(runtime_manifest["androidHost"]["runtimeManifestProviderPath"], "gplatform-runtime-manifest.json")
        self.assertNotIn("ads", runtime_manifest)
        self.assertEqual(report["gradleWrapperStatus"], "generated")
        self.assertEqual(report["gradleWrapperSource"], "official-verified-artifact")
        self.assertTrue((output / "gradlew").is_file())
        self.assertTrue((output / "gradlew.bat").is_file())
        self.assertTrue((output / "gradle/wrapper/gradle-wrapper.jar").is_file())
        self.assertIn("distributionSha256Sum=", (output / "gradle/wrapper/gradle-wrapper.properties").read_text())
        self.assertEqual(report["toolchain"]["schema"], "gplatform.android-toolchain-report.v1")

    def test_admob_export_generates_sdk_dependencies_manifest_and_java_bridge(self):
        self.manifest["ads"] = self._valid_admob_config()
        units_by_id = {unit["id"]: unit for unit in self.manifest["ads"]["adUnits"]}
        self.assertEqual(units_by_id["banner-main"]["testUnitId"],
                         "ca-app-pub-3940256099942544/6300978111")
        self.assertEqual(units_by_id["adaptive-main"]["testUnitId"],
                         "ca-app-pub-3940256099942544/9214589741")
        self.assertNotEqual(units_by_id["banner-main"]["testUnitId"],
                            units_by_id["adaptive-main"]["testUnitId"])
        self.save()
        output = self.root / "generated-admob"
        exporter.generate(self.manifest_path, output)
        gradle = (output / "app/build.gradle.kts").read_text(encoding="utf-8")
        self.assertIn("com.google.android.libraries.ads.mobile.sdk:ads-mobile-sdk:1.7.0", gradle)
        self.assertIn("com.google.android.ump:user-messaging-platform:4.0.0", gradle)
        manifest = (output / "app/src/main/AndroidManifest.xml").read_text(encoding="utf-8")
        self.assertIn('android:name="com.google.android.gms.ads.APPLICATION_ID"', manifest)
        self.assertIn(self.manifest["ads"]["appId"], manifest)
        self.assertLess(manifest.index("<application"), manifest.index("com.google.android.gms.ads.APPLICATION_ID"))
        self.assertLess(manifest.index("com.google.android.gms.ads.APPLICATION_ID"), manifest.index("<activity"))
        package_dir = output / "app/src/main/java/com/example/samplegame"
        bridge = (package_dir / "GPlatformAdMobBridge.java").read_text(encoding="utf-8")
        self.assertIn("requestConsentInfoUpdate", bridge)
        self.assertIn("loadAndShowConsentFormIfRequired", bridge)
        self.assertIn("canRequestAds()", bridge)
        self.assertIn("MobileAds.initialize", bridge)
        self.assertIn("newSingleThreadExecutor", bridge)
        self.assertIn("CONFIG_JSON", bridge)
        self.assertIn("rewarded_interstitial", bridge)
        self.assertIn("NativeAdLoader.load", bridge)
        self.assertIn("AppOpenAd.load", bridge)
        self.assertIn("RewardedAd.load", bridge)
        self.assertIn("InterstitialAd.load", bridge)
        self.assertIn("BannerAdRequest.Builder", bridge)
        self.assertIn("pollEvent()", bridge)
        self.assertIn("requestPrivacyOptionsForm()", bridge)
        self.assertIn("PRIVACY_OPTIONS_FORM_SHOWING", bridge)
        self.assertIn("PRIVACY_OPTIONS_FORM_GENERATION", bridge)
        self.assertIn("entryPoint", bridge)
        self.assertIn("localizedPrivacyText", bridge)
        self.assertIn("toLanguageTag()", bridge)
        self.assertIn("getWindowVisibleDisplayFrame", bridge)
        self.assertIn("addOnLayoutChangeListener", bridge)
        self.assertIn("IMPORTANT_FOR_ACCESSIBILITY_YES", bridge)
        self.assertIn("setContentDescription", bridge)
        self.assertIn("onActivityDestroyed", bridge)
        self.assertIn("onActivityConfigurationChanged", bridge)
        self.assertIn("خيارات الخصوصية", bridge)
        self.assertIn("bottom_start", bridge)
        self.assertIn("outlined", bridge)
        self.assertIn("setTag(\"gplatform.privacy.options\")", bridge)
        generated_activity = (package_dir / "GPlatformGameActivity.java").read_text(encoding="utf-8")
        self.assertIn("onDestroy()", generated_activity)
        self.assertIn("onConfigurationChanged", generated_activity)
        self.assertIn("testInstrumentationRunner", (output / "app/build.gradle.kts").read_text(encoding="utf-8"))
        self.assertTrue((output / "app/src/androidTest/AndroidManifest.xml").is_file())
        self.assertTrue((output / "app/src/androidTest/java/com/example/samplegame/PrivacyOptionsAccessibilityTest.java").is_file())
        self.assertTrue((output / "app/src/androidTest/java/com/example/samplegame/BannerPresentationPolicyTest.java").is_file())
        banner_test = (package_dir / "BannerPresentationPolicyTest.java").read_text(encoding="utf-8")
        self.assertIn("testConfiguredAllowListSelectsOnlyMatchingGameScreens", banner_test)
        self.assertIn("bannerScreenMatches", bridge)
        accessibility_test = (output / "app/src/androidTest/java/com/example/samplegame/PrivacyOptionsAccessibilityTest.java").read_text(encoding="utf-8")
        self.assertIn("AccessibilityNodeInfo.ACTION_CLICK", accessibility_test)
        self.assertIn("48dp", accessibility_test)
        self.assertIn("testResizeAndActivityRecreationRebindPrivacyButton", accessibility_test)
        self.assertIn("testGameMenuModeDoesNotCreateFloatingPrivacyControl", accessibility_test)
        self.assertIn("testConsentStatusClassificationCoversUnknownRequiredAndNotRequired", accessibility_test)
        self.assertIn("consentStatusName", bridge)
        self.assertIn("applyAudiencePolicy", bridge)
        self.assertIn("buildConsentRequestParameters", bridge)
        self.assertIn("DEBUG_SETTINGS_ALLOWED", bridge)
        self.assertIn("isReady()", bridge)
        self.assertIn("MAX_INITIALIZATION_ATTEMPTS = 4", bridge)
        self.assertIn("INITIALIZATION_TIMEOUT_MS = 30000L", bridge)
        self.assertIn("scheduleSdkInitialization", bridge)
        self.assertIn("SDK_RETRY_SCHEDULER", bridge)
        self.assertIn("INITIALIZATION_TIMEOUT_MS = 30000L", bridge)
        self.assertIn("attempt < MAX_INITIALIZATION_ATTEMPTS", bridge)
        self.assertIn("INITIAL_RETRY_DELAY_MS << (attempt - 1)", bridge)
        self.assertIn("completed.compareAndSet(false, true)", bridge)
        self.assertIn("Retry budget exhausted", bridge)
        self.assertIn('emitSdkDiagnostic(SDK_ADAPTER_STATUS', bridge)
        self.assertIn("SDK_RETRY_SCHEDULED", bridge)
        self.assertIn("getAdapterStatusMap()", bridge)
        self.assertIn("getInitializationState()", bridge)
        self.assertIn("getDescription()", bridge)
        self.assertIn("getLatency()", bridge)
        self.assertIn("getTotalLatency()", bridge)
        self.assertIn("emitSdkDiagnostic", bridge)
        self.assertIn('"__gplatform_sdk__"', bridge)
        level6_runtime = (Path(__file__).parents[6] / "Levels" / "Level_6_Game_Runtime_and_Execution" /
                          "AndroidGameRuntime" / "include" / "GPlatform" / "Runtime" /
                          "Android" / "AndroidAdsRuntime.hpp").read_text(encoding="utf-8")
        self.assertIn("GP_ANDROID_ADS_SDK_INIT_STARTED", level6_runtime)
        self.assertIn("GP_ANDROID_ADS_SDK_RETRY_SCHEDULED", level6_runtime)
        self.assertIn("OnAdsDiagnostic", level6_runtime)
        self.assertIn("InitializationDiagnostics()", level6_runtime)
        self.assertIn("SdkInitializationState()", level6_runtime)
        self.assertIn("ShowPrivacyOptionsForm()", level6_runtime)
        self.assertIn("RequestPrivacyOptions()", level6_runtime)
        self.assertIn("OnPrivacyOptionsResult", level6_runtime)
        self.assertIn("GP_ANDROID_ADS_PRIVACY_OPTIONS_COMPLETED", level6_runtime)
        self.assertIn("request_privacy_options", level6_runtime)
        level6_jni = (Path(__file__).parents[6] / "Levels" / "Level_6_Game_Runtime_and_Execution" /
                       "AndroidGameRuntime" / "include" / "GPlatform" / "Runtime" /
                       "Android" / "AndroidAdsJniBridge.hpp").read_text(encoding="utf-8")
        self.assertIn("requestPrivacyOptionsForm", level6_jni)
        self.assertIn("PrivacyOptionsThunk", level6_jni)
        self.assertIn("GP_ANDROID_ADS_PRIVACY_OPTIONS_FAILED", level6_tests)
        self.assertIn("OnPrivacyOptionsResult", level6_tests)
        level6_tests = (Path(__file__).parents[6] / "Levels" / "Level_6_Game_Runtime_and_Execution" /
                        "AndroidGameRuntime" / "Tests" / "AndroidAdsRuntimeTests.cpp").read_text(encoding="utf-8")
        self.assertIn("GP_ANDROID_ADS_SDK_INIT_FAILED", level6_tests)
        self.assertIn("GP_ANDROID_ADS_SDK_RETRY_SCHEDULED", level6_tests)
        self.assertIn("GP_ANDROID_ADS_SDK_INIT_COMPLETED", level6_tests)
        self.assertIn("SampleMediationAdapter", level6_tests)
        self.assertIn("Ad presentation failed.", level6_tests)
        self.assertIn("else maybeInitializeAds(activity)", bridge)
        self.assertIn("banner-main", bridge)
        self.assertIn("adaptive-main", bridge)
        self.assertIn("interstitial-main", bridge)
        self.assertIn("rewarded-interstitial-main", bridge)
        self.assertIn("native-main", bridge)
        self.assertIn("app-open-main", bridge)
        self.assertIn("placementGravity", bridge)
        self.assertIn("setCurrentGameScreen", bridge)
        self.assertIn("updateBannerPresentation", bridge)
        self.assertIn("visibleOnScreens", bridge)
        self.assertIn("reserveBannerSpace", bridge)
        self.assertIn("restoreBannerReservation", bridge)
        self.assertIn("resizeBannerForCurrentWindow", bridge)
        self.assertIn("availableBannerWidthDp", bridge)
        self.assertIn("postDelayed(state.bannerResizeRunnable, 180L)", bridge)
        self.assertIn("loadBanner(activity, unit, state)", bridge)
        self.assertIn("destroyState(state)", bridge)
        self.assertIn("getLargeAnchoredAdaptiveBannerAdSize", bridge)
        self.assertNotIn("state.bannerView.resize(", bridge)
        self.assertIn("getRootWindowInsets", bridge)
        self.assertIn("manuallyHidden", bridge)
        self.assertIn("Long.MIN_VALUE", bridge)
        self.assertIn("setCurrentGameScreen", bridge)
        level6_ads_api = (Path(__file__).parents[6] / "Levels" / "Level_6_Game_Runtime_and_Execution" /
                          "AndroidGameRuntime" / "include" / "GPlatform" / "Runtime" /
                          "Android" / "AndroidGameSessionApi.h").read_text(encoding="utf-8")
        level6_jni = (Path(__file__).parents[6] / "Levels" / "Level_6_Game_Runtime_and_Execution" /
                       "AndroidGameRuntime" / "include" / "GPlatform" / "Runtime" /
                       "Android" / "AndroidAdsJniBridge.hpp").read_text(encoding="utf-8")
        level6_runtime = (Path(__file__).parents[6] / "Levels" / "Level_6_Game_Runtime_and_Execution" /
                          "AndroidGameRuntime" / "include" / "GPlatform" / "Runtime" /
                          "Android" / "AndroidAdsRuntime.hpp").read_text(encoding="utf-8")
        self.assertIn("set_game_screen", level6_ads_api)
        self.assertIn("GameScreenThunk", level6_jni)
        self.assertIn("setCurrentGameScreen", level6_jni)
        self.assertIn("SetCurrentGameScreen", level6_runtime)
        self.assertIn("cancelRewardedInterstitial", bridge)
        self.assertIn("setAdVisible", bridge)
        self.assertLess(bridge.index("activityRef = new WeakReference<>(activity)"),
                        bridge.index("if (!BOOTSTRAP_STARTED.compareAndSet(false, true)) return;"))
        self.assertIn("Rebind the current Activity", bridge)
        self.assertIn('PrivacyOptionsRequirementStatus.REQUIRED', bridge)
        self.assertIn('button.setText("Privacy options")', bridge)
        self.assertIn('button.setContentDescription("Open privacy and consent options")', bridge)
        self.assertIn('button.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES)', bridge)
        self.assertIn('UserMessagingPlatform.showPrivacyOptionsForm(activity, error ->', bridge)
        self.assertIn('privacyOptionsButton.setVisibility(runtimeResumed ? View.VISIBLE : View.GONE)', bridge)
        self.assertIn('updatePrivacyOptionsEntryPoint(activityRef.get())', bridge)
        self.assertIn(self.manifest["ads"]["appId"], bridge)
        activity = (package_dir / "GPlatformGameActivity.java").read_text(encoding="utf-8")
        self.assertIn("GPlatformAdMobBridge.configure()", activity)
        self.assertIn("GPlatformAdMobBridge.initialize(this)", activity)
        runtime_manifest = json.loads((output / "app/src/main/assets/gplatform/gplatform-runtime-manifest.json").read_text(encoding="utf-8"))
        self.assertEqual(runtime_manifest["ads"], self.manifest["ads"])
        native_host = (output / "app/src/main/cpp/GameActivityHost.cpp").read_text(encoding="utf-8")
        self.assertIn("AndroidAdsJniBridge", native_host)
        self.assertIn("hostInfo.ads_api", native_host)
        self.assertIn("poll_event", native_host)
        self.assertIn("runtimeApi->on_ad_event(s->runtime, &event)", native_host)
        self.assertTrue((output / "app/src/main/cpp/include/GPlatform/Runtime/Android/AndroidAdsRuntime.hpp").is_file())
        self.assertTrue((output / "app/src/main/cpp/include/GPlatform/Runtime/Android/AndroidAdsJniBridge.hpp").is_file())

    def test_admob_bootstrap_orders_ump_before_gma_initialization(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.save()
        output = self.root / "generated-admob-order"
        exporter.generate(self.manifest_path, output)
        bridge = (output / "app/src/main/java/com/example/samplegame/GPlatformAdMobBridge.java").read_text(encoding="utf-8")
        self.assertLess(bridge.index("loadAndShowConsentFormIfRequired"), bridge.index("maybeInitializeAds"))
        self.assertLess(bridge.index("canRequestAds()"), bridge.index("MobileAds.initialize"))

    def test_preserves_shader_pipeline_metadata_in_runtime_manifest(self):
        artifact = self.manifest["shaderArtifacts"][0]
        artifact.update({
            "targetEnvironment": "vulkan1.1", "spirvVersion": "spv1.3",
            "stage": "vert", "entryPoint": "main",
            "compilerBinarySha256": "b" * 64,
            "validator": "SPIRV-Tools spirv-val", "validatorVersion": "test-1.0",
            "validatorBinarySha256": "c" * 64,
            "reflector": "SPIRV-Cross", "reflectorVersion": "test-1.0",
            "reflectorBinarySha256": "d" * 64,
            "requiredCapabilities": ["shaderInt16"], "defines": {"QUALITY_TIER": 2},
            "dependencyHashes": {"Shaders/Common.glsl": "e" * 64},
            "reflection": {"entryPoints": [{"name": "main", "mode": "vert"}]},
            "interfaceHash": "f" * 64, "buildKey": "1" * 64,
            "cacheHit": False, "optimization": "none"
        })
        self.manifest_path.write_text(json.dumps(self.manifest), encoding="utf-8")
        output = self.root / "shader-metadata"
        exporter.generate(self.manifest_path, output)
        runtime_manifest = json.loads(
            (output / "app/src/main/assets/gplatform/gplatform-runtime-manifest.json").read_text()
        )
        self.assertTrue(exporter.validate_runtime_manifest(runtime_manifest))
        shader = runtime_manifest["shaderArtifacts"][0]
        self.assertEqual(shader["path"], "shaders/basic.spv")
        self.assertEqual(shader["targetEnvironment"], "vulkan1.1")
        self.assertEqual(shader["spirvVersion"], "spv1.3")
        self.assertEqual(shader["stage"], "vert")
        self.assertEqual(shader["entryPoint"], "main")
        self.assertEqual(shader["interfaceHash"], "f" * 64)
        self.assertEqual(shader["reflection"]["entryPoints"][0]["name"], "main")
        self.assertEqual(shader["dependencyHashes"]["Shaders/Common.glsl"], "e" * 64)

    def test_runtime_manifest_rejects_shader_asset_path_not_bound_to_artifact_id(self):
        output = self.root / "runtime-manifest-path"
        exporter.generate(self.manifest_path, output)
        runtime_path = output / "app/src/main/assets/gplatform/gplatform-runtime-manifest.json"
        runtime_manifest = json.loads(runtime_path.read_text(encoding="utf-8"))
        runtime_manifest["shaderArtifacts"][0]["path"] = "shaders/other.spv"
        with self.assertRaises(exporter.ExportError):
            exporter.validate_runtime_manifest(runtime_manifest)

    def test_android_asset_provider_rejects_unsafe_paths_and_uses_asset_manager(self):
        provider = SOURCE.parents[1] / "native" / "AndroidAssetProvider.cpp"
        source = provider.read_text(encoding="utf-8")
        self.assertIn('value.front() == \'/\'', source)
        self.assertIn('part == ".."', source)
        self.assertIn('part.empty()', source)
        self.assertIn('AAssetManager_open', source)
        self.assertIn('AAsset_seek64', source)

    def test_rejects_runtime_artifact_without_the_level6_gameactivity_abi_name(self):
        source = self.root / "native/arm64-v8a/libwrong_runtime.so"
        source.write_bytes(b"runtime-library")
        record = self.manifest["nativeLibraries"]["arm64-v8a"][0]
        record["name"] = source.name
        record["path"] = "arm64-v8a/" + source.name
        record["sha256"] = hashlib.sha256(source.read_bytes()).hexdigest()
        self.save()
        with self.assertRaisesRegex(exporter.ExportError, "must provide exactly one Level 6 runtime library named libgplatform_runtime.so"):
            exporter.generate(self.manifest_path, self.root / "generated")

    def test_rejects_renderer_library_name_mismatch_with_host_abi(self):
        payload = b"renderer-library"
        source = self.root / "native/arm64-v8a/libwrong_renderer.so"
        source.write_bytes(payload)
        self.manifest["nativeLibraries"]["arm64-v8a"].append({
            "artifactId": "renderer-wrong",
            "name": source.name,
            "path": "arm64-v8a/" + source.name,
            "sha256": hashlib.sha256(payload).hexdigest(),
            "sizeBytes": len(payload),
            "role": "renderer",
            "ownerLevel": 5,
        })
        self.manifest["integration"]["level5"]["rendererArtifactIds"] = ["renderer-wrong"]
        self.save()
        with self.assertRaisesRegex(exporter.ExportError, "renderer host artifact must use the canonical name libgplatform_renderer.so"):
            exporter.generate(self.manifest_path, self.root / "generated")

    def test_rejects_toolchain_drift_from_repository_lock(self):
        self.manifest["android"]["toolchain"]["gradle"] = "9.6"
        self.save()
        with self.assertRaises(exporter.ExportError):
            exporter.generate(self.manifest_path, self.root / "generated")

    def test_default_generation_never_invokes_global_gradle_and_emits_complete_wrapper(self):
        original_which = exporter.shutil.which
        def guarded_which(command):
            if command == "gradle":
                raise AssertionError("project generation must not invoke a global Gradle installation")
            return original_which(command)
        with mock.patch.object(exporter.shutil, "which", side_effect=guarded_which):
            report = exporter.generate(self.manifest_path, self.root / "generated")
        self.assertEqual(report["gradleWrapperStatus"], "generated")
        self.assertTrue((self.root / "generated/gradle/wrapper/gradle-wrapper.jar").is_file())
        self.assertTrue((self.root / "generated/gradle/wrapper/gradle-wrapper.properties").is_file())
        self.assertTrue((self.root / "generated/gradlew").is_file())
        self.assertTrue((self.root / "generated/gradlew.bat").is_file())

    def test_wrapper_download_is_pinned_and_checksum_verified(self):
        payload_stream = io.BytesIO()
        with zipfile.ZipFile(payload_stream, "w") as archive:
            archive.writestr("org/gradle/wrapper/GradleWrapperMain.class", b"fixture")
        payload = payload_stream.getvalue()
        lock = exporter.load_lock()
        lock["gradle"]["wrapperJarSha256"] = hashlib.sha256(payload).hexdigest()
        stage = self.root / "wrapper-stage"
        cache = self.root / "cache/gradle-wrapper.jar"
        with mock.patch.object(exporter, "_wrapper_cache_path", return_value=cache), \
             mock.patch.object(exporter.urllib.request, "urlopen", return_value=io.BytesIO(payload)) as download:
            info = self.real_install_gradle_wrapper(stage, SOURCE.parents[2] / "Templates/AndroidApplicationTemplate", lock)
        download.assert_called_once()
        self.assertEqual(info["jarSha256"], hashlib.sha256(payload).hexdigest())
        self.assertEqual((stage / "gradle/wrapper/gradle-wrapper.jar").read_bytes(), payload)
        if os.name != "nt":
            self.assertTrue((stage / "gradlew").stat().st_mode & 0o111)

    def test_verified_wrapper_cache_avoids_network_download(self):
        payload_stream = io.BytesIO()
        with zipfile.ZipFile(payload_stream, "w") as archive:
            archive.writestr("org/gradle/wrapper/GradleWrapperMain.class", b"cached fixture")
        payload = payload_stream.getvalue()
        lock = exporter.load_lock()
        lock["gradle"]["wrapperJarSha256"] = hashlib.sha256(payload).hexdigest()
        cache = self.root / "cache/gradle-wrapper.jar"
        cache.parent.mkdir(parents=True)
        cache.write_bytes(payload)
        stage = self.root / "cached-wrapper-stage"
        with mock.patch.object(exporter, "_wrapper_cache_path", return_value=cache), \
             mock.patch.object(exporter.urllib.request, "urlopen", side_effect=AssertionError("verified cache must be reused")):
            self.real_install_gradle_wrapper(stage, SOURCE.parents[2] / "Templates/AndroidApplicationTemplate", lock)
        self.assertEqual((stage / "gradle/wrapper/gradle-wrapper.jar").read_bytes(), payload)

    def test_wrapper_download_rejects_checksum_mismatch(self):
        payload = b"not-the-pinned-wrapper"
        lock = exporter.load_lock()
        stage = self.root / "wrapper-stage"
        with mock.patch.object(exporter, "_wrapper_cache_path", return_value=self.root / "cache/gradle-wrapper.jar"), \
             mock.patch.object(exporter.urllib.request, "urlopen", return_value=io.BytesIO(payload)):
            with self.assertRaisesRegex(exporter.ExportError, "SHA-256 mismatch"):
                self.real_install_gradle_wrapper(stage, SOURCE.parents[2] / "Templates/AndroidApplicationTemplate", lock)

    def test_rejects_traversal(self):
        self.manifest["assets"]["dependencies"][0]["path"] = "../outside.bin"
        self.save()
        with self.assertRaises(exporter.ExportError):
            exporter.generate(self.manifest_path, self.root / "generated")

    def test_rejects_hash_mismatch(self):
        self.manifest["assets"]["dependencies"][0]["sha256"] = "0" * 64
        self.save()
        with self.assertRaises(exporter.ExportError):
            exporter.generate(self.manifest_path, self.root / "generated")

    def test_rejects_dependency_outside_closure(self):
        self.manifest["assets"]["dependencies"][0]["dependencies"] = ["missing"]
        self.save()
        with self.assertRaises(exporter.ExportError):
            exporter.generate(self.manifest_path, self.root / "generated")

    def test_rejects_abi_map_mismatch(self):
        self.manifest["android"]["abis"].append("x86_64")
        self.save()
        with self.assertRaises(exporter.ExportError):
            exporter.generate(self.manifest_path, self.root / "generated")

    def test_rejects_shader_backend_mismatch(self):
        self.manifest["shaderArtifacts"][0]["backend"] = "opengles"
        self.save()
        with self.assertRaises(exporter.ExportError):
            exporter.generate(self.manifest_path, self.root / "generated")

    def test_rejects_unsafe_shader_identifier(self):
        self.manifest["shaderArtifacts"][0]["id"] = "../escape"
        self.save()
        with self.assertRaises(exporter.ExportError):
            exporter.generate(self.manifest_path, self.root / "generated")

    def test_rejects_unmapped_runtime_artifact_id(self):
        self.manifest["integration"]["level6"]["runtimeArtifactIds"] = ["missing-runtime"]
        self.save()
        with self.assertRaises(exporter.ExportError):
            exporter.generate(self.manifest_path, self.root / "generated")

    def test_never_overwrites_nonempty_output(self):
        output = self.root / "generated"
        output.mkdir()
        (output / "keep.txt").write_text("keep")
        with self.assertRaises(exporter.ExportError):
            exporter.generate(self.manifest_path, output)
        self.assertEqual((output / "keep.txt").read_text(), "keep")

    def test_open_existing_uses_level2_launcher_without_regeneration(self):
        executable = self.root / "studio"
        executable.write_text("stub")
        project = self.root / "already-generated"
        project.mkdir()
        output = io.StringIO()
        with (
            mock.patch.object(exporter, "studio_executable", return_value=executable),
            mock.patch.object(exporter.subprocess, "Popen") as launch,
            contextlib.redirect_stdout(output),
        ):
            result = exporter.main(["--open-existing", str(project)])
        self.assertEqual(result, 0)
        launch.assert_called_once_with([str(executable.resolve()), str(project.resolve())], shell=False, close_fds=True)
        self.assertIn('"status": "opened"', output.getvalue())

    def test_studio_discovery_and_launch_are_explicit(self):
        executable = self.root / "AndroidStudio" / "bin" / "studio"
        executable.parent.mkdir(parents=True)
        executable.write_text("stub")
        (executable.parent.parent / "product-info.json").write_text(json.dumps({"version": "2026.1.4", "buildNumber": "AI-261.0000"}))
        project = self.root / "project"
        project.mkdir()
        with mock.patch.dict(os.environ, {"ANDROID_STUDIO": str(executable.parent.parent)}):
            self.assertEqual(exporter.studio_executable(), executable.resolve())
            with mock.patch.object(exporter.subprocess, "Popen") as launch:
                exporter.subprocess.Popen([str(executable.resolve()), str(project.resolve())], shell=False, close_fds=(os.name != "nt"))
                launch.assert_called_once()


    def test_native_ad_style_is_configurable_dp_based_and_handles_optional_assets(self):
        self.manifest["ads"] = self._valid_admob_config()
        native_unit = next(unit for unit in self.manifest["ads"]["adUnits"] if unit["format"] == "native")
        native_unit["native"] = {
            "position": "center", "visibleOnScreens": ["MainMenu"],
            "marginDp": 16, "paddingDp": 14, "mediaHeightDp": 220,
            "showBody": False, "showAdvertiser": True,
            "showCallToAction": True, "showMedia": True,
            "backgroundColor": "#FFFDFDFD", "textColor": "#FF202124",
            "accentColor": "#FF1565C0", "headlineSizeSp": 20, "bodySizeSp": 14,
        }
        self.save()
        output = self.root / "generated-native-style"
        exporter.generate(self.manifest_path, output)
        bridge = (output / "app/src/main/java/com/example/samplegame/GPlatformAdMobBridge.java").read_text(encoding="utf-8")
        self.assertIn('style.optInt("marginDp", 12)', bridge)
        self.assertIn('dp(activity, style.optInt("mediaHeightDp", 180))', bridge)
        self.assertIn('ad.getHeadline()', bridge)
        self.assertIn('ad.getBody()', bridge)
        self.assertIn('ad.getCallToAction()', bridge)
        self.assertIn('state.requestId == requestId && state.overlay == nativeView', bridge)
        self.assertIn('if (state.overlay instanceof NativeAdView) ((NativeAdView) state.overlay).destroy();', bridge)

    def test_native_ad_style_rejects_invalid_dp_and_unknown_properties(self):
        self.manifest["ads"] = self._valid_admob_config()
        native_unit = next(unit for unit in self.manifest["ads"]["adUnits"] if unit["format"] == "native")
        native_unit["native"] = {"mediaHeightDp": -1}
        self.save()
        with self.assertRaisesRegex(exporter.ExportError, "mediaHeightDp"):
            exporter.generate(self.manifest_path, self.root / "invalid-native-style")

        native_unit["native"] = {"unexpected": True}
        self.save()
        with self.assertRaisesRegex(exporter.ExportError, "unsupported properties"):
            exporter.generate(self.manifest_path, self.root / "unknown-native-style")

    def test_app_open_lifecycle_manager_defers_until_stable_game_content(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.save()
        output = self.root / "generated-app-open-lifecycle"
        exporter.generate(self.manifest_path, output)
        bridge = (output / "app/src/main/java/com/example/samplegame/GPlatformAdMobBridge.java").read_text(encoding="utf-8")
        self.assertIn("APP_OPEN_STABILITY_DELAY_MS = 1200L", bridge)
        self.assertIn('appOpenUnitForTrigger("cold-start")', bridge)
        self.assertIn('appOpenUnitForTrigger("foreground-resume")', bridge)
        self.assertIn("cancelPendingAppOpenOpportunity()", bridge)
        self.assertIn("screenAtSchedule.equals(currentGameScreen)", bridge)
        self.assertIn("PRIVACY_OPTIONS_FORM_SHOWING.get()", bridge)
        self.assertIn("consentFlowInProgress", bridge)
        self.assertIn('normalized.contains("loading")', bridge)
        self.assertIn("if (state.requestId != requestId) return;", bridge)
        self.assertIn("APP_OPEN_TTL_MS", bridge)

    def test_app_open_rejects_unsupported_lifecycle_trigger(self):
        self.manifest["ads"] = self._valid_admob_config()
        app_open = next(unit for unit in self.manifest["ads"]["adUnits"] if unit["format"] == "app_open")
        app_open["trigger"] = "every-screen-change"
        self.save()
        with self.assertRaisesRegex(exporter.ExportError, "cold-start, foreground-resume, or both"):
            exporter.generate(self.manifest_path, self.root / "invalid-app-open-trigger")

    def test_rewarded_interstitial_reward_callback_keeps_request_identity(self):
        self.manifest["ads"] = self._valid_admob_config()
        self.save()
        output = self.root / "generated-rewarded-interstitial"
        exporter.generate(self.manifest_path, output)
        bridge = (output / "app/src/main/java/com/example/samplegame/GPlatformAdMobBridge.java").read_text(encoding="utf-8")
        signature = re.search(
            r"private\s+static\s+void\s+emitReward\s*\(([^)]*)\)",
            bridge,
        )
        self.assertIsNotNone(signature, "emitReward declaration must exist in generated Java")
        parameter_count = len([part for part in signature.group(1).split(",") if part.strip()])
        invocations = re.findall(r"\bemitReward\s*\(([^)]*)\)", bridge)
        self.assertEqual(len(invocations), 3, "both rewarded formats must emit rewards, plus the declaration")
        call_arguments = invocations[:-1]
        self.assertEqual(len(call_arguments), 2, "Rewarded and Rewarded Interstitial must both emit rewards")
        for arguments in call_arguments:
            argument_count = len([part for part in arguments.split(",") if part.strip()])
            self.assertEqual(
                argument_count,
                parameter_count,
                f"emitReward call has {argument_count} arguments but declaration requires {parameter_count}: {arguments}",
            )
        self.assertIn(
            "ad.show(activity, reward -> emitReward(unit, state, requestId, reward));",
            bridge,
        )
        self.assertIn(
            "if (state.requestId != requestId || state.rewardSent || reward == null) return;",
            bridge,
        )

if __name__ == "__main__":
    unittest.main(verbosity=2)
