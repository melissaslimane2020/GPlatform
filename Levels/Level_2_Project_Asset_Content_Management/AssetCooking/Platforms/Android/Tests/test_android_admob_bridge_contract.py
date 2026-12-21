#!/usr/bin/env python3
"""SDK-independent static contracts for the generated GMA Next-Gen Java bridge."""
from __future__ import annotations

import re
import unittest
from pathlib import Path

BRIDGE = (
    Path(__file__).resolve().parents[1]
    / "Templates/AndroidApplicationTemplate/app/src/main/java/com/gplatform/exportedgame/GPlatformAdMobBridge.java.in"
)


class AndroidAdMobBridgeContractTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.source = BRIDGE.read_text(encoding="utf-8")

    def test_reward_callback_has_one_four_argument_contract(self):
        self.assertRegex(
            self.source,
            r"private static void emitReward\(Unit unit, UnitState state, long requestId, RewardItem reward\)",
        )
        calls = re.findall(r"emitReward\(([^()]*)\)\)?;", self.source)
        self.assertEqual(
            calls,
            ["unit, state, requestId, reward", "unit, state, requestId, reward"],
            "Rewarded and Rewarded Interstitial must both pass request state and generation",
        )

    def test_each_gma_format_uses_matching_next_gen_load_callback_type(self):
        expected = {
            "InterstitialAd": r"AdLoadCallback<InterstitialAd>",
            "RewardedAd": r"AdLoadCallback<RewardedAd>",
            "RewardedInterstitialAd": r"AdLoadCallback<RewardedInterstitialAd>",
            "AppOpenAd": r"AdLoadCallback<AppOpenAd>",
            "BannerAd": r"AdLoadCallback<BannerAd>",
        }
        for ad_type, callback in expected.items():
            with self.subTest(ad_type=ad_type):
                self.assertIn(ad_type + ".load(", self.source) if ad_type != "BannerAd" else self.assertIn(
                    "AdLoadCallback<BannerAd>", self.source
                )
                self.assertRegex(self.source, callback)

        self.assertIn("NativeAdLoader.load(request, new NativeAdLoaderCallback()", self.source)
        self.assertIn("ad.show(activity, reward -> emitReward(unit, state, requestId, reward));", self.source)
        self.assertEqual(self.source.count("ad.show(activity, reward -> emitReward(unit, state, requestId, reward));"), 2)

    def test_gma_next_gen_event_callback_types_and_methods_are_consistent(self):
        callback_types = (
            "BannerAdEventCallback",
            "InterstitialAdEventCallback",
            "RewardedAdEventCallback",
            "RewardedInterstitialAdEventCallback",
            "AppOpenAdEventCallback",
            "NativeAdEventCallback",
            "NativeAdLoaderCallback",
        )
        for callback_type in callback_types:
            with self.subTest(callback_type=callback_type):
                self.assertIn(callback_type + "()", self.source)

        for method_name in (
            "onAdLoaded",
            "onAdFailedToLoad",
            "onNativeAdLoaded",
            "onAdShowedFullScreenContent",
            "onAdDismissedFullScreenContent",
            "onAdFailedToShowFullScreenContent",
        ):
            with self.subTest(method_name=method_name):
                self.assertIn(method_name, self.source)
        self.assertIn("FullScreenContentError error", self.source)
        self.assertIn("OnUserEarnedRewardListener", self.source)

    def test_fullscreen_event_callbacks_are_request_generation_guarded(self):
        for callback in (
            "onAdShowedFullScreenContent",
            "onAdImpression",
            "onAdClicked",
            "onAdDismissedFullScreenContent",
            "onAdFailedToShowFullScreenContent",
        ):
            with self.subTest(callback=callback):
                self.assertIn(callback, self.source)
        for callback in (
            "onAdDismissedFullScreenContent",
            "onAdFailedToShowFullScreenContent",
        ):
            matches = re.findall(
                rf"@Override public void {callback}\([^)]*\) \{{([^}}]*)\}}",
                self.source,
            )
            self.assertGreaterEqual(len(matches), 4, callback)
            for body in matches:
                self.assertIn("state.requestId != requestId", body, callback)

        # Every one-line show/impression/click callback must reject an obsolete request.
        for callback, event in (
            ("onAdShowedFullScreenContent", "SHOWN"),
            ("onAdImpression", "IMPRESSION"),
            ("onAdClicked", "CLICKED"),
        ):
            matches = re.findall(
                rf"@Override public void {callback}\(\) \{{([^}}]*)\}}",
                self.source,
            )
            self.assertGreaterEqual(len(matches), 3, callback)
            for body in matches:
                self.assertIn("state.requestId == requestId", body, callback)
                self.assertIn(event, body, callback)

    def test_teardown_invalidates_request_before_destroying_sdk_objects(self):
        teardown = self.source.split("private static void destroyState(UnitState state)", 1)[1]
        self.assertLess(teardown.index("state.requestId = 0;"), teardown.index("state.bannerView.destroy();"))
        self.assertIn("state.ad = null;", teardown)
        self.assertIn("state.nativeAd = null;", teardown)

    def test_queued_show_rejects_recreated_or_finishing_activity(self):
        self.assertIn("activityRef.get() != activity || activity.isFinishing()", self.source)

    def test_ump_debug_geography_uses_current_regions_and_keeps_legacy_alias(self):
        for geography in ("EEA", "OTHER", "REGULATED_US_STATE", "REGULATED_OTHER", "NOT_EEA"):
            with self.subTest(geography=geography):
                self.assertIn(f'"{geography}"', self.source)
        self.assertIn("DEBUG_GEOGRAPHY_OTHER", self.source)
        self.assertNotIn("DEBUG_GEOGRAPHY_NOT_EEA", self.source)

    def test_ump_failures_use_normalized_error_components(self):
        for operation in ("ConsentInfoUpdate", "ConsentForm"):
            self.assertIn(f'recordError("{operation}", error)', self.source)
        self.assertIn("emitPrivacyOptionsResult(boolean success, int errorCode, String message)", self.source)
        self.assertIn("emitPrivacyOptionsResult(error == null, error == null ? 0 : error.getErrorCode()", self.source)
        self.assertIn("emitPrivacyOptionsResult(false, -1, exception.getMessage())", self.source)
        self.assertIn('lastError = "UMP/PrivacyOptions failed ("', self.source)
        self.assertIn('emitSdkDiagnostic(SDK_ADAPTER_STATUS', self.source)

    def test_privacy_form_results_share_one_normalized_event_path(self):
        self.assertIn('emit("__gplatform_privacy__", 0L,', self.source)
        self.assertIn('success ? PRIVACY_OPTIONS_COMPLETED : PRIVACY_OPTIONS_FAILED', self.source)
        self.assertIn('"UMP/PrivacyOptions"', self.source)
        self.assertIn("PRIVACY_OPTIONS_FORM_SHOWING.compareAndSet(false, true)", self.source)
        self.assertIn("privacyOptionsRequired", self.source)

    def test_ump_debug_geography_mapping_is_test_only_and_complete(self):
        self.assertIn("static int consentDebugGeography(String geography)", self.source)
        for geography in ("EEA", "OTHER", "REGULATED_US_STATE", "REGULATED_OTHER"):
            self.assertIn(f'"{geography}".equals(geography)', self.source)
        self.assertIn("DEBUG_GEOGRAPHY_REGULATED_US_STATE", self.source)
        self.assertIn("DEBUG_GEOGRAPHY_REGULATED_OTHER", self.source)
        self.assertIn("DEBUG_SETTINGS_ALLOWED && isTestMode()", self.source)


if __name__ == "__main__":
    unittest.main(verbosity=2)
