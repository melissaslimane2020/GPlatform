#!/usr/bin/env python3
"""Static contract tests for the Android Studio native diagnostics template."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
TEMPLATE = ROOT / "Templates/AndroidApplicationTemplate"
GRADLE = (TEMPLATE / "app/build.gradle.kts").read_text(encoding="utf-8")
CMAKE = (TEMPLATE / "app/src/main/cpp/CMakeLists.txt").read_text(encoding="utf-8")
HOST = (TEMPLATE / "app/src/main/cpp/GameActivityHost.cpp").read_text(encoding="utf-8")
DIAGNOSTICS = (TEMPLATE / "app/src/main/cpp/GPlatformAndroidDiagnostics.cpp").read_text(encoding="utf-8")
HEADER = (TEMPLATE / "app/src/main/cpp/GPlatformAndroidDiagnostics.hpp").read_text(encoding="utf-8")
RENDERER = (ROOT.parents[3] / "Level_5_Rendering_and_3D_Engine/VulkanBackend/AndroidGraphicsBackend.cpp").read_text(encoding="utf-8")
RENDERER_CMAKE = (ROOT.parents[3] / "Level_5_Rendering_and_3D_Engine/VulkanBackend/CMakeLists.txt").read_text(encoding="utf-8")
NATIVE_BUILD = (ROOT / "Exporter/python/gplatform_android_native_build.py").read_text(encoding="utf-8")
PROFILE_MANIFEST = (TEMPLATE / "app/src/profile/AndroidManifest.xml").read_text(encoding="utf-8")
AUDIO_ENGINE = (ROOT.parents[3] / "Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/src/Audio/AudioEngine.cpp").read_text(encoding="utf-8")
AUDIO_CMAKE = (ROOT.parents[3] / "Level_7_Audio_Engine_and_Audio_Workstation/Engine/CMakeLists.txt").read_text(encoding="utf-8")


class AndroidDiagnosticsTemplateTests(unittest.TestCase):
    def test_debug_variant_is_debuggable_and_has_full_symbols(self):
        self.assertIn("isDebuggable = true", GRADLE)
        debug_block = GRADLE.split("debug {", 1)[1].split("release {", 1)[0]
        self.assertNotIn("debugSymbolLevel", debug_block)
        self.assertIn('"-O0", "-g3"', debug_block)

    def test_profile_variant_is_non_debuggable_and_profileable(self):
        profile_block = GRADLE.split('create("profile") {', 1)[1].split("    }", 1)[0]
        self.assertIn("isDebuggable = false", profile_block)
        self.assertIn("isJniDebuggable = false", profile_block)
        self.assertIn('debugSymbolLevel = "FULL"', profile_block)
        self.assertIn('<profileable android:shell="true" />', PROFILE_MANIFEST)
        self.assertNotIn("<profileable", (TEMPLATE / "app/src/main/AndroidManifest.xml").read_text(encoding="utf-8"))

    def test_release_retains_symbol_archive_configuration(self):
        release_block = GRADLE.split("release {", 1)[1].split("    }\n\n    packaging", 1)[0]
        self.assertIn('debugSymbolLevel = "FULL"', release_block)
        self.assertIn('"-O2", "-g"', release_block)

    def test_diagnostics_source_is_compiled_into_game_library(self):
        self.assertIn("GPlatformAndroidDiagnostics.cpp", CMAKE)
        self.assertIn("GPlatformAndroidDiagnostics.hpp", HOST)

    def test_log_contract_contains_severity_subsystem_and_correlation(self):
        for token in ("severity=", "subsystem=", "correlation_id=", "thread=", "event="):
            self.assertIn(token, DIAGNOSTICS)
        for subsystem in ("AndroidHost", "Runtime", "Renderer", "Assets", "Audio", "Exporter"):
            self.assertIn(subsystem, DIAGNOSTICS)

    def test_host_records_lifecycle_transitions_without_frame_spam(self):
        for event in ("activity_started", "activity_resumed", "activity_paused",
                      "activity_stopped", "window_focus_gained", "window_focus_lost",
                      "native_surface_created", "native_surface_destroyed"):
            self.assertIn(event, HOST)
        self.assertIn("ALooper_pollOnce", HOST)
        self.assertIn('pthread_setname_np(pthread_self(), "GPlatform.Main")', HOST)
        self.assertNotIn("while (true)", HOST)

    def test_profile_build_compiles_renderer_trace_markers(self):
        self.assertIn('configure.append("-DGPLATFORM_ANDROID_TRACE_INSTRUMENTATION=ON")', NATIVE_BUILD)
        self.assertIn("GPLATFORM_ANDROID_TRACE_INSTRUMENTATION", RENDERER_CMAKE)
        for marker in ("GPlatform.Renderer.PresentClear",
                       "GPlatform.Renderer.GLES.PresentClear",
                       "GPlatform.Renderer.Vulkan.AcquireImage",
                       "GPlatform.Renderer.Vulkan.QueueSubmit",
                       "GPlatform.Renderer.Vulkan.QueuePresent"):
            self.assertIn(marker, RENDERER)

    def test_diagnostics_explicitly_excludes_realtime_callbacks(self):
        self.assertIn("audio/render real-time callbacks", DIAGNOSTICS)
        self.assertIn("noexcept", HEADER)

    def test_audio_callback_has_stable_thread_name_and_sampled_profile_trace(self):
        self.assertIn('pthread_setname_np(pthread_self(), "GPlatform.Audio")', AUDIO_ENGINE)
        self.assertIn("GPlatform.Audio.DSPCallback.Sampled", AUDIO_ENGINE)
        self.assertIn("(dsp->callbackCount.load(std::memory_order_relaxed) & 0x3fu) == 0", AUDIO_ENGINE)
        self.assertIn("ATrace_endSection()", AUDIO_ENGINE)
        self.assertIn("if(ANDROID AND GPLATFORM_ANDROID_TRACE_INSTRUMENTATION)", AUDIO_CMAKE)
        self.assertIn("target_compile_definitions(GPlatformAudio PRIVATE GPLATFORM_ANDROID_TRACE_INSTRUMENTATION=1)", AUDIO_CMAKE)


if __name__ == "__main__":
    unittest.main(verbosity=2)
