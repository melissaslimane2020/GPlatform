#include "GPlatform/Audio/AudioEngine.hpp"
#include "GPlatform/Audio/AudioVoicePriorityPolicy.hpp"
#include "GPlatform/Audio/AudioPlaybackC.h"
#include "GPlatform/Audio/AudioPlaybackQueue.hpp"
#include "GPlatform/AudioDSP/AudioDspChain.hpp"
#include "GPlatform/Audio/AudioWaveform.hpp"
#include "GPlatform/Audio/AudioWaveformEditor.hpp"
#include "GPlatform/Audio/AudioAutomation.hpp"
#include "GPlatform/Audio/AudioUndoRedo.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <vector>
#include <system_error>
#include <atomic>
#include <chrono>
#include <thread>
#include <utility>


namespace
{
    void WriteU16(std::ofstream& out, std::uint16_t value)
    {
        out.put(static_cast<char>(value & 0xff));
        out.put(static_cast<char>((value >> 8) & 0xff));
    }
    void WriteU32(std::ofstream& out, std::uint32_t value)
    {
        out.put(static_cast<char>(value & 0xff));
        out.put(static_cast<char>((value >> 8) & 0xff));
        out.put(static_cast<char>((value >> 16) & 0xff));
        out.put(static_cast<char>((value >> 24) & 0xff));
    }
    void WriteTestWave(const std::filesystem::path& path)
    {
        constexpr std::uint32_t sampleRate = 48000;
        constexpr std::uint32_t frames = 4800;
        constexpr std::uint32_t dataBytes = frames * 2;
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        assert(out);
        out.write("RIFF", 4); WriteU32(out, 36 + dataBytes);
        out.write("WAVEfmt ", 8); WriteU32(out, 16);
        WriteU16(out, 1); WriteU16(out, 1);
        WriteU32(out, sampleRate); WriteU32(out, sampleRate * 2);
        WriteU16(out, 2); WriteU16(out, 16);
        out.write("data", 4); WriteU32(out, dataBytes);
        for (std::uint32_t i = 0; i < frames; ++i)
            WriteU16(out, static_cast<std::uint16_t>(static_cast<std::int16_t>((i % 100) * 200 - 10000)));
        out.flush();
        assert(out);
    }
    struct TimelineRaceContext
    {
        std::atomic<std::uint64_t> callbackInvocations{0};
    };

    void TimelineRaceCallback(void* opaque, float* output, std::uint32_t frames,
        std::uint32_t channels, std::uint32_t, std::uint64_t) noexcept
    {
        auto* context = static_cast<TimelineRaceContext*>(opaque);
        if (context == nullptr || output == nullptr) return;
        context->callbackInvocations.fetch_add(1, std::memory_order_relaxed);
        std::fill_n(output, static_cast<std::size_t>(frames) * channels, 0.0f);
    }

    struct CallbackStressContext
    {
        std::atomic<std::uint64_t> invocations{0};
        std::atomic<std::uint64_t> renderedFrames{0};
        std::atomic<std::uint64_t> audibleBlocks{0};
        std::atomic<std::uint64_t> delayedSilenceBlocks{0};
        std::atomic<std::uint64_t> failedSourceSilenceBlocks{0};
        std::atomic<std::uint64_t> deadlineMisses{0};
        std::atomic<std::uint64_t> maxCallbackNanoseconds{0};
        std::atomic<bool> decoderReady{false};
        std::atomic<bool> sourceFailed{false};
    };

    // This deliberately small callback models the real-time boundary: the decoder,
    // filesystem and UI workers only publish atomic state and never run in this function.
    void CallbackStressCallback(void* opaque, float* output, std::uint32_t frames,
        std::uint32_t channels, std::uint32_t sampleRate, std::uint64_t) noexcept
    {
        const auto started = std::chrono::steady_clock::now();
        auto* context = static_cast<CallbackStressContext*>(opaque);
        if (context == nullptr || output == nullptr || sampleRate == 0) return;

        const bool failed = context->sourceFailed.load(std::memory_order_acquire);
        const bool ready = context->decoderReady.load(std::memory_order_acquire);
        const bool audible = ready && !failed;
        std::fill_n(output, static_cast<std::size_t>(frames) * channels,
            audible ? 0.125f : 0.0f);
        if (audible) context->audibleBlocks.fetch_add(1, std::memory_order_relaxed);
        else if (failed) context->failedSourceSilenceBlocks.fetch_add(1, std::memory_order_relaxed);
        else context->delayedSilenceBlocks.fetch_add(1, std::memory_order_relaxed);

        context->invocations.fetch_add(1, std::memory_order_relaxed);
        context->renderedFrames.fetch_add(frames, std::memory_order_relaxed);
        const auto elapsed = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - started).count());
        auto maximum = context->maxCallbackNanoseconds.load(std::memory_order_relaxed);
        while (elapsed > maximum &&
            !context->maxCallbackNanoseconds.compare_exchange_weak(
                maximum, elapsed, std::memory_order_relaxed, std::memory_order_relaxed)) {}
        const auto budget = static_cast<std::uint64_t>(frames) * 1000000000ull / sampleRate;
        if (elapsed > budget)
            context->deadlineMisses.fetch_add(1, std::memory_order_relaxed);
    }

    void WriteStreamingTestWave(const std::filesystem::path& path)
    {
        constexpr std::uint32_t sampleRate = 48000;
        constexpr std::uint32_t frames = sampleRate * 60;
        constexpr std::uint32_t dataBytes = frames * 2;
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        assert(out);
        out.write("RIFF", 4); WriteU32(out, 36 + dataBytes);
        out.write("WAVEfmt ", 8); WriteU32(out, 16);
        WriteU16(out, 1); WriteU16(out, 1);
        WriteU32(out, sampleRate); WriteU32(out, sampleRate * 2);
        WriteU16(out, 2); WriteU16(out, 16);
        out.write("data", 4); WriteU32(out, dataBytes);
        for (std::uint32_t i = 0; i < frames; ++i) {
            const auto sample = static_cast<std::int16_t>(std::sin(
                2.0 * 3.14159265358979323846 * 440.0 * i / sampleRate) * 12000.0);
            WriteU16(out, static_cast<std::uint16_t>(sample));
        }
        out.flush();
        assert(out);
    }
}

int main()
{
    using namespace GPlatform::Audio;
    // Invalid callback and effect budgets are rejected before engine initialization.
    {
        AudioEngine invalidFrameEngine;
        AudioEngineConfig invalidFrameConfig{};
        invalidFrameConfig.noDevice = true;
        invalidFrameConfig.maxCallbackFrames = 63;
        assert(!invalidFrameEngine.Initialize(invalidFrameConfig));

        AudioEngine invalidEffectEngine;
        AudioEngineConfig invalidEffectConfig{};
        invalidEffectConfig.noDevice = true;
        invalidEffectConfig.maxEffectsPerBus = static_cast<unsigned int>(AudioDspChain::MaxEffects + 1);
        assert(!invalidEffectEngine.Initialize(invalidEffectConfig));

        AudioEngine invalidChannelEngine;
        AudioEngineConfig invalidChannelConfig{};
        invalidChannelConfig.noDevice = true;
        invalidChannelConfig.channels = 9;
        assert(!invalidChannelEngine.Initialize(invalidChannelConfig));

        AudioEngine invalidVoiceEngine;
        AudioEngineConfig invalidVoiceConfig{};
        invalidVoiceConfig.noDevice = true;
        invalidVoiceConfig.maxVoices = 4097;
        assert(!invalidVoiceEngine.Initialize(invalidVoiceConfig));
    }
    {
        // The 64-bit frame clock never wraps. The terminal sentinel is reserved
        // for exhaustion and an overflowing block is rejected atomically.
        AudioFrameClock frameClock;
        std::uint64_t firstFrame = 99;
        std::uint64_t position = 0;
        assert(frameClock.TryAdvance(17, firstFrame) && firstFrame == 0);
        assert(frameClock.TryGetPosition(position) && position == 17);
        assert(frameClock.TryAdvance(AudioFrameClock::MaxPosition - 17, firstFrame));
        assert(firstFrame == 17);
        assert(frameClock.TryGetPosition(position) && position == AudioFrameClock::MaxPosition);
        assert(!frameClock.TryAdvance(1, firstFrame));
        assert(frameClock.IsExhausted());
        assert(!frameClock.TryGetPosition(position) && position == 0);
        assert(frameClock.GetPositionOrExhausted() == AudioFrameClock::ExhaustedValue);
        assert(!frameClock.TryAdvance(0, firstFrame));
        frameClock.Reset();
        assert(!frameClock.IsExhausted());
        assert(frameClock.TryGetPosition(position) && position == 0);

        // An advance that would cross the terminal boundary rejects the entire
        // block rather than publishing a partial frame range.
        AudioFrameClock overflowClock;
        assert(overflowClock.TryAdvance(AudioFrameClock::MaxPosition - 2, firstFrame));
        assert(!overflowClock.TryAdvance(3, firstFrame));
        assert(overflowClock.IsExhausted());

        // Concurrent producers receive disjoint, contiguous frame intervals.
        AudioFrameClock concurrentClock;
        std::array<std::vector<std::uint64_t>, 4> starts;
        std::array<std::thread, 4> producers;
        for (std::size_t producer = 0; producer < producers.size(); ++producer) {
            producers[producer] = std::thread([&, producer] {
                for (std::size_t block = 0; block < 1000; ++block) {
                    std::uint64_t start = 0;
                    assert(concurrentClock.TryAdvance(3, start));
                    starts[producer].push_back(start);
                }
            });
        }
        for (auto& producer : producers) producer.join();
        std::vector<std::uint64_t> orderedStarts;
        for (const auto& producerStarts : starts)
            orderedStarts.insert(orderedStarts.end(), producerStarts.begin(), producerStarts.end());
        std::sort(orderedStarts.begin(), orderedStarts.end());
        assert(orderedStarts.size() == 4000);
        for (std::size_t block = 0; block < orderedStarts.size(); ++block)
            assert(orderedStarts[block] == block * 3);
        assert(concurrentClock.TryGetPosition(position) && position == 12000);
    }
    {
        AudioClockMapping mapping{AudioClockDomain::WorkstationTimeline, AudioClockDomain::EngineMix, 48000, 44100, 48000, 44100};
        std::uint64_t mapped = 0;
        assert(mapping.MapSourceToTarget(96000, mapped) && mapped == 88200);
        assert(mapping.MapTargetToSource(88200, mapped) && mapped == 96000);
        AudioClockPosition timeline{AudioClockDomain::WorkstationTimeline, 96000, 48000, true};
        AudioClockPosition engineMix{};
        assert(mapping.MapSourceToTarget(timeline, engineMix));
        assert(engineMix.domain == AudioClockDomain::EngineMix && engineMix.framePosition == 88200);
        AudioClockPosition roundTrip{};
        assert(mapping.MapTargetToSource(engineMix, roundTrip));
        assert(roundTrip.domain == AudioClockDomain::WorkstationTimeline && roundTrip.framePosition == 96000);
        AudioClockPosition wrongDomain{AudioClockDomain::AudioSource, 96000, 48000, true};
        assert(!mapping.MapSourceToTarget(wrongDomain, engineMix));
        assert((AudioClockPosition{AudioClockDomain::WorkstationTimeline, 48000, 48000, true}.Seconds() == 1.0));

        // Frame-to-time remains an exact rational value at non-integral rates.
        AudioFrameTime frameTime{};
        assert(AudioFrameToTime(1, 3, frameTime));
        assert(frameTime.IsValid() && frameTime.wholeSeconds == 0);
        assert(frameTime.fractionalFrames == 1 && frameTime.sampleRate == 3);
        assert(std::abs(frameTime.Seconds() - (1.0 / 3.0)) < 1e-15);
        std::uint64_t frameTimeNanoseconds = 0;
        assert(frameTime.ToNanoseconds(frameTimeNanoseconds) && frameTimeNanoseconds == 333333333ull);

        // Derive the final timestamp from the absolute frame count, not by
        // repeatedly adding a rounded callback duration.
        constexpr std::uint64_t callbackFrames = 127;
        constexpr std::uint64_t callbackCount = 1000000;
        constexpr std::uint64_t totalFrames = callbackFrames * callbackCount;
        assert(AudioFrameToTime(totalFrames, 44100, frameTime));
        assert(frameTime.wholeSeconds == totalFrames / 44100);
        assert(frameTime.fractionalFrames == totalFrames % 44100);
        assert(frameTime.ToNanoseconds(frameTimeNanoseconds));
        assert(frameTimeNanoseconds ==
            (totalFrames / 44100) * 1000000000ull +
            ((totalFrames % 44100) * 1000000000ull) / 44100ull);

        assert(!AudioFrameToTime(1, 0, frameTime));
        assert(!frameTime.IsValid());
        frameTime = {(std::numeric_limits<std::uint64_t>::max)(), 0, 1, true};
        assert(!frameTime.ToNanoseconds(frameTimeNanoseconds));
        assert(frameTimeNanoseconds == 0);
        const auto exactClockTime =
            AudioClockPosition{AudioClockDomain::WorkstationTimeline, 1, 3, true}.Time();
        assert(exactClockTime.IsValid() && exactClockTime.fractionalFrames == 1 &&
            exactClockTime.sampleRate == 3);
        assert(!ConvertAudioFrameDelta(1, 0, 48000, mapped));
    }

    // Waveform data is measured from actual interleaved PCM and kept per channel.
    {
        constexpr std::size_t frames = 1024;
        std::vector<float> pcm(frames * 2);
        for (std::size_t frame = 0; frame < frames; ++frame) {
            pcm[frame * 2] = (frame & 1u) ? -0.5f : 0.5f;
            pcm[frame * 2 + 1] = 0.25f;
        }
        AudioWaveformData waveform;
        assert(waveform.Build(pcm, 48000, 2, 64));
        assert(!waveform.Empty());
        assert(waveform.FrameCount() == frames);
        assert(waveform.ChannelCount() == 2);
        assert(waveform.SampleRate() == 48000);
        assert(std::abs(waveform.DurationSeconds() - (1024.0 / 48000.0)) < 1e-9);
        assert(waveform.LevelCount() == 5);
        const auto* left = waveform.GetBucket(0, 0, 0);
        const auto* right = waveform.GetBucket(0, 1, 0);
        assert(left && right);
        assert(std::abs(left->peak - 0.5f) < 1e-6f);
        assert(std::abs(left->rms - 0.5f) < 1e-6f);
        assert(std::abs(right->peak - 0.25f) < 1e-6f);
        assert(std::abs(right->rms - 0.25f) < 1e-6f);
        const auto* coarseLeft = waveform.GetBucket(4, 0, 0);
        assert(coarseLeft && coarseLeft->frameCount == frames);
        assert(std::abs(coarseLeft->rms - 0.5f) < 1e-6f);
        assert(waveform.SelectLevelForPixelWidth(256.0) == 2);
        assert(waveform.GetBucket(99, 0, 0) == nullptr);
        assert(waveform.GetBucket(0, 2, 0) == nullptr);

        pcm[17] = std::numeric_limits<float>::quiet_NaN();
        assert(!waveform.Build(pcm, 48000, 2, 64));
        assert(waveform.Empty());
        assert(!waveform.Build({}, 48000, 2));
    }

    // Destructive waveform edits operate on real interleaved PCM and support bounded undo/redo.
    {
        const std::array<float, 12> source{ -0.8f, 0.8f, -0.4f, 0.4f, -0.2f, 0.2f,
            0.1f, -0.1f, 0.3f, -0.3f, 0.5f, -0.5f };
        AudioWaveformEditor editor;
        assert(editor.Load(source, 48000, 2));
        assert(editor.FrameCount() == 6 && !editor.IsDirty());
        editor.SetSelection({1, 5});
        assert(editor.ReverseSelection());
        assert(editor.IsDirty() && editor.FrameCount() == 6);
        assert(editor.Samples()[2] == 0.3f && editor.Samples()[3] == -0.3f);
        assert(editor.UndoAvailable() && editor.Undo());
        assert(editor.Samples()[2] == -0.4f && editor.Samples()[3] == 0.4f);
        assert(editor.Redo() && editor.Samples()[2] == 0.3f);
        assert(editor.CopySelection());
        assert(editor.PasteAtSelectionStart());
        assert(editor.FrameCount() == 10);
        assert(editor.Undo() && editor.FrameCount() == 6);
        assert(editor.CutSelection() && editor.FrameCount() == 2);
        assert(editor.Undo() && editor.FrameCount() == 6);
        editor.SetSelection({0, 6});
        assert(editor.FadeSelection(true));
        assert(std::abs(editor.Samples()[0]) < 1e-7f);
        assert(std::abs(editor.Samples()[10] - 0.5f) < 1e-6f);
        assert(editor.Undo());
        assert(editor.NormalizeSelection(0.5f));
        float peak = 0.0f;
        for (float value : editor.Samples()) peak = (std::max)(peak, std::abs(value));
        assert(std::abs(peak - 0.5f) < 1e-6f);
        assert(editor.Undo());
        std::vector<float> split;
        editor.SetSelection({2, 4});
        assert(editor.SplitSelection(split) && split.size() == 4);
        assert(!editor.TrimToSelection() == false);
        assert(editor.FrameCount() == 2);

        const auto savePath = std::filesystem::temp_directory_path() / "gplatform-waveform-edit-export.wav";
        std::error_code ignored;
        std::filesystem::remove(savePath, ignored);
        std::string saveError;
        assert(editor.SaveWavNew(savePath, &saveError));
        assert(!editor.IsDirty() && std::filesystem::file_size(savePath) == 44 + editor.Samples().size() * 2);
        assert(!editor.SaveWavNew(savePath, &saveError)); // Existing files are never overwritten.
        std::filesystem::remove(savePath, ignored);
        assert(!editor.Load(std::array<float, 2>{0.0f, std::numeric_limits<float>::infinity()}, 48000, 1));
    }


    // Shared project history restores the actual edited PCM samples, not waveform peaks.
    {
        const std::array<float, 8> original{0.1f,-0.1f,0.2f,-0.2f,0.3f,-0.3f,0.4f,-0.4f};
        AudioWaveformEditor editor;
        assert(editor.Load(original, 44100, 2));
        editor.SetSelection({0,4});
        const std::vector<float> before(editor.Samples().begin(),editor.Samples().end());
        const auto beforeSelection=editor.Selection();
        assert(editor.ReverseSelection());
        const std::vector<float> after(editor.Samples().begin(),editor.Samples().end());
        const auto afterSelection=editor.Selection();
        AudioUndoRedoManager history;
        AudioUndoRedoManager::Command edit;
        edit.type="Waveform Reverse";edit.target="audio-guid";edit.memoryBytes=(before.size()+after.size())*sizeof(float);
        edit.undo=[&]{return editor.RestoreSnapshot(before,beforeSelection,false);};
        edit.redo=[&]{return editor.RestoreSnapshot(after,afterSelection,false);};
        assert(history.RecordApplied(std::move(edit)));
        assert(history.Undo());
        assert(std::equal(editor.Samples().begin(),editor.Samples().end(),original.begin()));
        assert(!editor.IsDirty());
        assert(history.Redo());
        assert(std::equal(editor.Samples().begin(),editor.Samples().end(),after.begin()));
        assert(editor.IsDirty());
    }

    // Frame-accurate bus automation interpolates real values and validates persisted keys.
    {
        AudioAutomationLane lane;
        assert(lane.Insert(0, 1.0f));
        assert(lane.Insert(48000, 0.0f));
        assert(lane.Insert(96000, 0.5f));
        assert(lane.Size() == 3);
        assert(std::abs(lane.Evaluate(24000) - 0.5f) < 1e-6f);
        assert(std::abs(lane.Evaluate(72000) - 0.25f) < 1e-6f);
        assert(std::abs(lane.Evaluate(120000) - 0.5f) < 1e-6f);
        assert(lane.Insert(48000, 0.25f));
        assert(lane.Size() == 3 && std::abs(lane.Evaluate(48000) - 0.25f) < 1e-6f);
        assert(!lane.Insert(120000, 5.0f));
        assert(lane.Erase(48000) && lane.Size() == 2);
        const std::array<AudioAutomationKey, 2> valid{{{10,0.5f},{20,1.0f}}};
        AudioAutomationLane restored;
        assert(restored.Assign(valid));
        assert(std::abs(restored.Evaluate(15)-0.75f)<1e-6f);
        const std::array<AudioAutomationKey, 2> invalid{{{20,0.5f},{10,1.0f}}};
        assert(!restored.Assign(invalid));
    }


    // Automation bindings distinguish buses, individual DSP slots and stable Audio Source IDs.
    {
        AudioAutomationBinding busBinding{AudioAutomationTargetKind::Bus, "Music", 0,
            AudioAutomationParameter::Volume};
        AudioAutomationBinding dspBinding{AudioAutomationTargetKind::DspEffect, "Music", 2,
            AudioAutomationParameter::Wet};
        AudioAutomationBinding sourceBinding{AudioAutomationTargetKind::AudioSource,
            "source-guid-001", 0, AudioAutomationParameter::Pitch};
        assert(busBinding.IsValid() && dspBinding.IsValid() && sourceBinding.IsValid());
        assert((!AudioAutomationBinding{AudioAutomationTargetKind::Bus, "Music", 0,
            AudioAutomationParameter::Pitch}.IsValid()));
        assert((!AudioAutomationBinding{AudioAutomationTargetKind::DspEffect, "Music", 2,
            AudioAutomationParameter::Volume}.IsValid()));
        AudioAutomationTrack track{dspBinding, {}};
        assert(track.binding.effectIndex == 2 && !track.IsValid());
        assert(track.lane.Insert(0, 0.25f) && track.lane.Insert(48000, 0.75f));
        assert(track.IsValid() && std::abs(track.lane.Evaluate(24000) - 0.5f) < 1e-6f);
    }

    AudioDspChain chain(48000, 2);
    std::array<float, 512> samples{};
    samples.fill(0.125f);
    chain.Process(samples.data(), 256);
    for (const float sample : samples)
        assert(std::isfinite(sample));

    // Newly exposed DSP nodes process samples rather than acting as UI-only labels.
    {
        AudioDspChain pan(48000, 2);
        AudioDspChain::EffectConfig panConfig{};
        panConfig.type = AudioDspChain::EffectType::StereoPan;
        panConfig.pan = 1.0f;
        std::size_t index = 0;
        assert(pan.AddEffect(panConfig, index));
        std::array<float, 2> stereo{0.25f, 0.25f};
        pan.Process(stereo.data(), 1);
        assert(std::abs(stereo[0]) < 1e-5f);
        assert(std::abs(stereo[1] - 0.353553f) < 1e-4f);

        AudioDspChain tremolo(48000, 2);
        AudioDspChain::EffectConfig tremoloConfig{};
        tremoloConfig.type = AudioDspChain::EffectType::Tremolo;
        tremoloConfig.modulationRateHz = 5.0f;
        tremoloConfig.modulationDepth = 1.0f;
        assert(tremolo.AddEffect(tremoloConfig, index));
        std::array<float, 2> modulated{0.4f, -0.4f};
        tremolo.Process(modulated.data(), 1);
        assert(std::abs(modulated[0] - 0.2f) < 1e-5f);

        AudioDspChain crusher(48000, 2);
        AudioDspChain::EffectConfig crusherConfig{};
        crusherConfig.type = AudioDspChain::EffectType::BitCrusher;
        crusherConfig.bitDepth = 2.0f;
        assert(crusher.AddEffect(crusherConfig, index));
        std::array<float, 2> crushed{0.3f, -0.3f};
        crusher.Process(crushed.data(), 1);
        assert(std::abs(crushed[0] - 0.5f) < 1e-5f);
        assert(std::abs(crushed[1] + 0.5f) < 1e-5f);
    }


    // Shared audio command history: ordering, branch invalidation, failed commands,
    // bounded memory, and atomic multi-command transactions.
    {
        AudioUndoRedoManager history(8, 4096);
        int liveValue = 0;
        AudioUndoRedoManager::Command first;
        first.type = "Set Audio Volume"; first.target = "Music"; first.memoryBytes = sizeof(int);
        first.undo = [&] { if (liveValue != 10) return false; liveValue = 0; return true; };
        first.redo = [&] { if (liveValue != 0) return false; liveValue = 10; return true; };
        assert(history.Execute(first) && liveValue == 10 && history.CanUndo());
        AudioUndoRedoManager::Command second;
        second.type = "Set DSP Wet"; second.target = "Music/Effect0"; second.memoryBytes = sizeof(int);
        second.undo = [&] { if (liveValue != 20) return false; liveValue = 10; return true; };
        second.redo = [&] { if (liveValue != 10) return false; liveValue = 20; return true; };
        assert(history.Execute(second) && liveValue == 20);
        assert(history.Undo() && liveValue == 10);
        assert(history.Undo() && liveValue == 0);
        assert(history.Redo() && liveValue == 10);
        AudioUndoRedoManager::Command branch;
        branch.type = "Set Audio Priority"; branch.target = "source-guid"; branch.memoryBytes = sizeof(int);
        branch.undo = [&] { if (liveValue != 30) return false; liveValue = 10; return true; };
        branch.redo = [&] { if (liveValue != 10) return false; liveValue = 30; return true; };
        assert(history.Execute(branch) && liveValue == 30 && !history.CanRedo());
        const auto info = history.GetHistoryInfo();
        assert(info.undoCount == 2 && info.redoCount == 0 && info.memoryLimitBytes == 4096);

        AudioUndoRedoManager::Command invalid;
        invalid.type = "Invalid"; invalid.undo = [] { return true; };
        invalid.redo = [] { return false; };
        const auto beforeFailed = history.GetHistoryInfo().undoCount;
        assert(!history.Execute(invalid));
        assert(history.GetHistoryInfo().undoCount == beforeFailed);

        assert(history.BeginTransaction("Edit Mixer Group"));
        AudioUndoRedoManager::Command txA;
        txA.type = "Set Bus A"; txA.undo = [&] { if (liveValue != 31) return false; liveValue = 30; return true; };
        txA.redo = [&] { if (liveValue != 30) return false; liveValue = 31; return true; };
        AudioUndoRedoManager::Command txB;
        txB.type = "Set Bus B"; txB.undo = [&] { if (liveValue != 32) return false; liveValue = 31; return true; };
        txB.redo = [&] { if (liveValue != 31) return false; liveValue = 32; return true; };
        assert(history.AddToTransaction(txA) && liveValue == 31);
        assert(history.AddToTransaction(txB) && liveValue == 32);
        assert(history.CommitTransaction() && history.UndoLabel() == "Edit Mixer Group");
        assert(history.Undo() && liveValue == 30);
        assert(history.Redo() && liveValue == 32);

        AudioUndoRedoManager::Command stale;
        stale.type="Stale Audio Source Edit";stale.target="deleted-source";
        bool targetExists=true;
        stale.isValid=[&]{return targetExists;};
        stale.undo=[&]{liveValue=31;return true;};
        stale.redo=[&]{liveValue=32;return true;};
        assert(history.RecordApplied(std::move(stale)));
        targetExists=false;
        assert(!history.Undo()); // stale target is discarded without touching live state
        assert(liveValue==32);
    }
    {
        AudioUndoRedoManager rollbackHistory;
        int value=0;
        assert(rollbackHistory.BeginTransaction("Rollback Failed Transaction"));
        AudioUndoRedoManager::Command a;
        a.type="A";a.redo=[&]{value=1;return true;};a.undo=[&]{if(value!=1)return false;value=0;return true;};
        AudioUndoRedoManager::Command b;
        b.type="B";b.redo=[&]{value=2;return true;};b.undo=[] { return false; };
        AudioUndoRedoManager::Command d;
        d.type="C";d.redo=[&]{value=3;return true;};d.undo=[&]{if(value!=3)return false;value=2;return true;};
        assert(rollbackHistory.AddToTransaction(a));
        assert(rollbackHistory.AddToTransaction(b));
        assert(rollbackHistory.AddToTransaction(d));
        assert(value==3&&rollbackHistory.CommitTransaction());
        assert(!rollbackHistory.Undo());
        assert(value==3); // successful partial undo was rolled forward after the later failure
        assert(rollbackHistory.CanUndo());
    }

    AudioEngine engine;
    AudioEngineConfig config;
    config.noDevice = true;
    config.sampleRate = 48000;
    config.channels = 2;
    config.maxVoices = 1;
    config.maxEffectsPerBus = 2;
    assert(engine.Initialize(config));
    assert(engine.IsInitialized());
    {
        const auto clocks = engine.GetClockSnapshot();
        assert(clocks.engineMix.available && clocks.engineMix.domain == AudioClockDomain::EngineMix);
        assert(!clocks.deviceOutput.available && clocks.deviceOutput.domain == AudioClockDomain::DeviceOutput);
        const auto before = clocks.engineMix.framePosition;
        std::vector<float> renderedClockBlock(32u * config.channels, 0.0f);
        std::uint64_t clockFramesRead = 0;
        assert(engine.ReadPcmFrames(renderedClockBlock.data(), 32, clockFramesRead) && clockFramesRead == 32);
        const auto after = engine.GetClockSnapshot();
        assert(after.engineMix.framePosition >= before + 32 && after.deviceOutput.framePosition == 0);
        std::uint64_t timelineMixFrame = 0;
        assert(engine.TryGetTimelineMixFramePosition(timelineMixFrame));
        assert(timelineMixFrame >= 32);
        assert(engine.GetTimelineMixFramePosition() == timelineMixFrame);
    }
    // The timeline source has a bounded SPSC PCM ring. A full ring rejects
    // excess frames without overwriting unread audio; an empty ring is zero-filled.
    {
        const auto initial = engine.GetTimelinePcmBufferStats();
        assert(initial.capacityFrames == config.timelineBufferFrames);
        std::vector<float> pcm(8u * config.channels);
        for (std::size_t i = 0; i < pcm.size(); ++i) pcm[i] = 0.25f;
        std::uint64_t written = 0;
        assert(engine.WriteTimelinePcmFrames(pcm.data(), 8, written) && written == 8);
        auto stats = engine.GetTimelinePcmBufferStats();
        assert(stats.framesWritten == 8 && stats.currentOccupancyFrames == 8);
        assert(stats.peakOccupancyFrames == 8 && stats.overflowFrames == 0);
        assert(engine.ClearTimelinePcmBuffer());
        std::vector<float> flushBlock(1u * config.channels);
        std::uint64_t flushed = 0;
        assert(engine.ReadPcmFrames(flushBlock.data(), 1, flushed) && flushed == 1);
        stats = engine.GetTimelinePcmBufferStats();
        assert(stats.currentOccupancyFrames == 0);
        std::vector<float> tooLarge((config.timelineBufferFrames + 4u) * config.channels, 0.5f);
        assert(!engine.WriteTimelinePcmFrames(tooLarge.data(), config.timelineBufferFrames + 4u, written));
        assert(written == config.timelineBufferFrames);
        stats = engine.GetTimelinePcmBufferStats();
        assert(stats.currentOccupancyFrames == config.timelineBufferFrames);
        assert(stats.overflowEvents == 1 && stats.overflowFrames == 4);
        assert(engine.ClearTimelinePcmBuffer());
        std::vector<float> flushFull(1u * config.channels);
        std::uint64_t flushFullFrames = 0;
        assert(engine.ReadPcmFrames(flushFull.data(), 1, flushFullFrames) && flushFullFrames == 1);
        std::vector<float> silence(64u * config.channels, 1.0f);
        std::uint64_t rendered = 0;
        assert(engine.ReadPcmFrames(silence.data(), 64, rendered) && rendered == 64);
        for (float sample : silence) assert(sample == 0.0f);
        stats = engine.GetTimelinePcmBufferStats();
        assert(stats.underflowEvents > 0 && stats.underflowFrames >= 64);
    }
    // Offline rendering has no physical output endpoint and must not launch a
    // background device-recovery worker or report a fictitious recovered device.
    {
        const auto recovery = engine.GetDeviceRecoveryStats();
        assert(!recovery.monitoring);
        assert(!recovery.deviceStarted);
        assert(recovery.detectionPasses == 0);
        assert(recovery.recoveryAttempts == 0);
        assert(recovery.successfulRecoveries == 0);
        assert(recovery.failedRecoveries == 0);
    }

    // Independent interruption causes compose: clearing focus must not resume
    // playback while the operating system is still suspending the application.
    {
        const auto initial = engine.GetInterruptionStats();
        assert(!initial.interrupted && initial.activeReasons == 0);
        assert(engine.SetInterruptionActive(AudioInterruptionReason::ApplicationFocusLost, true));
        auto state = engine.GetInterruptionStats();
        assert(state.interrupted && state.activeReasons == 1);
        assert(state.interruptionsStarted == 1 && state.interruptionsEnded == 0);
        assert(engine.SetInterruptionActive(AudioInterruptionReason::SystemSuspended, true));
        state = engine.GetInterruptionStats();
        assert(state.interrupted && state.activeReasons == 3);
        assert(state.interruptionsStarted == 1);
        assert(engine.SetInterruptionActive(AudioInterruptionReason::ApplicationFocusLost, false));
        state = engine.GetInterruptionStats();
        assert(state.interrupted && state.activeReasons == 2);
        assert(state.interruptionsEnded == 0);
        assert(engine.SetInterruptionActive(AudioInterruptionReason::SystemSuspended, false));
        state = engine.GetInterruptionStats();
        assert(!state.interrupted && state.activeReasons == 0);
        assert(state.interruptionsEnded == 1);
        assert(engine.SetInterruptionActive(AudioInterruptionReason::ApplicationFocusLost, false));
        assert(!engine.SetInterruptionActive(static_cast<AudioInterruptionReason>(4), true));
    }

    const AudioBusId effects = engine.CreateBus(AudioBusConfig{"Effects", "Master", 1.0f});
    assert(effects != 0);
    assert(engine.SetBusVolume("Effects", 0.75f));
    assert(std::abs(engine.GetBusVolume("Effects") - 0.75f) < 0.001f);
    {
        AudioUndoRedoManager liveHistory;
        const float before=engine.GetBusVolume("Effects");
        const float after=0.33f;
        assert(engine.SetBusVolume("Effects",after));
        AudioUndoRedoManager::Command liveCommand;
        liveCommand.type="Live Engine Bus Volume";liveCommand.target="Effects";
        liveCommand.undo=[&]{return engine.SetBusVolume("Effects",before);};
        liveCommand.redo=[&]{return engine.SetBusVolume("Effects",after);};
        assert(liveHistory.RecordApplied(std::move(liveCommand)));
        assert(liveHistory.Undo()&&std::abs(engine.GetBusVolume("Effects")-before)<0.001f);
        assert(liveHistory.Redo()&&std::abs(engine.GetBusVolume("Effects")-after)<0.001f);
        assert(engine.SetBusVolume("Effects",0.75f));
    }
    {
        AudioUndoRedoManager bounded(2, sizeof(int));
        int value=0;
        for(int next=1;next<=3;++next){
            const int previous=value;
            AudioUndoRedoManager::Command command;
            command.type="Bounded Edit";command.memoryBytes=sizeof(int);
            command.undo=[&value,previous,next]{if(value!=next)return false;value=previous;return true;};
            command.redo=[&value,previous,next]{if(value!=previous)return false;value=next;return true;};
            assert(bounded.Execute(std::move(command)));
        }
        const auto info=bounded.GetHistoryInfo();
        assert(info.undoCount==1&&info.memoryBytes<=info.memoryLimitBytes);
        assert(bounded.Undo()&&value==2);
    }
    assert(engine.SetBusMuted("Effects", true));
    assert(engine.IsBusMuted("Effects"));
    assert(engine.SetBusVolume("Effects", 0.6f));
    assert(engine.IsBusMuted("Effects"));
    assert(engine.SetBusMuted("Effects", false));
    assert(!engine.IsBusMuted("Effects"));
    assert(engine.SetBusSolo("Effects", true));
    assert(engine.IsBusSolo("Effects"));
    assert(engine.SetBusSolo("Effects", false));
    assert(!engine.IsBusSolo("Effects"));
    assert(engine.CreateBus(AudioBusConfig{"SFX Parent", "Master", 1.0f}) != 0);
    assert(engine.SetBusParent("Effects", "SFX Parent"));
    assert(engine.GetBusParent("Effects") == "SFX Parent");
    assert(!engine.SetBusParent("SFX Parent", "Effects"));
    const auto busNames = engine.GetBusNames();
    assert(std::find(busNames.begin(), busNames.end(), "Effects") != busNames.end());

    AudioAcousticEnvironment acoustic{};
    acoustic.enabled = true;
    acoustic.wet = 0.42f;
    acoustic.dry = 0.9f;
    acoustic.decaySeconds = 2.4f;
    acoustic.roomWidth = 0.65f;
    acoustic.highFrequencyDampingHz = 6200.0f;
    assert(engine.SetBusAcousticEnvironment("Effects", acoustic));
    // Complete the bounded DSP crossfade before publishing another chain.
    // The engine intentionally rejects overlapping transitions rather than
    // overwriting a transition descriptor that may still be read by the callback.
    {
        std::vector<float> transitionPcm(2048u * 2u);
        std::uint64_t transitionFramesRead = 0;
        assert(engine.ReadPcmFrames(transitionPcm.data(), 2048, transitionFramesRead));
        assert(transitionFramesRead == 2048);
    }
    AudioAcousticEnvironment loadedAcoustic{};
    assert(engine.GetBusAcousticEnvironment("Effects", loadedAcoustic));
    assert(loadedAcoustic.enabled && std::abs(loadedAcoustic.wet - 0.42f) < 0.001f);
    assert(std::abs(loadedAcoustic.decaySeconds - 2.4f) < 0.001f);
    assert(engine.GetBusDspEffectCount("Effects") == 2);
    AudioDspChain::EffectConfig roomEffect{}, dampingEffect{};
    assert(engine.GetBusDspEffectConfig("Effects", 0, roomEffect));
    assert(roomEffect.type == AudioDspChain::EffectType::RoomReverb);
    assert(engine.GetBusDspEffectConfig("Effects", 1, dampingEffect));
    assert(dampingEffect.type == AudioDspChain::EffectType::LowPass);
    auto updatedAcoustic = acoustic;
    updatedAcoustic.wet = 0.6f;
    updatedAcoustic.highFrequencyDampingHz = 4800.0f;
    assert(engine.SetBusAcousticEnvironment("Effects", updatedAcoustic));
    assert(engine.GetBusDspEffectConfig("Effects", 0, roomEffect));
    assert(std::abs(roomEffect.wet - 0.6f) < 0.001f);
    {
        std::vector<float> transitionPcm(2048u * 2u);
        std::uint64_t transitionFramesRead = 0;
        assert(engine.ReadPcmFrames(transitionPcm.data(), 2048, transitionFramesRead));
        assert(transitionFramesRead == 2048);
    }
    assert(engine.ResetBusAcousticEnvironment("Effects"));
    assert(engine.GetBusDspEffectCount("Effects") == 0);
    assert(!engine.GetBusDspEffectConfig("Effects", 0, roomEffect));
    assert(!engine.GetBusAcousticEnvironment("Effects", loadedAcoustic));
    assert(!engine.SetBusAcousticEnvironment("Missing Bus", acoustic));
    assert(!engine.SetBusAcousticEnvironment("Effects", AudioAcousticEnvironment{true, 2.0f, 1.0f, 1.0f, 0.5f, 6000.0f}));

    AudioDspChain::EffectConfig reverb{};
    reverb.type = AudioDspChain::EffectType::Reverb;
    std::size_t effectIndex = 0;
    assert(engine.AddBusDspEffect("Effects", reverb, effectIndex));
    assert(effectIndex == 0);
    AudioDspChain::EffectConfig compressor{};
    compressor.type = AudioDspChain::EffectType::Compressor;
    std::size_t secondEffectIndex = 0;
    assert(engine.AddBusDspEffect("Effects", compressor, secondEffectIndex));
    assert(secondEffectIndex == 1);
    std::size_t rejectedEffectIndex = 0;
    assert(!engine.AddBusDspEffect("Effects", reverb, rejectedEffectIndex));
    assert(engine.GetBusDspEffectCount("Effects") == 2);
    assert(engine.MoveBusDspEffect("Effects", 1, 0));
    AudioDspChain::EffectConfig reordered{};
    assert(engine.GetBusDspEffectConfig("Effects", 0, reordered));
    assert(reordered.type == AudioDspChain::EffectType::Compressor);
    assert(engine.MoveBusDspEffect("Effects", 0, 1));
    AudioDspChain::EffectConfig loadedEffect{};
    assert(engine.GetBusDspEffectConfig("Effects", 0, loadedEffect));
    assert(loadedEffect.type == AudioDspChain::EffectType::Reverb);
    loadedEffect.wet = 0.65f;
    loadedEffect.dry = 1.0f;
    assert(engine.SetBusDspEffect("Effects", 0, loadedEffect));
    assert(engine.GetBusDspEffectConfig("Effects", 0, loadedEffect));
    assert(std::abs(loadedEffect.wet - 0.65f) < 0.001f);
    {
        AudioUndoRedoManager dspHistory;
        const auto before=loadedEffect;
        auto after=before;after.wet=0.2f;
        assert(engine.SetBusDspEffect("Effects",0,after));
        AudioUndoRedoManager::Command command;
        command.type="Live DSP Wet Parameter";command.target="Effects/DSP/0";
        command.undo=[&]{return engine.SetBusDspEffect("Effects",0,before);};
        command.redo=[&]{return engine.SetBusDspEffect("Effects",0,after);};
        assert(dspHistory.RecordApplied(std::move(command)));
        assert(dspHistory.Undo());
        AudioDspChain::EffectConfig restored{};
        assert(engine.GetBusDspEffectConfig("Effects",0,restored));
        assert(std::abs(restored.wet-before.wet)<0.001f);
        assert(dspHistory.Redo());
        assert(engine.GetBusDspEffectConfig("Effects",0,restored));
        assert(std::abs(restored.wet-after.wet)<0.001f);
        assert(engine.SetBusDspEffect("Effects",0,before));
        loadedEffect=before;
    }
    assert(engine.SetBusDspEffectEnabled("Effects", 0, false));
    assert(engine.GetBusDspEffectConfig("Effects", 0, loadedEffect) && !loadedEffect.enabled);
    assert(engine.RemoveBusDspEffect("Effects", 0));

    const auto wavePath = std::filesystem::temp_directory_path() / "gplatform-audio-voice-transport.wav";
    WriteTestWave(wavePath);

    // The policy is a total, deterministic ordering: priority, audibility,
    // age, then immutable voice identity. Incoming priority must be strictly higher.
    {
        using GPlatform::Audio::Detail::AudioVoiceStealCandidate;
        using GPlatform::Audio::Detail::IsBetterVoiceStealVictim;
        using GPlatform::Audio::Detail::CanStealForIncomingPriority;
        using GPlatform::Audio::Detail::CalculateVoiceAudibility;
        const AudioVoiceStealCandidate lowPriority{0.2f, 1.0f, 200, 8};
        const AudioVoiceStealCandidate highPriorityQuiet{0.5f, 0.01f, 100, 3};
        assert(IsBetterVoiceStealVictim(lowPriority, highPriorityQuiet));
        const AudioVoiceStealCandidate quiet{0.5f, 0.1f, 200, 8};
        const AudioVoiceStealCandidate loud{0.5f, 0.8f, 100, 1};
        assert(IsBetterVoiceStealVictim(quiet, loud));
        const AudioVoiceStealCandidate older{0.5f, 0.1f, 100, 9};
        const AudioVoiceStealCandidate newer{0.5f, 0.1f, 200, 1};
        assert(IsBetterVoiceStealVictim(older, newer));
        const AudioVoiceStealCandidate stableId{0.5f, 0.1f, 100, 2};
        assert(IsBetterVoiceStealVictim(stableId, older));
        assert(CanStealForIncomingPriority(0.6f, 0.5f));
        assert(!CanStealForIncomingPriority(0.5f, 0.5f));
        assert(!CanStealForIncomingPriority(0.4f, 0.5f));
        assert(CalculateVoiceAudibility(1.0f, 0.5f, 0.5f, 0.8f, 1.0f, 0.5f, false) == 0.1f);
        assert(CalculateVoiceAudibility(1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true) == 0.0f);
        assert(CalculateVoiceAudibility(1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false) == 1.0f);
    }

    // Intelligent stealing compares eligible voices at equal priority and
    // selects the quietest victim while preserving the louder voice.
    {
        AudioEngine intelligenceEngine;
        AudioEngineConfig intelligenceConfig{};
        intelligenceConfig.noDevice = true;
        intelligenceConfig.maxBuses = 1;
        intelligenceConfig.maxVoices = 2;
        intelligenceConfig.maxPooledVoices = 4;
        intelligenceConfig.timelineBufferFrames = 256;
        assert(intelligenceEngine.Initialize(intelligenceConfig));
        AudioPlaybackOptions quietOptions{};
        quietOptions.priority = 0.5f;
        quietOptions.volume = 0.02f;
        quietOptions.spatialBlend = 0.0f;
        AudioVoice quietVoice = intelligenceEngine.PlayFile(wavePath, quietOptions);
        assert(quietVoice);
        AudioPlaybackOptions loudOptions = quietOptions;
        loudOptions.volume = 0.9f;
        AudioVoice loudVoice = intelligenceEngine.PlayFile(wavePath, loudOptions);
        assert(loudVoice);
        AudioPlaybackOptions replacementOptions{};
        replacementOptions.priority = 0.8f;
        replacementOptions.spatialBlend = 0.0f;
        AudioVoice replacementVoice = intelligenceEngine.PlayFile(wavePath, replacementOptions);
        assert(replacementVoice);
        assert(!quietVoice.IsPlaying());
        assert(loudVoice.IsPlaying());
        const auto intelligenceStats = intelligenceEngine.GetVoiceStealingStats();
        assert(intelligenceStats.voicesStolen == 1);
        assert(intelligenceStats.candidateEvaluations >= 2);
        assert(intelligenceStats.eligibleVictims == 2);
        assert(intelligenceStats.selectedByLowerAudibility == 1);
        assert(intelligenceStats.lastSelectedAudibility <= 0.02f);
        assert(intelligenceStats.lastSelectedPriority == 0.5f);
        intelligenceEngine.Shutdown();
    }

    // Priority scheduler dispatches due requests by descending priority,
    // preserves FIFO order for ties, defers capacity failures, and supports cancellation.
    {
        AudioEngine schedulerEngine;
        AudioEngineConfig schedulerConfig{};
        schedulerConfig.noDevice = true;
        schedulerConfig.maxBuses = 1;
        schedulerConfig.maxVoices = 2;
        schedulerConfig.maxPooledVoices = 4;
        schedulerConfig.maxQueuedVoiceRequests = 8;
        schedulerConfig.timelineBufferFrames = 256;
        assert(schedulerEngine.Initialize(schedulerConfig));
        AudioPlaybackOptions low{};
        low.priority = 0.2f;
        AudioPlaybackOptions high{};
        high.priority = 0.9f;
        AudioPlaybackOptions tied = high;
        const auto lowId = schedulerEngine.QueueVoicePlayback(wavePath, low);
        const auto highId = schedulerEngine.QueueVoicePlayback(wavePath, high);
        const auto tiedId = schedulerEngine.QueueVoicePlayback(wavePath, tied);
        assert(lowId && highId && tiedId);
        auto firstBatch = schedulerEngine.ProcessVoicePriorityQueue(2);
        assert(firstBatch.size() == 2);
        assert(firstBatch[0].requestId == highId);
        assert(firstBatch[1].requestId == tiedId);
        auto schedulerStats = schedulerEngine.GetVoicePrioritySchedulerStats();
        assert(schedulerStats.requestsQueued == 3 && schedulerStats.requestsDispatched == 2);
        assert(schedulerStats.pendingRequests == 1);
        assert(schedulerEngine.CancelVoicePlaybackRequest(lowId));
        assert(!schedulerEngine.CancelVoicePlaybackRequest(lowId));
        schedulerStats = schedulerEngine.GetVoicePrioritySchedulerStats();
        assert(schedulerStats.requestsCancelled == 1 && schedulerStats.pendingRequests == 0);
        schedulerEngine.Shutdown();
    }
    {
        AudioEngine deferredEngine;
        AudioEngineConfig deferredConfig{};
        deferredConfig.noDevice = true;
        deferredConfig.maxBuses = 1;
        deferredConfig.maxVoices = 1;
        deferredConfig.maxPooledVoices = 2;
        deferredConfig.maxQueuedVoiceRequests = 4;
        deferredConfig.timelineBufferFrames = 256;
        assert(deferredEngine.Initialize(deferredConfig));
        AudioPlaybackOptions protectedVoiceOptions{};
        protectedVoiceOptions.stealable = false;
        AudioVoice occupied = deferredEngine.PlayFile(wavePath, protectedVoiceOptions);
        assert(occupied);
        AudioPlaybackOptions waiting{};
        waiting.priority = 0.8f;
        const auto waitingId = deferredEngine.QueueVoicePlayback(wavePath, waiting);
        assert(waitingId);
        assert(deferredEngine.ProcessVoicePriorityQueue().empty());
        auto stats = deferredEngine.GetVoicePrioritySchedulerStats();
        assert(stats.requestsDeferred == 1 && stats.pendingRequests == 1);
        assert(occupied.Release());
        auto resumed = deferredEngine.ProcessVoicePriorityQueue();
        assert(resumed.size() == 1 && resumed[0].requestId == waitingId);
        deferredEngine.Shutdown();
    }

    // Reuse retained state only after every stale handle copy is released.
    {
        AudioEngine poolEngine;
        AudioEngineConfig poolConfig{};
        poolConfig.noDevice = true;
        poolConfig.maxBuses = 1;
        poolConfig.maxVoices = 4;
        poolConfig.maxPooledVoices = 2;
        poolConfig.timelineBufferFrames = 256;
        assert(poolEngine.Initialize(poolConfig));
        AudioVoice first = poolEngine.PlayFile(wavePath);
        assert(first);
        AudioVoice staleCopy = first;
        assert(first.Release());
        auto poolStats = poolEngine.GetVoicePoolStats();
        assert(poolStats.pooledSlots == 1 && poolStats.availableSlots == 0);
        AudioVoice second = poolEngine.PlayFile(wavePath);
        assert(second);
        poolStats = poolEngine.GetVoicePoolStats();
        assert(poolStats.reusedVoices == 0);
        assert(staleCopy.GetPlaybackState() == AudioPlaybackState::Invalidated);
        staleCopy = {};
        assert(second.Release());
        AudioVoice third = poolEngine.PlayFile(wavePath);
        assert(third);
        poolStats = poolEngine.GetVoicePoolStats();
        assert(poolStats.reusedVoices == 1 && poolStats.pooledSlots == 2);
        assert(poolStats.availableSlots == 1);
        assert(third.Release());
        poolEngine.Shutdown();
    }

    // Allocation manager enforces physical voice slots and memory admission,
    // and exposes live capacity plus grant/rejection accounting.
    {
        AudioEngine allocationEngine;
        AudioEngineConfig allocationConfig{};
        allocationConfig.noDevice = true;
        allocationConfig.maxBuses = 1;
        allocationConfig.maxEffectsPerBus = 0;
        allocationConfig.maxVoices = 1;
        allocationConfig.maxPooledVoices = 2;
        allocationConfig.timelineBufferFrames = 256;
        allocationConfig.memoryBudgetBytes = 1024ull * 1024ull;
        allocationConfig.decodedVoiceReservationBytes = 256ull * 1024ull;
        allocationConfig.streamVoiceReservationBytes = 512ull * 1024ull;
        assert(allocationEngine.Initialize(allocationConfig));
        AudioVoice allocated = allocationEngine.PlayFile(wavePath);
        assert(allocated);
        auto allocation = allocationEngine.GetVoiceAllocationStats();
        assert(allocation.allocationRequests == 1 && allocation.allocationsGranted == 1);
        assert(allocation.activeVoiceSlots == 1 && allocation.availableVoiceSlots == 0);
        AudioPlaybackOptions protectedOptions{};
        protectedOptions.priority = 0.0f;
        protectedOptions.stealable = false;
        AudioVoice rejected = allocationEngine.PlayFile(wavePath, protectedOptions);
        assert(!rejected);
        allocation = allocationEngine.GetVoiceAllocationStats();
        assert(allocation.allocationsRejected == 1 && allocation.voiceLimitRejections == 1);
        assert(allocation.activeVoiceSlots == 1 && allocation.availableVoiceSlots == 0);
        assert(allocated.Release());
        allocation = allocationEngine.GetVoiceAllocationStats();
        assert(allocation.activeVoiceSlots == 0 && allocation.availableVoiceSlots == 1);
        AudioPlaybackOptions streamOptions{};
        streamOptions.stream = true;
        AudioVoice memoryRejected = allocationEngine.PlayFile(wavePath, streamOptions);
        assert(!memoryRejected);
        allocation = allocationEngine.GetVoiceAllocationStats();
        assert(allocation.memoryBudgetRejections == 1);
        assert(allocation.availableMemoryBytes == allocationConfig.memoryBudgetBytes -
            allocationEngine.GetMemoryBudgetStats().engineOwnedBytes);
        allocationEngine.Shutdown();
    }

    // Voice lifecycle: registration, state accounting, explicit release and
    // engine-shutdown invalidation must each release native resources once.
    {
        AudioEngine lifecycleEngine;
        AudioEngineConfig lifecycleConfig{};
        lifecycleConfig.noDevice = true;
        lifecycleConfig.maxBuses = 1;
        lifecycleConfig.maxVoices = 4;
        lifecycleConfig.timelineBufferFrames = 256;
        assert(lifecycleEngine.Initialize(lifecycleConfig));
        // Offline engines accept host permission transitions without attempting native I/O.
        assert(lifecycleEngine.SetDeviceAccessGranted(false));
        assert(lifecycleEngine.SetDeviceAccessGranted(true));
        assert(lifecycleEngine.SetInterruptionActive(AudioInterruptionReason::ApplicationFocusLost, true));
        assert(lifecycleEngine.SetInterruptionActive(AudioInterruptionReason::SystemSuspended, true));
        assert(lifecycleEngine.SetInterruptionActive(AudioInterruptionReason::ApplicationFocusLost, false));
        assert(lifecycleEngine.SetInterruptionActive(AudioInterruptionReason::SystemSuspended, false));
        AudioVoice lifecycleVoice = lifecycleEngine.PlayFile(wavePath);
        assert(lifecycleVoice);
        auto lifecycle = lifecycleEngine.GetVoiceLifecycleStats();
        assert(lifecycle.voicesCreated == 1 && lifecycle.activeVoices == 1);
        assert(lifecycle.playingVoices == 1 && lifecycle.peakActiveVoices == 1);
        assert(lifecycleVoice.Pause());
        lifecycle = lifecycleEngine.GetVoiceLifecycleStats();
        assert(lifecycle.pausedVoices == 1 && lifecycle.activeVoices == 1);
        assert(lifecycleVoice.Play());
        assert(lifecycleVoice.Stop());
        lifecycle = lifecycleEngine.GetVoiceLifecycleStats();
        assert(lifecycle.stoppedVoices == 1);
        assert(lifecycleVoice.Release());
        assert(!lifecycleVoice);
        assert(!lifecycleVoice.Release());
        lifecycle = lifecycleEngine.GetVoiceLifecycleStats();
        assert(lifecycle.voicesReleased == 1 && lifecycle.activeVoices == 0);
        assert(lifecycleEngine.GetResourceOwnershipStats().activeNativeSounds == 0);

        AudioVoice shutdownVoice = lifecycleEngine.PlayFile(wavePath);
        assert(shutdownVoice);
        lifecycleEngine.Shutdown();
        assert(shutdownVoice.GetPlaybackState() == AudioPlaybackState::Invalidated);
        lifecycle = lifecycleEngine.GetVoiceLifecycleStats();
        assert(lifecycle.voicesCreated == 2 && lifecycle.voicesReleased == 2);
        assert(lifecycle.activeVoices == 0);
    }

    // A voice handle may outlive its AudioEngine wrapper without retaining
    // the engine's operational lifetime or touching destroyed native resources.
    {
        AudioVoice survivingVoice;
        {
            AudioEngine temporaryEngine;
            AudioEngineConfig temporaryConfig{};
            temporaryConfig.noDevice = true;
            temporaryConfig.maxBuses = 1;
            temporaryConfig.timelineBufferFrames = 256;
            assert(temporaryEngine.Initialize(temporaryConfig));
            survivingVoice = temporaryEngine.PlayFile(wavePath);
            assert(survivingVoice);
            assert(survivingVoice.GetId() != 0);
        }
        assert(!survivingVoice);
        assert(survivingVoice.GetId() == 0);
        assert(survivingVoice.GetPlaybackState() == AudioPlaybackState::Invalidated);
        assert(!survivingVoice.SetVolume(0.5f));
        survivingVoice = {};
    }

    // Cross-platform conformance contract. This exact test is compiled from
    // the shared audio source for Desktop and Android toolchains: source format,
    // configured float-mix format, transport state transitions, seeking, and
    // finite PCM output must obey the same public API contract on both targets.
    {
        const std::array<std::pair<std::uint32_t, std::uint32_t>, 3> outputProfiles{{
            {44100u, 1u}, {48000u, 2u}, {96000u, 2u}
        }};
        for (const auto& [sampleRate, channels] : outputProfiles) {
            AudioEngine conformanceEngine;
            AudioEngineConfig conformanceConfig{};
            conformanceConfig.noDevice = true;
            conformanceConfig.sampleRate = sampleRate;
            conformanceConfig.channels = channels;
            conformanceConfig.maxBuses = 1;
            conformanceConfig.maxVoices = 4;
            conformanceConfig.timelineBufferFrames = 256;
            assert(conformanceEngine.Initialize(conformanceConfig));

            const AudioFormatInfo mixFormat = conformanceEngine.GetOutputFormat();
            assert(mixFormat.IsValid());
            assert(mixFormat.sampleFormat == AudioSampleFormat::Float32);
            assert(mixFormat.sampleRate == sampleRate);
            assert(mixFormat.channels == channels);

            AudioPlaybackOptions conformanceOptions{};
            conformanceOptions.spatialBlend = 0.0f;
            conformanceOptions.volume = 0.75f;
            conformanceOptions.metadata.title = "Cross-platform conformance";
            AudioVoice conformanceVoice = conformanceEngine.PlayFile(wavePath, conformanceOptions);
            assert(conformanceVoice);
            AudioFormatInfo sourceFormat{};
            assert(conformanceVoice.GetSourceFormat(sourceFormat));
            assert(sourceFormat.IsValid());
            assert(sourceFormat.sampleFormat == AudioSampleFormat::Signed16);
            assert(sourceFormat.sampleRate == 48000);
            assert(sourceFormat.channels == 1);
            AudioVoiceFormatSnapshot formatSnapshot{};
            assert(conformanceVoice.GetFormatSnapshot(formatSnapshot));
            assert(formatSnapshot.IsValid());
            assert(formatSnapshot.sourceFormat.sampleFormat == AudioSampleFormat::Signed16);
            assert(formatSnapshot.sourceFormat.sampleRate == 48000);
            assert(formatSnapshot.sourceFormat.channels == 1);
            assert(formatSnapshot.mixFormat.sampleFormat == AudioSampleFormat::Float32);
            assert(formatSnapshot.mixFormat.sampleRate == sampleRate);
            assert(formatSnapshot.mixFormat.channels == channels);
            assert(conformanceVoice.GetPlaybackState() == AudioPlaybackState::Playing);

            std::vector<float> conformancePcm(128u * channels, 0.0f);
            std::uint64_t conformanceFrames = 0;
            assert(conformanceEngine.ReadPcmFrames(conformancePcm.data(), 128, conformanceFrames));
            assert(conformanceFrames == 128);
            for (float sample : conformancePcm) assert(std::isfinite(sample));

            assert(conformanceVoice.Pause());
            assert(conformanceVoice.GetPlaybackState() == AudioPlaybackState::Paused);
            assert(conformanceVoice.SeekToPcmFrame(480));
            std::uint64_t seekCursor = 0;
            assert(conformanceVoice.GetCursorInPcmFrames(seekCursor));
            assert(seekCursor == 480);
            assert(conformanceVoice.Play());
            assert(conformanceVoice.GetPlaybackState() == AudioPlaybackState::Playing);

            std::fill(conformancePcm.begin(), conformancePcm.end(), 0.0f);
            assert(conformanceEngine.ReadPcmFrames(conformancePcm.data(), 128, conformanceFrames));
            assert(conformanceFrames == 128);
            for (float sample : conformancePcm) assert(std::isfinite(sample));
            assert(conformanceVoice.Stop());
            assert(conformanceVoice.Release());
            AudioFormatInfo retainedSourceFormat{};
            assert(conformanceVoice.GetSourceFormat(retainedSourceFormat));
            assert(retainedSourceFormat.sampleFormat == AudioSampleFormat::Signed16);
            assert(retainedSourceFormat.sampleRate == 48000);
            assert(retainedSourceFormat.channels == 1);
            conformanceVoice = {};
            assert(conformanceEngine.GetResourceOwnershipStats().activeNativeSounds == 0);
            conformanceEngine.Shutdown();
        }
    }

    // Exercise the exported C ABI exactly as an external scripting FFI client does.
    {
        GpAudioEngineConfig apiConfig{};
        gp_audio_engine_config_init(&apiConfig);
        apiConfig.sample_rate = 48000;
        apiConfig.channels = 2;
        apiConfig.max_voices = 8;
        apiConfig.max_buses = 1;
        apiConfig.timeline_buffer_frames = 512;
        apiConfig.no_device = 1;
        GpAudioPlaybackEngine* apiEngine = nullptr;
        assert(gp_audio_engine_create(&apiConfig, &apiEngine) == 1);
        assert(apiEngine != nullptr);
        assert(gp_audio_engine_is_initialized(apiEngine) == 1);

        GpAudioFormat mixFormat{};
        assert(gp_audio_engine_get_mix_format(apiEngine, &mixFormat) == 1);
        assert(mixFormat.sample_format == static_cast<std::uint32_t>(AudioSampleFormat::Float32));
        assert(mixFormat.sample_rate == 48000 && mixFormat.channels == 2);
        assert(gp_audio_engine_set_master_volume(apiEngine, 0.8f) == 1);

        GpAudioPlayOptions apiOptions{};
        gp_audio_play_options_init(&apiOptions);
        apiOptions.volume = 0.7f;
        apiOptions.spatial_blend = 0.0f;
        GpAudioVoiceId apiVoice = 0;
        assert(gp_audio_play_file(apiEngine, wavePath.string().c_str(), &apiOptions, &apiVoice) == 1);
        assert(apiVoice != 0);

        GpAudioFormat sourceFormat{};
        assert(gp_audio_voice_get_source_format(apiEngine, apiVoice, &sourceFormat) == 1);
        assert(sourceFormat.sample_format == static_cast<std::uint32_t>(AudioSampleFormat::Signed16));
        assert(sourceFormat.sample_rate == 48000 && sourceFormat.channels == 1);
        GpAudioVoiceFormatInfo apiFormatInfo{};
        assert(gp_audio_voice_get_format_info(apiEngine, apiVoice, &apiFormatInfo) == 1);
        assert(apiFormatInfo.source_format.sample_format == static_cast<std::uint32_t>(AudioSampleFormat::Signed16));
        assert(apiFormatInfo.source_format.sample_rate == 48000 && apiFormatInfo.source_format.channels == 1);
        assert(apiFormatInfo.mix_format.sample_format == static_cast<std::uint32_t>(AudioSampleFormat::Float32));
        assert(apiFormatInfo.mix_format.sample_rate == 48000 && apiFormatInfo.mix_format.channels == 2);
        GpAudioPlaybackState apiState = GP_AUDIO_INVALIDATED;
        assert(gp_audio_voice_get_state(apiEngine, apiVoice, &apiState) == 1);
        assert(apiState == GP_AUDIO_PLAYING);
        assert(gp_audio_voice_pause(apiEngine, apiVoice) == 1);
        assert(gp_audio_voice_get_state(apiEngine, apiVoice, &apiState) == 1 && apiState == GP_AUDIO_PAUSED);
        assert(gp_audio_voice_seek(apiEngine, apiVoice, 256) == 1);
        std::uint64_t apiCursor = 0;
        assert(gp_audio_voice_get_cursor(apiEngine, apiVoice, &apiCursor) == 1 && apiCursor == 256);
        assert(gp_audio_voice_set_volume(apiEngine, apiVoice, 0.4f) == 1);
        assert(gp_audio_voice_set_pitch(apiEngine, apiVoice, 1.1f) == 1);
        assert(gp_audio_voice_set_looping(apiEngine, apiVoice, 1) == 1);
        assert(gp_audio_voice_set_loop_region(apiEngine, apiVoice, 100, 1000) == 1);
        std::uint64_t apiLoopBegin = 0, apiLoopEnd = 0;
        assert(gp_audio_voice_get_loop_region(apiEngine, apiVoice, &apiLoopBegin, &apiLoopEnd) == 1);
        assert(apiLoopBegin == 100 && apiLoopEnd == 1000);
        assert(gp_audio_voice_set_doppler(apiEngine, apiVoice, 0.9f) == 1);
        assert(gp_audio_voice_set_spatial_blend(apiEngine, apiVoice, 0.0f) == 1);
        assert(gp_audio_voice_set_priority(apiEngine, apiVoice, 0.8f) == 1);
        assert(gp_audio_voice_set_stealable(apiEngine, apiVoice, 0) == 1);
        const float apiPosition[3] = {1.0f, 2.0f, 3.0f};
        const float apiDirection[3] = {0.0f, 0.0f, -1.0f};
        const float apiVelocity[3] = {0.5f, 0.0f, 0.0f};
        assert(gp_audio_voice_set_position(apiEngine, apiVoice, apiPosition) == 1);
        assert(gp_audio_voice_set_direction(apiEngine, apiVoice, apiDirection) == 1);
        assert(gp_audio_voice_set_velocity(apiEngine, apiVoice, apiVelocity) == 1);
        GpAudioMetadata apiMetadata{};
        std::strncpy(apiMetadata.title, "Script Controlled Track", sizeof(apiMetadata.title)-1);
        apiMetadata.year = 2026;
        assert(gp_audio_voice_set_metadata(apiEngine, apiVoice, &apiMetadata) == 1);
        GpAudioMetadata readMetadata{};
        assert(gp_audio_voice_get_metadata(apiEngine, apiVoice, &readMetadata) == 1);
        assert(std::string(readMetadata.title) == "Script Controlled Track" && readMetadata.year == 2026);
        assert(gp_audio_voice_clear_loop_region(apiEngine, apiVoice) == 1);
        const std::uint64_t apiStartFrame = gp_audio_engine_clock_frames(apiEngine) + 64;
        assert(gp_audio_voice_schedule_start(apiEngine, apiVoice, apiStartFrame) == 1);
        std::vector<float> apiRender(128u * 2u, 0.0f);
        std::uint64_t apiRenderedFrames = 0;
        assert(gp_audio_engine_read_pcm(apiEngine, apiRender.data(), 128, &apiRenderedFrames) == 1);
        assert(apiRenderedFrames == 128);
        assert(gp_audio_voice_get_state(apiEngine, apiVoice, &apiState) == 1 && apiState == GP_AUDIO_PLAYING);
        const std::uint64_t apiStopFrame = gp_audio_engine_clock_frames(apiEngine) + 64;
        assert(gp_audio_voice_schedule_stop(apiEngine, apiVoice, apiStopFrame) == 1);
        assert(gp_audio_engine_read_pcm(apiEngine, apiRender.data(), 128, &apiRenderedFrames) == 1);
        assert(apiRenderedFrames == 128);
        assert(gp_audio_voice_get_state(apiEngine, apiVoice, &apiState) == 1 && apiState == GP_AUDIO_STOPPED);
        GpAudioPlaybackEvent apiEvents[16]{};
        std::uint32_t apiEventCount = 0;
        assert(gp_audio_engine_drain_events(apiEngine, apiEvents, 16, &apiEventCount) == 1);
        assert(apiEventCount > 0 && apiEvents[0].sequence > 0);
        assert(std::string(apiEvents[0].source_path).find("gplatform-audio-voice-transport.wav") != std::string::npos);
        assert(gp_audio_voice_stop(apiEngine, apiVoice) == 1);
        GpAudioVoiceLifecycleStats apiLifecycle{};
        assert(gp_audio_engine_get_voice_lifecycle_stats(apiEngine, &apiLifecycle) == 1);
        assert(apiLifecycle.voices_created == 1 && apiLifecycle.active_voices == 1);
        assert(gp_audio_voice_release(apiEngine, apiVoice) == 1);
        assert(gp_audio_engine_get_voice_lifecycle_stats(apiEngine, &apiLifecycle) == 1);
        assert(apiLifecycle.voices_released == 1 && apiLifecycle.active_voices == 0);
        assert(gp_audio_voice_get_state(apiEngine, apiVoice, &apiState) == 0);
        gp_audio_engine_destroy(apiEngine);
    }

    // Deterministic playback regression: execute the same offline scenario on
    // two independent engines and compare the actual rendered PCM and state trace.
    {
        struct DeterministicRun {
            std::vector<float> pcm;
            std::vector<AudioPlaybackEvent> events;
            AudioPlaybackState finalState = AudioPlaybackState::Invalidated;
            std::uint64_t finalCursor = 0;
        };
        const auto runDeterministicScenario = [&]() {
            AudioEngine deterministicEngine;
            AudioEngineConfig deterministicConfig{};
            deterministicConfig.noDevice = true;
            deterministicConfig.sampleRate = 48000;
            deterministicConfig.channels = 2;
            deterministicConfig.maxVoices = 4;
            deterministicConfig.timelineBufferFrames = 512;
            assert(deterministicEngine.Initialize(deterministicConfig));

            AudioPlaybackOptions deterministicOptions{};
            deterministicOptions.bus = "Master";
            deterministicOptions.spatialBlend = 0.0f;
            deterministicOptions.volume = 0.8f;
            deterministicOptions.pitch = 1.0f;
            deterministicOptions.metadata.title = "Deterministic Regression";
            AudioVoice deterministicVoice = deterministicEngine.PlayFile(wavePath, deterministicOptions);
            assert(deterministicVoice);

            DeterministicRun result{};
            const auto render = [&](std::uint64_t frames) {
                const std::size_t oldSize = result.pcm.size();
                result.pcm.resize(oldSize + static_cast<std::size_t>(frames) * deterministicConfig.channels);
                std::uint64_t renderedFrames = 0;
                assert(deterministicEngine.ReadPcmFrames(result.pcm.data() + oldSize,
                    frames, renderedFrames));
                assert(renderedFrames == frames);
            };

            render(257);
            assert(deterministicVoice.Pause());
            render(64);
            assert(deterministicVoice.SeekToPcmFrame(128));
            assert(deterministicVoice.SetVolume(0.375f));
            assert(deterministicVoice.Play());
            render(511);

            const std::uint64_t scheduledStop = deterministicEngine.GetTimeInPcmFrames() + 97;
            assert(deterministicVoice.ScheduleStopAtEngineFrame(scheduledStop));
            render(128);
            result.finalState = deterministicVoice.GetPlaybackState();
            assert(deterministicVoice.GetCursorInPcmFrames(result.finalCursor));
            result.events = deterministicEngine.DrainPlaybackEvents(64);
            deterministicVoice = {};
            deterministicEngine.Shutdown();
            return result;
        };

        const DeterministicRun first = runDeterministicScenario();
        const DeterministicRun second = runDeterministicScenario();
        assert(first.finalState == AudioPlaybackState::Stopped);
        assert(first.pcm.size() == 960u * 2u);
        bool producedAudibleSamples = false;
        for (float sample : first.pcm) producedAudibleSamples = producedAudibleSamples || std::abs(sample) > 1.0e-5f;
        assert(producedAudibleSamples);
        for (std::size_t sample = 257u * 2u; sample < 321u * 2u; ++sample)
            assert(std::abs(first.pcm[sample]) < 1.0e-7f);
        for (std::size_t sample = 929u * 2u; sample < first.pcm.size(); ++sample)
            assert(std::abs(first.pcm[sample]) < 1.0e-7f);
        assert(first.pcm.size() == second.pcm.size());
        assert(std::equal(first.pcm.begin(), first.pcm.end(), second.pcm.begin(),
            [](float a, float b) {
                std::uint32_t aBits = 0, bBits = 0;
                std::memcpy(&aBits, &a, sizeof(aBits));
                std::memcpy(&bBits, &b, sizeof(bBits));
                return aBits == bBits;
            }));
        assert(first.finalState == second.finalState);
        assert(first.finalCursor == second.finalCursor);
        assert(first.events.size() == second.events.size());
        for (std::size_t i = 0; i < first.events.size(); ++i) {
            assert(first.events[i].type == second.events[i].type);
            assert(first.events[i].sourcePath == second.events[i].sourcePath);
            assert(first.events[i].engineFrame == second.events[i].engineFrame);
            assert(first.events[i].sourceFrame == second.events[i].sourceFrame);
            assert(first.events[i].metadata.title == second.events[i].metadata.title);
        }
    }

    // A minute-long source exercises the actual resource-manager streaming path:
    // playback starts without decoding the whole file, exposes its full duration,
    // and can seek well beyond the initially buffered region.
    const auto streamingPath = std::filesystem::temp_directory_path() / "gplatform-audio-streaming.wav";
    WriteStreamingTestWave(streamingPath);
    AudioPlaybackOptions streamingOptions{};
    streamingOptions.bus = "Effects";
    streamingOptions.stream = true;
    streamingOptions.spatialBlend = 0.0f;
    AudioVoice streamingVoice = engine.PlayFile(streamingPath, streamingOptions);
    assert(streamingVoice);
    std::uint64_t streamingLength = 0;
    assert(streamingVoice.GetLengthInPcmFrames(streamingLength));
    assert(streamingLength == 48000ull * 60ull);
    std::vector<float> streamingPcm(512u * 2u);
    std::uint64_t streamingRead = 0;
    assert(engine.ReadPcmFrames(streamingPcm.data(), 512, streamingRead));
    assert(streamingRead == 512);
    assert(streamingVoice.SeekToPcmFrame(48000ull * 30ull));
    assert(engine.ReadPcmFrames(streamingPcm.data(), 512, streamingRead));
    assert(streamingRead == 512);
    std::uint64_t streamingCursor = 0;
    assert(streamingVoice.GetCursorInPcmFrames(streamingCursor));
    assert(streamingCursor >= 48000ull * 30ull);
    assert(streamingVoice.Stop());
    streamingVoice = {};
    std::error_code streamingCleanup;
    std::filesystem::remove(streamingPath, streamingCleanup);

    // A completed one-shot is reclaimed on the next allocation attempt, so
    // an externally retained handle cannot permanently consume the voice cap.
    AudioPlaybackOptions completedOptions{};
    completedOptions.bus = "Effects";
    AudioVoice completedVoice = engine.PlayFile(wavePath, completedOptions);
    assert(completedVoice);
    std::vector<float> completionOutput(6000u * 2u);
    std::uint64_t completionFramesRead = 0;
    assert(engine.ReadPcmFrames(completionOutput.data(), 6000, completionFramesRead));
    assert(completionFramesRead == 6000);
    assert(!completedVoice.IsPlaying());
    assert(completedVoice.GetPlaybackState() == AudioPlaybackState::Finished);
    assert(!completedVoice.RecoverDecoder());
    assert(completedVoice.GetPlaybackState() == AudioPlaybackState::Finished);
    AudioVoice afterCompletionVoice = engine.PlayFile(wavePath, completedOptions);
    assert(afterCompletionVoice);
    assert(afterCompletionVoice.GetPlaybackState() == AudioPlaybackState::Playing);
    assert(afterCompletionVoice.Stop());
    assert(afterCompletionVoice.GetPlaybackState() == AudioPlaybackState::Stopped);
    completedVoice = {};
    afterCompletionVoice = {};

    // Concurrency is enforced independently by source, category and group.
    AudioConcurrencyRule sourceRule{AudioConcurrencyScope::Source, "ui-click", 1,
        AudioConcurrencyPolicy::RejectNew};
    assert(engine.SetConcurrencyRule(sourceRule));
    AudioPlaybackOptions concurrencyOptions = completedOptions;
    concurrencyOptions.concurrencySource = "ui-click";
    AudioVoice concurrencyFirst = engine.PlayFile(wavePath, concurrencyOptions);
    assert(concurrencyFirst);
    AudioVoice concurrencyRejected = engine.PlayFile(wavePath, concurrencyOptions);
    assert(!concurrencyRejected);
    assert(concurrencyFirst.IsPlaying());
    assert(engine.GetConcurrencyStats().ruleRejections == 1);
    assert(engine.RemoveConcurrencyRule(AudioConcurrencyScope::Source, "ui-click"));
    assert(concurrencyFirst.Stop());
    concurrencyFirst = {};

    AudioConcurrencyRule categoryRule{AudioConcurrencyScope::Category, "weapon", 1,
        AudioConcurrencyPolicy::ReplaceOldest};
    assert(engine.SetConcurrencyRule(categoryRule));
    concurrencyOptions.concurrencySource.clear();
    concurrencyOptions.concurrencyCategory = "weapon";
    AudioVoice categoryFirst = engine.PlayFile(wavePath, concurrencyOptions);
    assert(categoryFirst);
    AudioVoice categoryReplacement = engine.PlayFile(wavePath, concurrencyOptions);
    assert(categoryReplacement && !categoryFirst.IsPlaying());
    assert(engine.GetConcurrencyStats().replacements == 1);
    assert(engine.RemoveConcurrencyRule(AudioConcurrencyScope::Category, "weapon"));
    assert(categoryReplacement.Stop());
    categoryFirst = {};
    categoryReplacement = {};

    AudioConcurrencyRule groupRule{AudioConcurrencyScope::Group, "dialogue", 1,
        AudioConcurrencyPolicy::ReplaceLowestPriority};
    assert(engine.SetConcurrencyRule(groupRule));
    concurrencyOptions.concurrencyCategory.clear();
    concurrencyOptions.concurrencyGroup = "dialogue";
    concurrencyOptions.priority = 0.9f;
    AudioVoice groupFirst = engine.PlayFile(wavePath, concurrencyOptions);
    assert(groupFirst);
    concurrencyOptions.priority = 0.5f;
    AudioVoice lowerReplacement = engine.PlayFile(wavePath, concurrencyOptions);
    assert(!lowerReplacement && groupFirst.IsPlaying());
    concurrencyOptions.priority = 1.0f;
    AudioVoice higherReplacement = engine.PlayFile(wavePath, concurrencyOptions);
    assert(higherReplacement && !groupFirst.IsPlaying());
    assert(engine.RemoveConcurrencyRule(AudioConcurrencyScope::Group, "dialogue"));
    AudioVoiceGroupStats dialogueStats;
    assert(engine.GetVoiceGroupStats("dialogue", dialogueStats));
    assert(dialogueStats.totalVoices == 1 && dialogueStats.playingVoices == 1);
    assert(engine.SetVoiceGroupVolume("dialogue", 0.35f));
    assert(engine.GetVoiceGroupStats("dialogue", dialogueStats));
    assert(std::abs(dialogueStats.volume - 0.35f) < 1e-6f);
    assert(engine.SetVoiceGroupMuted("dialogue", true));
    assert(engine.GetVoiceGroupStats("dialogue", dialogueStats) && dialogueStats.muted);
    assert(engine.SetVoiceGroupMuted("dialogue", false));
    assert(engine.SetVoiceGroupVolume("dialogue", 1.0f));
    assert(engine.StopVoiceGroup("dialogue") == 1);
    assert(!higherReplacement.IsPlaying());
    groupFirst = {};
    higherReplacement = {};
    AudioPlaybackOptions persistentGroupOptions = completedOptions;
    persistentGroupOptions.concurrencyGroup = "dialogue";
    AudioVoice persistentGroupVoice = engine.PlayFile(wavePath, persistentGroupOptions);
    assert(persistentGroupVoice);
    assert(engine.SetVoiceGroupMuted("dialogue", true));
    assert(engine.StopVoiceGroup("dialogue") == 1);
    persistentGroupVoice = {};

    // Tightening a rule while voices are active never retroactively stops them.
    {
        AudioPlaybackOptions liveOptions = completedOptions;
        liveOptions.looping = true;
        liveOptions.concurrencySource = "live-limit-change";
        AudioVoice liveLimitFirst = engine.PlayFile(wavePath, liveOptions);
        AudioVoice liveLimitSecond = engine.PlayFile(wavePath, liveOptions);
        assert(liveLimitFirst && liveLimitSecond);
        AudioConcurrencyRule tightenedRule{AudioConcurrencyScope::Source, "live-limit-change", 1,
            AudioConcurrencyPolicy::RejectNew};
        assert(engine.SetConcurrencyRule(tightenedRule));
        assert(liveLimitFirst.IsPlaying() && liveLimitSecond.IsPlaying());
        AudioVoice overLimitRequest = engine.PlayFile(wavePath, liveOptions);
        assert(!overLimitRequest);
        assert(liveLimitFirst.IsPlaying() && liveLimitSecond.IsPlaying());
        assert(engine.RemoveConcurrencyRule(AudioConcurrencyScope::Source, "live-limit-change"));
        assert(liveLimitFirst.Stop() && liveLimitSecond.Stop());
        liveLimitFirst = {};
        liveLimitSecond = {};
    }

    // Replacing an active rule changes the next admission, not the current voice.
    {
        AudioPlaybackOptions liveOptions = completedOptions;
        liveOptions.looping = true;
        liveOptions.concurrencySource = "live-policy-change";
        AudioVoice beforePolicy = engine.PlayFile(wavePath, liveOptions);
        assert(beforePolicy);
        AudioConcurrencyRule liveRule{AudioConcurrencyScope::Source, "live-policy-change", 1,
            AudioConcurrencyPolicy::RejectNew};
        assert(engine.SetConcurrencyRule(liveRule));
        AudioVoice rejectedByNewRule = engine.PlayFile(wavePath, liveOptions);
        assert(!rejectedByNewRule && beforePolicy.IsPlaying());

        liveRule.policy = AudioConcurrencyPolicy::ReplaceOldest;
        assert(engine.SetConcurrencyRule(liveRule));
        AudioVoice replacementAfterUpdate = engine.PlayFile(wavePath, liveOptions);
        assert(replacementAfterUpdate && !beforePolicy.IsPlaying());
        assert(engine.RemoveConcurrencyRule(AudioConcurrencyScope::Source, "live-policy-change"));
        AudioVoice afterRuleRemoval = engine.PlayFile(wavePath, liveOptions);
        assert(afterRuleRemoval && replacementAfterUpdate.IsPlaying());
        assert(replacementAfterUpdate.Stop() && afterRuleRemoval.Stop());
        beforePolicy = {};
        replacementAfterUpdate = {};
        afterRuleRemoval = {};
    }

    // Source and listener transforms carry position, orientation and velocity into native spatial playback.
    {
        AudioPlaybackOptions spatialOptions = completedOptions;
        spatialOptions.spatialized = true;
        spatialOptions.position = {3.0f, 2.0f, -4.0f};
        spatialOptions.direction = {0.0f, 0.0f, -2.0f};
        spatialOptions.velocity = {4.0f, 0.0f, 0.0f};
        AudioVoice spatialVoice = engine.PlayFile(wavePath, spatialOptions);
        assert(spatialVoice);
        assert(spatialVoice.SetPosition({5.0f, 1.0f, -2.0f}));
        assert(spatialVoice.SetDirection({0.0f, 0.0f, -3.0f}));
        assert(spatialVoice.SetVelocity({0.0f, 2.0f, 0.0f}));
        assert(!spatialVoice.SetDirection({0.0f, 0.0f, 0.0f}));
        assert(engine.SetListener({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f},
            {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}));
        assert(!engine.SetListener({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
            {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}));
        const auto spatialManagerStats = engine.UpdateVoiceSpatialStates();
        AudioVoiceSpatialState spatialSnapshot{};
        assert(spatialVoice.GetSpatialState(spatialSnapshot));
        assert(spatialSnapshot.voiceId == spatialVoice.GetId());
        assert(spatialSnapshot.spatialized);
        assert(spatialSnapshot.position[0] == 5.0f);
        assert(spatialSnapshot.distanceToListener > 5.4f &&
            spatialSnapshot.distanceToListener < 5.6f);
        assert(spatialSnapshot.relativeVelocity[1] == 2.0f);
        assert(spatialSnapshot.radialVelocity > 0.0f);
        assert(spatialManagerStats.voicesEvaluated >= 1);
        assert(spatialManagerStats.spatialVoices >= 1);
        const auto allSpatialStates = engine.GetVoiceSpatialStates();
        assert(!allSpatialStates.empty());
        assert(engine.GetListenerCount() == 4);
        assert(engine.SetListener(1, {5.0f, 1.0f, -1.0f}, {0.0f, 0.0f, -1.0f},
            {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}));
        assert(spatialVoice.SetListenerIndex(1));
        assert(spatialVoice.GetListenerIndex() == 1);
        assert(!spatialVoice.SetListenerIndex(4));
        assert(!engine.SetListener(4, {0.0f,0.0f,0.0f}, {0.0f,0.0f,-1.0f},
            {0.0f,1.0f,0.0f}, {0.0f,0.0f,0.0f}));
        engine.UpdateVoiceSpatialStates();
        assert(spatialVoice.GetSpatialState(spatialSnapshot));
        assert(spatialSnapshot.listenerIndex == 1);
        assert(spatialSnapshot.distanceToListener > 0.99f &&
            spatialSnapshot.distanceToListener < 1.01f);
        assert(spatialVoice.SetListenerIndex(AudioClosestListenerIndex));
        assert(spatialVoice.GetListenerIndex() == AudioClosestListenerIndex);
        engine.UpdateVoiceSpatialStates();
        assert(spatialVoice.GetSpatialState(spatialSnapshot));
        assert(spatialSnapshot.listenerIndex == 1);
        const auto associationStats = engine.GetVoiceSpatialManagerStats();
        assert(associationStats.listenerCount == 4);
        assert(associationStats.closestListenerVoices >= 1);
        assert(spatialVoice.SetListenerIndex(1));
        engine.UpdateVoiceSpatialStates();
        assert(engine.GetVoiceSpatialManagerStats().pinnedListenerVoices >= 1);
        const auto previousSpatialRevision = spatialSnapshot.revision;
        assert(spatialVoice.SetPosition({6.0f, 1.0f, -2.0f}));
        engine.UpdateVoiceSpatialStates();
        assert(spatialVoice.GetSpatialState(spatialSnapshot));
        assert(spatialSnapshot.revision > previousSpatialRevision);
        assert(spatialSnapshot.distanceToListener > 1.4f &&
            spatialSnapshot.distanceToListener < 1.5f);
        AudioAcousticTriangle wall{};
        wall.a = {5.5f, -10.0f, -10.0f};
        wall.b = {5.5f, 10.0f, -10.0f};
        wall.c = {5.5f, 0.0f, 10.0f};
        wall.absorption = 0.8f;
        assert(engine.SetAcousticGeometry({wall}));
        AudioAcousticZone room{};
        room.name = "TestRoom";
        room.busName = "Acoustic/TestRoom";
        room.center = {5.0f, 1.0f, -2.0f};
        room.radius = 4.0f;
        room.environment.wet = 0.5f;
        room.environment.decaySeconds = 2.0f;
        room.environment.highFrequencyDampingHz = 5000.0f;
        assert(engine.SetAcousticZones({room}));
        const auto initialOcclusionStats = engine.UpdateVoiceAcoustics(0.01f);
        assert(initialOcclusionStats.voicesEvaluated >= 1);
        assert(initialOcclusionStats.occlusionStateTransitions >= 1);
        AudioVoiceOcclusionState occlusionState{};
        assert(spatialVoice.GetAcousticOcclusionState(occlusionState));
        assert(occlusionState.targetTransmission < 0.3f);
        assert(occlusionState.currentTransmission < 1.0f &&
            occlusionState.currentTransmission > occlusionState.targetTransmission);
        assert(occlusionState.listenerIndex == 1);
        assert(occlusionState.geometryHitCount >= 1);
        AudioAcousticStats acousticStats{};
        for (int step = 0; step < 12; ++step)
            acousticStats = engine.UpdateVoiceAcoustics(0.05f);
        assert(acousticStats.voicesEvaluated >= 1);
        assert(acousticStats.smoothedGainUpdates >= 1);
        assert(acousticStats.geometryHits >= 1);
        assert(acousticStats.occludedVoices >= 1);
        assert(spatialVoice.GetAcousticOcclusionGain() < 0.3f);
        assert(spatialVoice.GetAcousticZone() == "TestRoom");
        AudioAcousticEnvironment roomEnvironment{};
        assert(engine.GetBusAcousticEnvironment("Acoustic/TestRoom", roomEnvironment));
        assert(std::abs(roomEnvironment.wet - 0.5f) < 0.001f);
        assert(engine.GetAcousticStats().zoneTransitions >= 1);
        assert(engine.SetAcousticGeometry({}));
        assert(spatialVoice.SetPosition({50.0f, 1.0f, -2.0f}));
        AudioAcousticStats outsideStats{};
        for (int step = 0; step < 30; ++step)
            outsideStats = engine.UpdateVoiceAcoustics(0.05f);
        assert(outsideStats.zoneTransitions >= 1);
        assert(spatialVoice.GetAcousticZone().empty());
        assert(spatialVoice.GetAcousticOcclusionGain() > 0.99f);
        assert(spatialVoice.GetAcousticOcclusionState(occlusionState));
        assert(occlusionState.targetTransmission > 0.99f && !occlusionState.occluded);
        assert(spatialVoice.Stop());
    }

    // Spatial voices outside their audible range become virtual while retaining
    // their decoder cursor, then resume from that exact position when audible.
    assert(engine.SetListener({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}));
    AudioPlaybackOptions virtualOptions = completedOptions;
    virtualOptions.spatialized = true;
    virtualOptions.position = {250.0f, 0.0f, 0.0f};
    virtualOptions.maxDistance = 100.0f;
    AudioVoice virtualVoice = engine.PlayFile(wavePath, virtualOptions);
    assert(virtualVoice && virtualVoice.IsPlaying());
    assert(virtualVoice.SetBus("Effects"));
    assert(virtualVoice.SetLoopRegionInPcmFrames(100, 300));
    AudioVoiceEnvelopeConfig virtualEnvelope{};
    virtualEnvelope.attackSeconds = 0.3f;
    virtualEnvelope.decaySeconds = 0.2f;
    virtualEnvelope.sustainLevel = 0.55f;
    virtualEnvelope.releaseSeconds = 0.4f;
    assert(virtualVoice.StartEnvelope(virtualEnvelope));
    assert(engine.UpdateVoiceEnvelopes(0.1f).voicesEvaluated >= 1);
    AudioVoiceEnvelopeState envelopeBeforeVirtualization{};
    assert(virtualVoice.GetEnvelopeState(envelopeBeforeVirtualization));
    const std::uint64_t virtualVoiceId = virtualVoice.GetId();
    AudioAutomationTrack virtualVolumeTrack{};
    virtualVolumeTrack.binding = {AudioAutomationTargetKind::AudioVoice,
        std::to_string(virtualVoiceId), 0, AudioAutomationParameter::Volume};
    assert(virtualVolumeTrack.lane.Insert(0, 0.25f, 0.0f, 4.0f));
    assert(virtualVolumeTrack.lane.Insert(4800, 0.75f, 0.0f, 4.0f));
    std::vector<AudioAutomationTrack> virtualTracks;
    virtualTracks.push_back(std::move(virtualVolumeTrack));
    assert(engine.SetPlaybackAutomationTracks(std::move(virtualTracks)));
    std::vector<float> virtualWarmup(128u * 2u);
    std::uint64_t virtualFrames = 0;
    assert(engine.ReadPcmFrames(virtualWarmup.data(), 128, virtualFrames) && virtualFrames == 128);
    std::uint64_t cursorBeforeVirtualization = 0;
    assert(virtualVoice.GetCursorInPcmFrames(cursorBeforeVirtualization));
    const auto virtualStats = engine.UpdateVoiceVirtualization();
    assert(virtualVoice.GetPlaybackState() == AudioPlaybackState::Virtualized);
    assert(virtualStats.virtualized == 1 && virtualStats.currentlyVirtualized == 1);
    assert(virtualVoice.GetId() == virtualVoiceId);
    assert(virtualVoice.GetBus() == "Effects");
    assert(virtualVoice.GetLooping());
    std::uint64_t loopBegin = 0, loopEnd = 0;
    assert(virtualVoice.GetLoopRegionInPcmFrames(loopBegin, loopEnd));
    assert(loopBegin == 100 && loopEnd == 300);
    assert(virtualVoice.GetCursorInPcmFrames(virtualFrames));
    assert(virtualFrames == cursorBeforeVirtualization);
    assert(engine.ReadPcmFrames(virtualWarmup.data(), 128, virtualFrames) && virtualFrames == 128);
    assert(virtualVoice.GetCursorInPcmFrames(virtualFrames));
    assert(virtualFrames == cursorBeforeVirtualization);
    assert(virtualVoice.SeekToPcmFrame(200));
    assert(virtualVoice.GetCursorInPcmFrames(virtualFrames) && virtualFrames == 200);
    AudioSourceClockSnapshot virtualClock{};
    assert(virtualVoice.GetSourceClockSnapshot(virtualClock));
    assert(virtualClock.source.framePosition == 200);
    (void)engine.UpdateVoiceEnvelopes(0.1f);
    AudioVoiceEnvelopeState frozenEnvelope{};
    assert(virtualVoice.GetEnvelopeState(frozenEnvelope));
    assert(frozenEnvelope.stage == envelopeBeforeVirtualization.stage);
    assert(std::abs(frozenEnvelope.elapsedSeconds - envelopeBeforeVirtualization.elapsedSeconds) < 0.0001f);
    assert(engine.EvaluatePlaybackAutomation(2400));
    assert(std::abs(virtualVoice.GetVolume() - 0.5f) < 0.001f);
    AudioPlaybackOptions occupyingOptions = completedOptions;
    AudioVoice occupyingVoice = engine.PlayFile(wavePath, occupyingOptions);
    assert(occupyingVoice && occupyingVoice.IsPlaying());
    assert(virtualVoice.SetPosition({10.0f, 0.0f, 0.0f}));
    const auto deferredStats = engine.UpdateVoiceVirtualization();
    assert(virtualVoice.GetPlaybackState() == AudioPlaybackState::Virtualized);
    assert(deferredStats.reactivationDeferredByVoiceBudget == 1);
    assert(occupyingVoice.Stop());
    occupyingVoice = {};
    const auto reactivatedStats = engine.UpdateVoiceVirtualization();
    assert(virtualVoice.GetPlaybackState() == AudioPlaybackState::Playing);
    assert(reactivatedStats.reactivated == 1 && reactivatedStats.currentlyVirtualized == 0);
    assert(virtualVoice.GetId() == virtualVoiceId);
    assert(virtualVoice.GetBus() == "Effects");
    assert(virtualVoice.GetLooping());
    assert(virtualVoice.GetLoopRegionInPcmFrames(loopBegin, loopEnd));
    assert(loopBegin == 100 && loopEnd == 300);
    assert(std::abs(virtualVoice.GetVolume() - 0.5f) < 0.001f);
    assert(virtualVoice.GetCursorInPcmFrames(virtualFrames) && virtualFrames == 200);
    assert(engine.ReadPcmFrames(virtualWarmup.data(), 128, virtualFrames) && virtualFrames == 128);
    assert(virtualVoice.GetCursorInPcmFrames(virtualFrames));
    assert(virtualFrames >= 100 && virtualFrames < 300 && virtualFrames != 200);
    AudioVoiceEnvelopeState resumedEnvelope{};
    assert(virtualVoice.GetEnvelopeState(resumedEnvelope));
    assert(resumedEnvelope.stage == envelopeBeforeVirtualization.stage);
    assert(std::abs(resumedEnvelope.elapsedSeconds - envelopeBeforeVirtualization.elapsedSeconds) < 0.0001f);
    assert(engine.UpdateVoiceEnvelopes(0.05f).voicesEvaluated >= 1);
    engine.ClearPlaybackAutomationTracks();
    assert(virtualVoice.Stop());
    virtualVoice = {};

    // Native data-source loop points wrap at exact source PCM frames on both
    // spatial and non-spatial paths, rather than restarting the whole file.
    {
        AudioVoice loopVoice = engine.PlayFile(wavePath, completedOptions);
        assert(loopVoice);
        assert(!loopVoice.SetLoopRegionInPcmFrames(300, 100));
        assert(!loopVoice.SetLoopRegionInPcmFrames(0, 4801));
        assert(loopVoice.SetLoopRegionInPcmFrames(100, 300));
        std::uint64_t loopBegin = 0, loopEnd = 0;
        assert(loopVoice.GetLoopRegionInPcmFrames(loopBegin, loopEnd));
        assert(loopBegin == 100 && loopEnd == 300);
        assert(loopVoice.SeekToPcmFrame(100));
        std::vector<float> loopPcm(450u * 2u);
        std::uint64_t loopFramesRead = 0;
        assert(engine.ReadPcmFrames(loopPcm.data(), 450, loopFramesRead));
        assert(loopFramesRead == 450);
        std::uint64_t loopCursor = 0;
        assert(loopVoice.GetCursorInPcmFrames(loopCursor));
        assert(loopCursor == 150);
        // The cursor proves the decoder wrapped inside the requested interval.
        assert(loopVoice.ClearLoopRegion());
        assert(loopVoice.GetLoopRegionInPcmFrames(loopBegin, loopEnd));
        assert(loopBegin == 0 && loopEnd == 4800);
        assert(loopVoice.Stop());
        loopVoice = {};
    }

    AudioPlaybackOptions playback{};
    playback.bus = "Effects";
    playback.priority = 0.25f;
    AudioVoice voice = engine.PlayFile(wavePath, playback);
    assert(voice);
    assert(voice.GetBus() == "Effects");
    assert(!voice.SetBus("Missing/Bus"));
    assert(voice.GetBus() == "Effects");
    assert(voice.SetBus("Master"));
    assert(voice.GetBus() == "Master");
    assert(voice.SetBus("Effects"));
    assert(voice.GetBus() == "Effects");
    AudioVoiceRoutingRule genreRoute{};
    genreRoute.genre = "SFX";
    genreRoute.targetBus = "Effects";
    genreRoute.priority = 10;
    AudioVoiceRoutingRule categoryRoute{};
    categoryRoute.category = "weapon";
    categoryRoute.targetBus = "Master";
    categoryRoute.priority = 20;
    assert(engine.SetVoiceRoutingRules({genreRoute, categoryRoute}));
    AudioPlaybackOptions routedOptions = playback;
    routedOptions.metadata.genre = "SFX";
    routedOptions.concurrencyCategory = "weapon";
    AudioVoice routedVoice = engine.PlayFile(wavePath, routedOptions);
    assert(routedVoice && routedVoice.GetBus() == "Master");
    assert(engine.GetVoiceRoutingStats().rulesInstalled >= 1);
    // Replacing policy immediately re-routes the live voice to the best remaining match.
    assert(engine.SetVoiceRoutingRules({genreRoute}));
    assert(routedVoice.GetBus() == "Effects");
    assert(engine.GetVoiceRoutingStats().voicesRouted >= 2);
    assert(routedVoice.Release());
    // The decoder reports the file's native PCM format while the engine exposes
    // its negotiated float mix format; miniaudio performs the conversion between them.
    AudioFormatInfo sourceFormat{};
    assert(voice.GetSourceFormat(sourceFormat));
    assert(sourceFormat.IsValid());
    assert(sourceFormat.sampleFormat == AudioSampleFormat::Signed16);
    assert(sourceFormat.sampleRate == 48000 && sourceFormat.channels == 2);
    AudioSourceClockSnapshot sourceClock{};
    assert(voice.GetSourceClockSnapshot(sourceClock));
    assert(sourceClock.source.available && sourceClock.source.domain == AudioClockDomain::AudioSource);
    assert(sourceClock.source.sampleRate == sourceFormat.sampleRate && sourceClock.engineMixSampleRate == engine.GetSampleRate());
    const AudioFormatInfo outputFormat = engine.GetOutputFormat();
    assert(outputFormat.IsValid());
    assert(outputFormat.sampleFormat == AudioSampleFormat::Float32);
    assert(outputFormat.sampleRate == engine.GetSampleRate());
    assert(outputFormat.channels == engine.GetChannels());
    std::array<float, 256> meterOutput{};
    std::uint64_t meterFramesRead = 0;
    assert(engine.ReadPcmFrames(meterOutput.data(), 128, meterFramesRead));
    std::uint64_t decoderCursorBeforeRecovery = 0;
    assert(voice.GetCursorInPcmFrames(decoderCursorBeforeRecovery));
    assert(voice.RecoverDecoder());
    AudioVoiceFormatSnapshot recoveredFormatSnapshot{};
    assert(voice.GetFormatSnapshot(recoveredFormatSnapshot));
    assert(recoveredFormatSnapshot.sourceFormat.sampleFormat == AudioSampleFormat::Signed16);
    assert(recoveredFormatSnapshot.sourceFormat.sampleRate == 48000);
    assert(recoveredFormatSnapshot.sourceFormat.channels == 2);
    assert(recoveredFormatSnapshot.mixFormat.sampleFormat == AudioSampleFormat::Float32);
    assert(recoveredFormatSnapshot.mixFormat.sampleRate == engine.GetSampleRate());
    assert(recoveredFormatSnapshot.mixFormat.channels == engine.GetChannels());
    assert(voice.IsPlaying());
    std::uint64_t decoderCursorAfterRecovery = 0;
    assert(voice.GetCursorInPcmFrames(decoderCursorAfterRecovery));
    assert(decoderCursorAfterRecovery >= decoderCursorBeforeRecovery);
    assert(voice.Pause());
    std::uint64_t pausedDecoderCursor = 0;
    assert(voice.GetCursorInPcmFrames(pausedDecoderCursor));
    assert(pausedDecoderCursor >= decoderCursorBeforeRecovery);
    assert(voice.RecoverDecoder());
    assert(voice.IsPaused());
    assert(voice.Play());
    assert(voice.IsPlaying());

    // Missing and malformed files produce typed, path-specific diagnostics.
    const auto missingPath = std::filesystem::temp_directory_path() / "gplatform-audio-file-that-does-not-exist.wav";
    std::filesystem::remove(missingPath);
    assert(!engine.PlayFile(missingPath, playback));
    auto missingError = engine.GetLastErrorInfo();
    assert(missingError.code == AudioPlaybackErrorCode::FileNotFound);
    assert(missingError.sourcePath == missingPath.string());
    AudioPlaybackOptions invalidPlayback = playback;
    invalidPlayback.pitch = 0.0f;
    assert(!engine.PlayFile(wavePath, invalidPlayback));
    assert(engine.GetLastErrorInfo().code == AudioPlaybackErrorCode::InvalidRequest);

    // A malformed high-priority replacement must not steal the currently
    // playing voice when decoder initialization fails under a one-voice budget.
    const auto malformedPath = std::filesystem::temp_directory_path() / "gplatform-audio-malformed-replacement.wav";
    {
        std::ofstream malformed(malformedPath, std::ios::binary | std::ios::trunc);
        assert(malformed);
        malformed.write("not-a-wave-file", 15);
        malformed.flush();
        assert(malformed);
    }
    AudioPlaybackOptions replacementOptions = playback;
    replacementOptions.priority = 1.0f;
    assert(!engine.PlayFile(malformedPath, replacementOptions));
    assert(!engine.GetLastError().empty());
    const auto malformedError = engine.GetLastErrorInfo();
    assert(malformedError.code == AudioPlaybackErrorCode::SourceFileRejected);
    assert(malformedError.nativeResult != 0);
    assert(malformedError.sourcePath == malformedPath.string());
    assert(voice.IsPlaying());

    // Protected voices and paused/scheduled reservations are not stealable.
    assert(voice.SetStealable(false));
    assert(!engine.PlayFile(wavePath, replacementOptions));
    assert(voice.IsPlaying());
    assert(voice.SetStealable(true));

    // A lower-priority request is rejected without disturbing the current voice.
    AudioPlaybackOptions lowerPriorityOptions = playback;
    lowerPriorityOptions.priority = 0.1f;
    assert(!engine.PlayFile(wavePath, lowerPriorityOptions));
    assert(voice.IsPlaying());

    // A valid higher-priority replacement is committed and then steals the old voice.
    AudioVoice replacementVoice = engine.PlayFile(wavePath, replacementOptions);
    assert(replacementVoice);
    assert(!voice.IsPlaying());
    const auto stealingStats = engine.GetVoiceStealingStats();
    assert(stealingStats.stealAttempts >= 3);
    assert(stealingStats.voicesStolen == 1);
    assert(stealingStats.rejectedAtCapacity >= 2);
    assert(stealingStats.protectedVoicesSkipped >= 1);
    assert(stealingStats.peakActiveVoices == 1);
    voice = std::move(replacementVoice);
    assert(voice.IsPlaying());

    std::error_code malformedCleanup;
    std::filesystem::remove(malformedPath, malformedCleanup);

    const auto meterStats = engine.GetBusDspRuntimeStats("Effects");
    assert(meterStats.callbackCount > 0);
    assert(meterStats.peakLevel > 0.0f);
    assert(meterStats.rmsLevel > 0.0f);
    std::uint64_t durationFrames = 0;
    assert(voice.GetLengthInPcmFrames(durationFrames));
    assert(durationFrames == 4800);
    assert(!voice.SeekToPcmFrame(durationFrames + 1));
    assert(voice.IsPlaying());
    assert(voice.GetPlaybackState() == AudioPlaybackState::Playing);
    assert(voice.Play()); // Play is idempotent while the voice is already running.
    assert(voice.Pause());
    assert(voice.IsPaused());
    assert(voice.GetPlaybackState() == AudioPlaybackState::Paused);
    assert(!voice.Pause());
    // Pausing must silence the actual rendered signal, not merely flip state.
    std::vector<float> pausedOutput(256u * 2u);
    std::uint64_t pausedFramesRead = 0;
    assert(engine.ReadPcmFrames(pausedOutput.data(), 256, pausedFramesRead));
    assert(pausedFramesRead == 256);
    float pausedEnergy = 0.0f;
    for (float sample : pausedOutput) pausedEnergy += std::abs(sample);
    assert(pausedEnergy < 1.0e-5f);
    std::uint64_t pausedFrame = 0;
    assert(voice.GetCursorInPcmFrames(pausedFrame));
    assert(voice.SeekToPcmFrame(2400));
    assert(voice.GetCursorInPcmFrames(pausedFrame) && pausedFrame == 2400);
    assert(voice.Play());
    assert(voice.IsPlaying() && !voice.IsPaused());
    assert(voice.GetPlaybackState() == AudioPlaybackState::Playing);
    // Resume after a paused seek must produce non-silent PCM from the new cursor.
    std::vector<float> resumedOutput(256u * 2u);
    std::uint64_t resumedFramesRead = 0;
    assert(engine.ReadPcmFrames(resumedOutput.data(), 256, resumedFramesRead));
    assert(resumedFramesRead == 256);
    float resumedEnergy = 0.0f;
    for (float sample : resumedOutput) resumedEnergy += std::abs(sample);
    assert(resumedEnergy > 0.01f);
    assert(voice.Stop());
    assert(voice.GetPlaybackState() == AudioPlaybackState::Stopped);
    assert(voice.GetCursorInPcmFrames(pausedFrame) && pausedFrame == 0);
    assert(voice.Play()); // Stopped voices restart from frame zero.
    assert(voice.GetPlaybackState() == AudioPlaybackState::Playing);
    assert(voice.Stop());
    voice = {};

    // StopAll must stop both internal playback paths. With a fully non-spatial
    // blend, the secondary decoder is the audible path; verify rendered PCM
    // becomes silent rather than checking only the primary voice handle.
    AudioPlaybackOptions stopAllOptions{};
    stopAllOptions.bus = "Effects";
    stopAllOptions.spatialBlend = 0.0f;
    AudioVoice stopAllVoice = engine.PlayFile(wavePath, stopAllOptions);
    assert(stopAllVoice);
    std::vector<float> audibleBeforeStop(512u * 2u);
    std::uint64_t audibleFramesRead = 0;
    assert(engine.ReadPcmFrames(audibleBeforeStop.data(), 512, audibleFramesRead));
    assert(audibleFramesRead == 512);
    float energyBeforeStop = 0.0f;
    for (float sample : audibleBeforeStop) energyBeforeStop += std::abs(sample);
    assert(energyBeforeStop > 0.01f);
    engine.StopAll();
    assert(!stopAllVoice.IsPlaying());
    std::vector<float> silentAfterStop(512u * 2u);
    std::uint64_t silentFramesRead = 0;
    assert(engine.ReadPcmFrames(silentAfterStop.data(), 512, silentFramesRead));
    assert(silentFramesRead == 512);
    float energyAfterStop = 0.0f;
    for (float sample : silentAfterStop) energyAfterStop += std::abs(sample);
    assert(energyAfterStop < 1.0e-5f);
    stopAllVoice = {};

    // Schedule a start at an absolute engine PCM frame. The first 257 output
    // frames must remain silent; the very next frame must contain source PCM.
    AudioPlaybackOptions scheduledOptions{};
    scheduledOptions.bus = "Effects";
    scheduledOptions.spatialBlend = 0.0f;
    const std::uint64_t startNow = engine.GetTimeInPcmFrames();
    assert(startNow > 0);
    AudioPlaybackOptions staleScheduledOptions{};
    staleScheduledOptions.startAtEngineFrame = startNow - 1;
    assert(!engine.PlayFile(wavePath, staleScheduledOptions));
    scheduledOptions.startAtEngineFrame = startNow + 257;
    AudioVoice scheduledVoice = engine.PlayFile(wavePath, scheduledOptions);
    assert(scheduledVoice);
    assert(scheduledVoice.GetPlaybackState() == AudioPlaybackState::Scheduled);
    assert(!scheduledVoice.ScheduleStartAtEngineFrame(startNow - 1));
    assert(scheduledVoice.GetPlaybackState() == AudioPlaybackState::Scheduled);
    // An explicit Stop cancels a pending future start; a later Play is immediate.
    assert(scheduledVoice.Stop());
    assert(scheduledVoice.GetPlaybackState() == AudioPlaybackState::Stopped);
    assert(scheduledVoice.Play());
    std::array<float, 2> immediateAfterCancel{};
    std::uint64_t immediateAfterCancelRead = 0;
    assert(engine.ReadPcmFrames(immediateAfterCancel.data(), 1, immediateAfterCancelRead));
    assert(immediateAfterCancelRead == 1);
    assert(std::abs(immediateAfterCancel[0]) > 0.01f);
    assert(scheduledVoice.Stop());
    const std::uint64_t restartedScheduleNow = engine.GetTimeInPcmFrames();
    assert(scheduledVoice.ScheduleStartAtEngineFrame(restartedScheduleNow + 257));
    std::vector<float> beforeScheduledStart(257u * 2u);
    std::uint64_t beforeScheduledStartRead = 0;
    assert(engine.ReadPcmFrames(beforeScheduledStart.data(), 257, beforeScheduledStartRead));
    assert(beforeScheduledStartRead == 257);
    float beforeScheduledStartEnergy = 0.0f;
    for (float sample : beforeScheduledStart) beforeScheduledStartEnergy += std::abs(sample);
    assert(beforeScheduledStartEnergy < 1.0e-5f);
    std::array<float, 2> firstScheduledFrame{};
    std::uint64_t firstScheduledFrameRead = 0;
    assert(engine.ReadPcmFrames(firstScheduledFrame.data(), 1, firstScheduledFrameRead));
    assert(firstScheduledFrameRead == 1);
    assert(std::abs(firstScheduledFrame[0]) > 0.01f);
    assert(scheduledVoice.GetPlaybackState() == AudioPlaybackState::Playing);

    // Gapless queue preloads the next decoder and schedules its first PCM frame
    // at the exact end of the current source on the engine's absolute frame clock.
    AudioPlaybackOptions gaplessOptions{};
    gaplessOptions.bus = "Effects";
    gaplessOptions.spatialBlend = 0.0f;
    AudioVoice gaplessCurrent = engine.PlayFile(wavePath, gaplessOptions);
    assert(gaplessCurrent);
    std::uint64_t gaplessLength = 0;
    assert(gaplessCurrent.GetLengthInPcmFrames(gaplessLength) && gaplessLength == 4800);
    AudioVoice gaplessNext = engine.QueueGaplessNext(gaplessCurrent, wavePath, gaplessOptions);
    assert(gaplessNext);
    assert(gaplessNext.GetPlaybackState() == AudioPlaybackState::Scheduled);
    std::vector<float> beforeGaplessBoundary(4799u * 2u);
    std::uint64_t beforeGaplessRead = 0;
    assert(engine.ReadPcmFrames(beforeGaplessBoundary.data(), 4799, beforeGaplessRead));
    assert(beforeGaplessRead == 4799);
    std::array<float, 2> gaplessBoundaryFrame{};
    std::uint64_t gaplessBoundaryRead = 0;
    assert(engine.ReadPcmFrames(gaplessBoundaryFrame.data(), 1, gaplessBoundaryRead));
    assert(gaplessBoundaryRead == 1);
    assert(std::abs(gaplessBoundaryFrame[0]) > 0.1f);
    assert(gaplessNext.GetPlaybackState() == AudioPlaybackState::Playing);
    assert(gaplessCurrent.GetPlaybackState() == AudioPlaybackState::Finished);
    assert(gaplessNext.Stop());
    gaplessCurrent = {};
    gaplessNext = {};

    // A scheduled stop is also applied on its exact engine PCM frame.
    const std::uint64_t stopNow = engine.GetTimeInPcmFrames();
    assert(!scheduledVoice.ScheduleStopAtEngineFrame(stopNow));
    const std::uint64_t stopFrame = stopNow + 257;
    assert(scheduledVoice.ScheduleStopAtEngineFrame(stopFrame));
    assert(!scheduledVoice.ScheduleStopAtEngineFrame(stopFrame + 1));
    std::vector<float> beforeScheduledStop(257u * 2u);
    std::uint64_t beforeScheduledStopRead = 0;
    assert(engine.ReadPcmFrames(beforeScheduledStop.data(), 257, beforeScheduledStopRead));
    assert(beforeScheduledStopRead == 257);
    assert(std::abs(beforeScheduledStop.back()) > 1.0e-5f);
    std::array<float, 2> firstFrameAfterScheduledStop{};
    std::uint64_t firstFrameAfterScheduledStopRead = 0;
    assert(engine.ReadPcmFrames(firstFrameAfterScheduledStop.data(), 1, firstFrameAfterScheduledStopRead));
    assert(firstFrameAfterScheduledStopRead == 1);
    assert(std::abs(firstFrameAfterScheduledStop[0]) < 1.0e-5f);
    assert(scheduledVoice.GetPlaybackState() == AudioPlaybackState::Stopped);

    // Stop cancels a pending future start; a later Play must start immediately.
    AudioPlaybackOptions cancelledStartOptions{};
    cancelledStartOptions.bus = "Effects";
    cancelledStartOptions.spatialBlend = 0.0f;
    cancelledStartOptions.startAtEngineFrame = engine.GetTimeInPcmFrames() + 257;
    AudioVoice cancelledStartVoice = engine.PlayFile(wavePath, cancelledStartOptions);
    assert(cancelledStartVoice);
    assert(cancelledStartVoice.GetPlaybackState() == AudioPlaybackState::Scheduled);
    assert(cancelledStartVoice.Stop());
    assert(cancelledStartVoice.Play());
    std::array<float, 2> immediateAfterCancelledPlayFile{};
    std::uint64_t immediateAfterCancelledPlayFileRead = 0;
    assert(engine.ReadPcmFrames(immediateAfterCancelledPlayFile.data(), 1, immediateAfterCancelledPlayFileRead));
    assert(immediateAfterCancelledPlayFileRead == 1);
    assert(std::abs(immediateAfterCancelledPlayFile[0]) > 0.01f);
    assert(cancelledStartVoice.Stop());
    cancelledStartVoice = {};

    // Pausing cancels a pending scheduled stop. Resuming after that old deadline
    // must keep producing PCM instead of inheriting the stale stop command.
    assert(scheduledVoice.Play());
    const std::uint64_t cancellableStopFrame = engine.GetTimeInPcmFrames() + 32;
    assert(scheduledVoice.ScheduleStopAtEngineFrame(cancellableStopFrame));
    assert(scheduledVoice.Pause());
    std::array<float, 128> pausedScheduledStopOutput{};
    std::uint64_t pausedScheduledStopFrames = 0;
    assert(engine.ReadPcmFrames(pausedScheduledStopOutput.data(), 64, pausedScheduledStopFrames));
    assert(pausedScheduledStopFrames == 64);
    float pausedScheduledStopEnergy = 0.0f;
    for (float sample : pausedScheduledStopOutput) pausedScheduledStopEnergy += std::abs(sample);
    assert(pausedScheduledStopEnergy < 1.0e-5f);
    assert(scheduledVoice.Play());
    std::array<float, 128> resumedPastCancelledStop{};
    std::uint64_t resumedPastCancelledStopFrames = 0;
    assert(engine.ReadPcmFrames(resumedPastCancelledStop.data(), 64, resumedPastCancelledStopFrames));
    assert(resumedPastCancelledStopFrames == 64);
    float resumedPastCancelledStopEnergy = 0.0f;
    for (float sample : resumedPastCancelledStop) resumedPastCancelledStopEnergy += std::abs(sample);
    assert(resumedPastCancelledStopEnergy > 0.01f);
    scheduledVoice = {};

    // The playlist owns stable item IDs, supports live reordering, and advances
    // only after the actual engine voice reports completion.
    {
        AudioPlaybackQueue queue(engine);
        AudioPlaybackOptions queueOptions{};
        queueOptions.bus = "Effects";
        queueOptions.spatialBlend = 0.0f;
        const auto firstId = queue.Add(wavePath, queueOptions);
        const auto thirdId = queue.Add(wavePath, queueOptions);
        const auto secondId = queue.Insert(1, wavePath, queueOptions);
        assert(firstId != 0 && secondId != 0 && thirdId != 0);
        auto snapshot = queue.GetSnapshot();
        assert(snapshot.items.size() == 3);
        assert(snapshot.items[0].id == firstId && snapshot.items[1].id == secondId);
        assert(queue.Move(2, 1));
        snapshot = queue.GetSnapshot();
        assert(snapshot.items[1].id == thirdId && snapshot.items[2].id == secondId);
        assert(queue.Remove(thirdId));
        assert(queue.Play());
        assert(queue.GetSnapshot().currentItemId == firstId);
        std::vector<float> firstTrackPcm(4800u * 2u);
        std::uint64_t firstTrackFrames = 0;
        assert(engine.ReadPcmFrames(firstTrackPcm.data(), 4800, firstTrackFrames));
        assert(firstTrackFrames == 4800);
        assert(queue.Update());
        snapshot = queue.GetSnapshot();
        assert(snapshot.currentItemId == secondId);
        assert(snapshot.state == AudioQueueState::Playing);
        assert(queue.Pause());
        assert(queue.GetSnapshot().state == AudioQueueState::Paused);
        assert(queue.Resume());
        assert(queue.Stop());
        assert(queue.GetSnapshot().state == AudioQueueState::Stopped);
        assert(queue.Play());
        std::vector<float> finalTrackPcm(4800u * 2u);
        std::uint64_t finalTrackFrames = 0;
        assert(engine.ReadPcmFrames(finalTrackPcm.data(), 4800, finalTrackFrames));
        assert(finalTrackFrames == 4800);
        assert(!queue.Update());
        assert(queue.GetSnapshot().state == AudioQueueState::Finished);
        queue.SetRepeatMode(AudioQueueRepeatMode::RepeatAll);
        assert(queue.Play());
        assert(queue.Next());
        assert(queue.GetSnapshot().currentItemId == firstId);
        assert(queue.Previous());
        assert(queue.GetSnapshot().currentItemId == secondId);
        queue.Clear();
        assert(queue.GetSnapshot().state == AudioQueueState::Empty);
        assert(queue.GetSnapshot().items.empty());
    }

    // Voice state transitions are validated centrally and accounted by edge.
    {
        AudioEngine stateMachineEngine;
        AudioEngineConfig stateMachineConfig{};
        stateMachineConfig.noDevice = true;
        stateMachineConfig.maxVoices = 2;
        stateMachineConfig.maxBuses = 1;
        stateMachineConfig.timelineBufferFrames = 256;
        assert(stateMachineEngine.Initialize(stateMachineConfig));
        AudioVoice stateMachineVoice = stateMachineEngine.PlayFile(wavePath);
        assert(stateMachineVoice);
        assert(stateMachineVoice.GetPlaybackState() == AudioPlaybackState::Playing);
        assert(stateMachineVoice.Pause());
        assert(stateMachineVoice.GetPlaybackState() == AudioPlaybackState::Paused);
        assert(stateMachineVoice.Play());
        assert(stateMachineVoice.GetPlaybackState() == AudioPlaybackState::Playing);
        assert(stateMachineVoice.Stop());
        assert(stateMachineVoice.GetPlaybackState() == AudioPlaybackState::Stopped);
        const auto transitions = stateMachineEngine.GetVoiceStateMachineStats();
        assert(transitions.acceptedTransitions >= 3);
        assert(transitions.rejectedTransitions == 0);
        assert(transitions.transitions[static_cast<std::size_t>(AudioPlaybackState::Ready)]
            [static_cast<std::size_t>(AudioPlaybackState::Playing)] == 1);
        assert(transitions.transitions[static_cast<std::size_t>(AudioPlaybackState::Playing)]
            [static_cast<std::size_t>(AudioPlaybackState::Paused)] == 1);
        assert(transitions.transitions[static_cast<std::size_t>(AudioPlaybackState::Paused)]
            [static_cast<std::size_t>(AudioPlaybackState::Playing)] == 1);
        assert(transitions.transitions[static_cast<std::size_t>(AudioPlaybackState::Playing)]
            [static_cast<std::size_t>(AudioPlaybackState::Stopped)] == 1);
        assert(stateMachineVoice.Release());
        assert(stateMachineVoice.GetPlaybackState() == AudioPlaybackState::Invalidated);
        // Invalidation is terminal: a retained stale handle must not resurrect
        // native decoder resources or alter the terminal state.
        assert(!stateMachineVoice.RecoverDecoder());
        assert(stateMachineVoice.GetPlaybackState() == AudioPlaybackState::Invalidated);
        assert(stateMachineEngine.GetVoiceStateMachineStats().rejectedTransitions == 0);
        stateMachineVoice = {};
        stateMachineEngine.Shutdown();
    }

    // Native miniaudio sound resources remain owned until the last voice
    // handle releases them, or the engine explicitly shuts them down.
    {
        AudioEngine ownershipEngine;
        AudioEngineConfig ownershipConfig{};
        ownershipConfig.noDevice = true;
        assert(ownershipEngine.Initialize(ownershipConfig));
        AudioVoice firstOwner = ownershipEngine.PlayFile(wavePath);
        assert(firstOwner);
        auto ownership = ownershipEngine.GetResourceOwnershipStats();
        assert(ownership.nativeSoundsAcquired == 2);
        assert(ownership.nativeSoundsReleased == 0);
        assert(ownership.activeNativeSounds == 2);
        assert(ownership.peakActiveNativeSounds == 2);

        AudioVoice sharedOwner = firstOwner;
        firstOwner = {};
        ownership = ownershipEngine.GetResourceOwnershipStats();
        assert(ownership.activeNativeSounds == 2);
        sharedOwner = {};
        ownership = ownershipEngine.GetResourceOwnershipStats();
        assert(ownership.nativeSoundsReleased == 2);
        assert(ownership.activeNativeSounds == 0);

        AudioVoice shutdownOwned = ownershipEngine.PlayFile(wavePath);
        assert(shutdownOwned);
        ownershipEngine.Shutdown();
        ownership = ownershipEngine.GetResourceOwnershipStats();
        assert(ownership.nativeSoundsAcquired == 4);
        assert(ownership.nativeSoundsReleased == 4);
        assert(ownership.activeNativeSounds == 0);
        assert(ownership.shutdownReleasedSounds == 2);
        assert(shutdownOwned.GetPlaybackState() == AudioPlaybackState::Invalidated);
        shutdownOwned = {};
        ownership = ownershipEngine.GetResourceOwnershipStats();
        assert(ownership.nativeSoundsReleased == 4);
        assert(ownership.activeNativeSounds == 0);
    }

    // Playback notifications reflect successful starts, explicit stops,
    // natural completion, FIFO draining, and bounded-queue accounting.
    {
        AudioEngine eventEngine;
        AudioEngineConfig eventConfig{};
        eventConfig.noDevice = true;
        eventConfig.maxBuses = 1;
        eventConfig.timelineBufferFrames = 256;
        assert(eventEngine.Initialize(eventConfig));
        AudioPlaybackOptions metadataOptions{};
        metadataOptions.metadata.title = "GPlatform Test Track";
        metadataOptions.metadata.artist = "GPlatform Audio";
        metadataOptions.metadata.album = "Playback Metadata";
        metadataOptions.metadata.genre = "Test";
        metadataOptions.metadata.year = 2026;
        metadataOptions.metadata.trackNumber = 2;
        metadataOptions.metadata.trackCount = 5;
        metadataOptions.metadata.durationMilliseconds = 100;
        metadataOptions.metadata.artworkUri = "asset://covers/test.png";
        AudioVoice eventVoice = eventEngine.PlayFile(wavePath, metadataOptions);
        assert(eventVoice);
        auto metadata = eventVoice.GetMetadata();
        assert(metadata.title == "GPlatform Test Track");
        assert(metadata.artist == "GPlatform Audio");
        assert(metadata.trackNumber == 2 && metadata.trackCount == 5);
        assert(metadata.durationMilliseconds == 100);
        auto events = eventEngine.DrainPlaybackEvents();
        assert(events.size() == 2);
        assert(events[0].type == AudioPlaybackEventType::Created);
        assert(events[1].type == AudioPlaybackEventType::Started);
        assert(events[0].sequence != 0 && events[1].sequence > events[0].sequence);
        assert(events[1].voiceId == eventVoice.GetId());
        assert(events[1].playbackState == AudioPlaybackState::Playing);
        assert(events[1].sourcePath.size() != 0);
        assert(events[1].metadata.title == "GPlatform Test Track");
        assert(events[1].metadata.album == "Playback Metadata");
        assert(eventEngine.GetPlaybackEventStats().drained == 2);
        AudioPlaybackMetadata updatedMetadata = metadata;
        updatedMetadata.title = "Updated While Playing";
        updatedMetadata.trackNumber = 3;
        assert(eventVoice.SetMetadata(updatedMetadata));
        metadata = eventVoice.GetMetadata();
        assert(metadata.title == "Updated While Playing" && metadata.trackNumber == 3);
        AudioPlaybackMetadata invalidMetadata = updatedMetadata;
        invalidMetadata.trackNumber = 8;
        assert(!eventVoice.SetMetadata(invalidMetadata));
        assert(eventVoice.Pause());
        events = eventEngine.DrainPlaybackEvents();
        assert(events.size() == 1 && events[0].type == AudioPlaybackEventType::Paused);
        assert(eventVoice.Play());
        events = eventEngine.DrainPlaybackEvents();
        assert(events.size() == 1 && events[0].type == AudioPlaybackEventType::Resumed);
        assert(eventVoice.Stop());
        events = eventEngine.DrainPlaybackEvents();
        assert(events.size() == 1);
        assert(events[0].type == AudioPlaybackEventType::Stopped);
        assert(eventVoice.Play());
        events = eventEngine.DrainPlaybackEvents();
        assert(events.size() == 1);
        assert(events[0].type == AudioPlaybackEventType::Started);
        eventEngine.StopAll();
        (void)eventEngine.DrainPlaybackEvents();
        assert(eventVoice.Release());
        events = eventEngine.DrainPlaybackEvents();
        assert(events.size() == 1 && events[0].type == AudioPlaybackEventType::Released);
        eventEngine.Shutdown();
    }

    // Voice handles serialize concurrent control operations and remain safe when Release races them.
    {
        AudioEngine threadEngine;
        AudioEngineConfig threadConfig{};
        threadConfig.noDevice = true;
        threadConfig.maxBuses = 1;
        threadConfig.timelineBufferFrames = 256;
        assert(threadEngine.Initialize(threadConfig));
        AudioVoice sharedVoice = threadEngine.PlayFile(wavePath);
        assert(sharedVoice);
        const std::uint64_t sharedVoiceId = sharedVoice.GetId();
        assert(sharedVoiceId != 0);
        std::atomic<bool> beginWorkers{false};
        std::atomic<std::uint32_t> workersReady{0};
        std::atomic<std::uint64_t> successfulMutations{0};
        std::vector<std::thread> workers;
        for (std::uint32_t worker = 0; worker < 4; ++worker) {
            workers.emplace_back([&, worker] {
                while (!beginWorkers.load(std::memory_order_acquire)) std::this_thread::yield();
                if (sharedVoice.SetVolume(0.2f + 0.1f * static_cast<float>(worker)))
                    successfulMutations.fetch_add(1, std::memory_order_relaxed);
                workersReady.fetch_add(1, std::memory_order_release);
                for (std::uint32_t iteration = 0; iteration < 5000; ++iteration) {
                    (void)sharedVoice.GetPlaybackState();
                    (void)sharedVoice.GetVolume();
                    (void)sharedVoice.GetPitch();
                    (void)sharedVoice.GetId();
                    if (sharedVoice.SetVolume(0.2f + 0.1f * static_cast<float>(worker)))
                        successfulMutations.fetch_add(1, std::memory_order_relaxed);
                    (void)sharedVoice.SetPitch(0.75f + 0.05f * static_cast<float>(worker));
                    std::uint64_t cursor = 0;
                    (void)sharedVoice.GetCursorInPcmFrames(cursor);
                }
            });
        }
        std::thread releaser([&] {
            while (!beginWorkers.load(std::memory_order_acquire) ||
                workersReady.load(std::memory_order_acquire) != 4) std::this_thread::yield();
            assert(sharedVoice.Release());
        });
        beginWorkers.store(true, std::memory_order_release);
        for (auto& worker : workers) worker.join();
        releaser.join();
        assert(successfulMutations.load(std::memory_order_relaxed) > 0);
        assert(!sharedVoice);
        assert(sharedVoice.GetId() == 0);
        assert(!sharedVoice.SetVolume(1.0f));
        assert(!sharedVoice.Release());
        threadEngine.Shutdown();
    }

    // Voice commands are bounded MPSC submissions and are executed only by the control-thread drain.
    {
        AudioEngine commandEngine;
        AudioEngineConfig commandConfig{};
        commandConfig.noDevice = true;
        commandConfig.maxBuses = 1;
        commandConfig.commandQueueCapacity = 8;
        commandConfig.timelineBufferFrames = 256;
        assert(commandEngine.Initialize(commandConfig));
        AudioVoice commandVoice = commandEngine.PlayFile(wavePath);
        assert(commandVoice);
        const auto commandVoiceId = commandVoice.GetId();
        AudioVoiceCommand volumeCommand{};
        volumeCommand.voiceId = commandVoiceId;
        volumeCommand.type = AudioVoiceCommandType::SetVolume;
        volumeCommand.value = 0.35f;
        AudioVoiceCommand pitchCommand = volumeCommand;
        pitchCommand.type = AudioVoiceCommandType::SetPitch;
        pitchCommand.value = 1.25f;
        AudioVoiceCommand pauseCommand = volumeCommand;
        pauseCommand.type = AudioVoiceCommandType::Pause;
        assert(commandEngine.SubmitVoiceCommand(volumeCommand) == AudioCommandSubmissionResult::Accepted);
        assert(commandEngine.SubmitVoiceCommand(pitchCommand) == AudioCommandSubmissionResult::Accepted);
        assert(commandEngine.SubmitVoiceCommand(pauseCommand) == AudioCommandSubmissionResult::Accepted);
        assert(std::abs(commandVoice.GetVolume() - 1.0f) < 0.001f);
        auto commandStats = commandEngine.GetVoiceCommandQueueStats();
        assert(commandStats.submitted == 3 && commandStats.approximateDepth == 3);
        assert(commandStats.capacity == 8);
        assert(commandEngine.ProcessVoiceCommandQueue(1) == 1);
        assert(std::abs(commandVoice.GetVolume() - 0.35f) < 0.001f);
        assert(commandEngine.GetVoiceCommandQueueStats().approximateDepth == 2);
        assert(commandEngine.ProcessVoiceCommandQueue(8) == 2);
        assert(std::abs(commandVoice.GetPitch() - 1.25f) < 0.001f);
        assert(commandVoice.GetPlaybackState() == AudioPlaybackState::Paused);
        commandStats = commandEngine.GetVoiceCommandQueueStats();
        assert(commandStats.executed == 3 && commandStats.rejected == 0);
        AudioVoiceCommand staleCommand = volumeCommand;
        staleCommand.voiceId = commandVoiceId + 0x100000u;
        assert(commandEngine.SubmitVoiceCommand(staleCommand) == AudioCommandSubmissionResult::Accepted);
        assert(commandEngine.ProcessVoiceCommandQueue() == 1);
        commandStats = commandEngine.GetVoiceCommandQueueStats();
        assert(commandStats.invalidVoice == 1 && commandStats.rejected == 1);
        (void)commandVoice.Release();
        commandEngine.Shutdown();
    }
    {
        AudioEngine fullQueueEngine;
        AudioEngineConfig fullQueueConfig{};
        fullQueueConfig.noDevice = true;
        fullQueueConfig.maxBuses = 1;
        fullQueueConfig.commandQueueCapacity = 2;
        fullQueueConfig.timelineBufferFrames = 256;
        assert(fullQueueEngine.Initialize(fullQueueConfig));
        AudioVoice fullQueueVoice = fullQueueEngine.PlayFile(wavePath);
        assert(fullQueueVoice);
        AudioVoiceCommand queued{};
        queued.voiceId = fullQueueVoice.GetId();
        queued.type = AudioVoiceCommandType::Pause;
        assert(fullQueueEngine.SubmitVoiceCommand(queued) == AudioCommandSubmissionResult::Accepted);
        queued.type = AudioVoiceCommandType::Play;
        assert(fullQueueEngine.SubmitVoiceCommand(queued) == AudioCommandSubmissionResult::Accepted);
        queued.type = AudioVoiceCommandType::SetPitch;
        queued.value = 1.1f;
        assert(fullQueueEngine.SubmitVoiceCommand(queued) == AudioCommandSubmissionResult::QueueFull);
        queued.type = AudioVoiceCommandType::Stop;
        assert(fullQueueEngine.SubmitVoiceCommand(queued) == AudioCommandSubmissionResult::Accepted);
        assert(fullQueueEngine.SubmitVoiceCommand(queued) == AudioCommandSubmissionResult::Accepted);
        assert(fullQueueEngine.SubmitVoiceCommand(queued) == AudioCommandSubmissionResult::QueueFull);
        auto stats = fullQueueEngine.GetVoiceCommandQueueStats();
        assert(stats.queueFull == 2 && stats.criticalSubmitted == 2);
        assert(stats.criticalQueueFull == 1 && stats.criticalDepth == 2);
        assert(stats.criticalCapacity == 2);
        assert(stats.approximateDepth == 4 && stats.capacity == 2);
        assert(fullQueueEngine.ProcessVoiceCommandQueue(4) == 4);
        assert(fullQueueVoice.GetPlaybackState() == AudioPlaybackState::Stopped);
        queued.type = AudioVoiceCommandType::Play;
        assert(fullQueueEngine.SubmitVoiceCommand(queued) == AudioCommandSubmissionResult::Accepted);
        queued.type = AudioVoiceCommandType::Stop;
        assert(fullQueueEngine.SubmitVoiceCommand(queued) == AudioCommandSubmissionResult::Accepted);
        fullQueueEngine.Shutdown();
        stats = fullQueueEngine.GetVoiceCommandQueueStats();
        assert(stats.cancelledOnShutdown == 2 && stats.approximateDepth == 0);
    }

    // Multiple producer threads can submit without taking the engine mutex; one consumer drains.
    {
        AudioEngine mpscEngine;
        AudioEngineConfig mpscConfig{};
        mpscConfig.noDevice = true;
        mpscConfig.maxBuses = 1;
        mpscConfig.commandQueueCapacity = 256;
        mpscConfig.timelineBufferFrames = 256;
        assert(mpscEngine.Initialize(mpscConfig));
        AudioVoice mpscVoice = mpscEngine.PlayFile(wavePath);
        assert(mpscVoice);
        const auto mpscVoiceId = mpscVoice.GetId();
        std::atomic<std::uint32_t> producerFailures{0};
        std::vector<std::thread> producers;
        for (std::uint32_t producer = 0; producer < 4; ++producer) {
            producers.emplace_back([&, producer] {
                for (std::uint32_t i = 0; i < 32; ++i) {
                    AudioVoiceCommand command{};
                    command.voiceId = mpscVoiceId;
                    command.type = AudioVoiceCommandType::SetVolume;
                    command.value = 0.25f + 0.1f * static_cast<float>(producer);
                    auto result = mpscEngine.SubmitVoiceCommand(command);
                    for (std::uint32_t retry = 0; result == AudioCommandSubmissionResult::QueueContended && retry < 32; ++retry)
                        result = mpscEngine.SubmitVoiceCommand(command);
                    if (result != AudioCommandSubmissionResult::Accepted)
                        producerFailures.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (auto& producer : producers) producer.join();
        assert(producerFailures.load(std::memory_order_relaxed) == 0);
        auto stats = mpscEngine.GetVoiceCommandQueueStats();
        assert(stats.submitted == 128 && stats.approximateDepth == 128);
        assert(mpscEngine.ProcessVoiceCommandQueue(64) == 64);
        assert(mpscEngine.GetVoiceCommandQueueStats().approximateDepth == 64);
        assert(mpscEngine.ProcessVoiceCommandQueue(128) == 64);
        stats = mpscEngine.GetVoiceCommandQueueStats();
        assert(stats.executed == 128 && stats.rejected == 0 && stats.approximateDepth == 0);
        (void)mpscVoice.Release();
        mpscEngine.Shutdown();
    }

    // Callback dispatch is control-thread-only, reentrant, exception-isolated and removable.
    {
        AudioEngine callbackEngine;
        AudioEngineConfig callbackConfig{};
        callbackConfig.noDevice = true;
        callbackConfig.maxBuses = 1;
        callbackConfig.timelineBufferFrames = 256;
        assert(callbackEngine.Initialize(callbackConfig));
        AudioPlaybackOptions callbackOptions{};
        callbackOptions.metadata.title = "Callback Framework";
        AudioVoice callbackVoice = callbackEngine.PlayFile(wavePath, callbackOptions);
        assert(callbackVoice);
        std::vector<AudioPlaybackEventType> callbackOrder;
        std::uint32_t secondCallbackCalls = 0;
        AudioPlaybackCallbackHandle secondHandle = 0;
        const auto firstHandle = callbackEngine.RegisterPlaybackCallback(
            [&](const AudioPlaybackEvent& event) {
                callbackOrder.push_back(event.type);
                if (secondHandle != 0) (void)callbackEngine.UnregisterPlaybackCallback(secondHandle);
                (void)callbackEngine.GetPlaybackEventStats();
            });
        secondHandle = callbackEngine.RegisterPlaybackCallback(
            [&](const AudioPlaybackEvent&) { ++secondCallbackCalls; });
        assert(firstHandle != 0 && secondHandle != 0);
        const auto dispatched = callbackEngine.DispatchPlaybackCallbacks(16);
        assert(dispatched == 2);
        assert(callbackOrder.size() == 2);
        assert(secondCallbackCalls == 2); // An already-snapshotted callback may finish this dispatch.
        assert(callbackOrder[0] == AudioPlaybackEventType::Created);
        assert(callbackOrder[1] == AudioPlaybackEventType::Started);
        assert(!callbackEngine.UnregisterPlaybackCallback(secondHandle));
        assert(callbackEngine.UnregisterPlaybackCallback(firstHandle));
        assert(!callbackEngine.UnregisterPlaybackCallback(firstHandle));
        auto callbackStats = callbackEngine.GetVoiceCallbackStats();
        assert(callbackStats.registrations == 2);
        assert(callbackStats.unregistrations == 2);
        assert(callbackStats.eventsDispatched == 2);
        assert(callbackStats.callbackInvocations == 4);
        assert(callbackStats.callbackFailures == 0);
        const auto throwingHandle = callbackEngine.RegisterPlaybackCallback(
            [](const AudioPlaybackEvent&) { throw 1; });
        const auto observingHandle = callbackEngine.RegisterPlaybackCallback(
            [&](const AudioPlaybackEvent& event) { callbackOrder.push_back(event.type); });
        assert(throwingHandle != 0 && observingHandle != 0);
        assert(callbackVoice.Pause());
        assert(callbackEngine.DispatchPlaybackCallbacks(8) == 1);
        callbackStats = callbackEngine.GetVoiceCallbackStats();
        assert(callbackStats.callbackFailures == 1);
        assert(callbackStats.callbackInvocations == 5);
        assert(callbackOrder.back() == AudioPlaybackEventType::Paused);
        assert(callbackEngine.UnregisterPlaybackCallback(throwingHandle));
        assert(callbackEngine.UnregisterPlaybackCallback(observingHandle));
        callbackVoice = {};
        callbackEngine.Shutdown();
    }

    // Per-voice ADSR envelope drives the native voice gain and stops after release.
    {
        AudioEngine envelopeEngine;
        AudioEngineConfig envelopeConfig{};
        envelopeConfig.noDevice = true;
        assert(envelopeEngine.Initialize(envelopeConfig));
        AudioPlaybackOptions envelopeOptions{};
        envelopeOptions.spatialBlend = 0.0f;
        AudioVoice envelopeVoice = envelopeEngine.PlayFile(wavePath, envelopeOptions);
        assert(envelopeVoice);
        AudioVoiceEnvelopeConfig adsr{};
        adsr.attackSeconds = 0.1f;
        adsr.decaySeconds = 0.1f;
        adsr.sustainLevel = 0.4f;
        adsr.releaseSeconds = 0.2f;
        adsr.stopOnReleaseComplete = true;
        assert(envelopeVoice.StartEnvelope(adsr));
        AudioVoiceEnvelopeState envelopeState{};
        assert(envelopeVoice.GetEnvelopeState(envelopeState));
        assert(envelopeState.stage == AudioVoiceEnvelopeStage::Attack);
        assert(envelopeEngine.UpdateVoiceEnvelopes(0.05f).voicesEvaluated == 1);
        assert(envelopeVoice.GetEnvelopeState(envelopeState));
        assert(envelopeState.stage == AudioVoiceEnvelopeStage::Attack);
        assert(std::abs(envelopeState.gain - 0.5f) < 0.01f);
        auto envelopeStats = envelopeEngine.UpdateVoiceEnvelopes(0.1f);
        assert(envelopeStats.stageTransitions >= 1);
        assert(envelopeVoice.GetEnvelopeState(envelopeState));
        assert(envelopeState.stage == AudioVoiceEnvelopeStage::Decay);
        envelopeEngine.UpdateVoiceEnvelopes(0.1f);
        assert(envelopeVoice.GetEnvelopeState(envelopeState));
        assert(envelopeState.stage == AudioVoiceEnvelopeStage::Sustain);
        assert(std::abs(envelopeState.gain - 0.4f) < 0.01f);
        assert(envelopeVoice.ReleaseEnvelope());
        assert(envelopeEngine.UpdateVoiceEnvelopes(0.1f).voicesEvaluated == 1);
        assert(envelopeVoice.GetEnvelopeState(envelopeState));
        assert(envelopeState.stage == AudioVoiceEnvelopeStage::Release);
        envelopeStats = envelopeEngine.UpdateVoiceEnvelopes(0.11f);
        assert(envelopeStats.completedReleases == 1);
        assert(envelopeStats.stoppedVoices == 1);
        assert(envelopeVoice.GetEnvelopeState(envelopeState));
        assert(envelopeState.stage == AudioVoiceEnvelopeStage::Finished);
        assert(!envelopeState.active && envelopeState.gain == 0.0f);
        assert(envelopeVoice.GetPlaybackState() == AudioPlaybackState::Stopped);
        assert(!envelopeVoice.StartEnvelope(AudioVoiceEnvelopeConfig{
            -1.0f, 0.1f, 0.5f, 0.1f, true}));
        envelopeVoice = {};
        envelopeEngine.Shutdown();
    }

    // Playback automation evaluates frame-interpolated bus, source, and live DSP parameters.
    {
        AudioEngine automationEngine;
        AudioEngineConfig automationConfig{};
        automationConfig.noDevice = true;
        automationConfig.maxBuses = 2;
        automationConfig.timelineBufferFrames = 256;
        assert(automationEngine.Initialize(automationConfig));
        AudioPlaybackOptions automationOptions{};
        automationOptions.spatialBlend = 0.0f;
        AudioVoice automatedVoice = automationEngine.PlayFile(wavePath, automationOptions);
        AudioVoice untouchedVoice = automationEngine.PlayFile(wavePath, automationOptions);
        assert(automatedVoice && untouchedVoice);
        assert(automatedVoice.GetId() != untouchedVoice.GetId());
        AudioDspChain::EffectConfig eq{};
        eq.type = AudioDspChain::EffectType::ParametricEq;
        std::size_t eqIndex = 0;
        assert(automationEngine.AddBusDspEffect("Master", eq, eqIndex));
        AudioAutomationTrack busTrack{};
        busTrack.binding = {AudioAutomationTargetKind::Bus, "Master", 0, AudioAutomationParameter::Volume};
        assert(busTrack.lane.Insert(0, 0.25f, 0.0f, 4.0f));
        assert(busTrack.lane.Insert(4800, 0.75f, 0.0f, 4.0f));
        AudioAutomationTrack pitchTrack{};
        pitchTrack.binding = {AudioAutomationTargetKind::AudioSource, wavePath.string(), 0, AudioAutomationParameter::Pitch};
        assert(pitchTrack.lane.Insert(0, 1.0f, 0.05f, 8.0f));
        assert(pitchTrack.lane.Insert(4800, 2.0f, 0.05f, 8.0f));
        AudioAutomationTrack sourceVolumeTrack{};
        sourceVolumeTrack.binding = {AudioAutomationTargetKind::AudioSource, wavePath.string(), 0, AudioAutomationParameter::Volume};
        assert(sourceVolumeTrack.lane.Insert(0, 0.25f, 0.0f, 4.0f));
        assert(sourceVolumeTrack.lane.Insert(4800, 0.5f, 0.0f, 4.0f));
        AudioAutomationTrack voiceVolumeTrack{};
        voiceVolumeTrack.binding = {AudioAutomationTargetKind::AudioVoice, std::to_string(automatedVoice.GetId()), 0, AudioAutomationParameter::Volume};
        assert(voiceVolumeTrack.lane.Insert(0, 1.0f, 0.0f, 4.0f));
        assert(voiceVolumeTrack.lane.Insert(4800, 2.0f, 0.0f, 4.0f));
        AudioAutomationTrack eqTrack{};
        eqTrack.binding = {AudioAutomationTargetKind::DspEffect, "Master", static_cast<std::uint32_t>(eqIndex), AudioAutomationParameter::FrequencyHz};
        assert(eqTrack.lane.Insert(0, 500.0f, 20.0f, 20000.0f));
        assert(eqTrack.lane.Insert(4800, 1500.0f, 20.0f, 20000.0f));
        std::vector<AudioAutomationTrack> tracks;
        tracks.push_back(std::move(busTrack));
        tracks.push_back(std::move(pitchTrack));
        tracks.push_back(std::move(sourceVolumeTrack));
        tracks.push_back(std::move(voiceVolumeTrack));
        tracks.push_back(std::move(eqTrack));
        assert(automationEngine.SetPlaybackAutomationTracks(std::move(tracks)));
        assert(automationEngine.EvaluatePlaybackAutomation(2400));
        assert(std::abs(automationEngine.GetBusVolume("Master") - 0.5f) < 0.001f);
        assert(std::abs(automatedVoice.GetPitch() - 1.5f) < 0.001f);
        assert(std::abs(untouchedVoice.GetPitch() - 1.5f) < 0.001f);
        assert(std::abs(automatedVoice.GetVolume() - 1.5f) < 0.001f);
        assert(std::abs(untouchedVoice.GetVolume() - 0.375f) < 0.001f);
        AudioDspChain::EffectConfig automatedEq{};
        assert(automationEngine.GetBusDspEffectConfig("Master", eqIndex, automatedEq));
        assert(std::abs(automatedEq.frequencyHz - 1000.0f) < 0.01f);
        const auto automationStats = automationEngine.GetPlaybackAutomationStats();
        assert(automationStats.trackCount == 5);
        assert(automationStats.voiceTrackCount == 1);
        assert(automationStats.voiceValuesApplied == 1);
        assert(automationStats.evaluationPasses == 1);
        assert(automationStats.valuesApplied == 7);
        assert(automationStats.failedApplications == 0);
        AudioAutomationTrack invalidEqTrack{};
        invalidEqTrack.binding = {AudioAutomationTargetKind::DspEffect, "Master",
            static_cast<std::uint32_t>(eqIndex), AudioAutomationParameter::Wet};
        assert(invalidEqTrack.lane.Insert(0, 0.5f, 0.0f, 1.0f));
        std::vector<AudioAutomationTrack> invalidTracks;
        invalidTracks.push_back(std::move(invalidEqTrack));
        assert(!automationEngine.SetPlaybackAutomationTracks(std::move(invalidTracks)));
        assert(automationEngine.GetPlaybackAutomationStats().trackCount == 5);
        AudioAutomationTrack staleVoiceTrack{};
        staleVoiceTrack.binding = {AudioAutomationTargetKind::AudioVoice, "18446744073709551615", 0,
            AudioAutomationParameter::Pitch};
        assert(staleVoiceTrack.lane.Insert(0, 1.0f, 0.05f, 8.0f));
        std::vector<AudioAutomationTrack> staleVoiceTracks;
        staleVoiceTracks.push_back(std::move(staleVoiceTrack));
        assert(!automationEngine.SetPlaybackAutomationTracks(std::move(staleVoiceTracks)));
        assert(automationEngine.GetPlaybackAutomationStats().trackCount == 5);
        automatedVoice = {};
        untouchedVoice = {};
        automationEngine.Shutdown();
    }

    // Voice identities are unique across live instances, resolve only while active,
    // and cannot resolve after release even when a copied stale handle remains.
    {
        AudioEngine identityEngine;
        AudioEngineConfig identityConfig{};
        identityConfig.noDevice = true;
        identityConfig.maxBuses = 1;
        identityConfig.timelineBufferFrames = 256;
        assert(identityEngine.Initialize(identityConfig));
        AudioVoice identityA = identityEngine.PlayFile(wavePath);
        AudioVoice identityB = identityEngine.PlayFile(wavePath);
        assert(identityA && identityB);
        const std::uint64_t idA = identityA.GetId();
        const std::uint64_t idB = identityB.GetId();
        assert(idA != 0 && idB != 0 && idA != idB);
        AudioVoice staleCopy = identityA;
        AudioVoice resolved = identityEngine.FindVoiceById(idA);
        assert(resolved && resolved.GetId() == idA);
        assert(!identityEngine.FindVoiceById(0));
        assert(identityA.Release());
        assert(identityA.GetId() == 0);
        assert(!identityEngine.FindVoiceById(idA));
        assert(staleCopy.GetPlaybackState() == AudioPlaybackState::Invalidated);
        AudioVoice identityC = identityEngine.PlayFile(wavePath);
        assert(identityC);
        const std::uint64_t idC = identityC.GetId();
        assert(idC != 0 && idC != idA && idC != idB);
        assert(!identityEngine.FindVoiceById(idA));
        assert(identityEngine.FindVoiceById(idC));
        resolved = {};
        staleCopy = {};
        identityB = {};
        identityC = {};
        identityEngine.Shutdown();
    }

    // Voice ownership is exclusive to the creating engine. A foreign engine
    // cannot adopt, record, or gaplessly chain another engine's voice.
    {
        AudioEngine ownerA;
        AudioEngine ownerB;
        AudioEngineConfig ownerConfig{};
        ownerConfig.noDevice = true;
        ownerConfig.maxBuses = 1;
        ownerConfig.timelineBufferFrames = 256;
        assert(ownerA.Initialize(ownerConfig));
        assert(ownerB.Initialize(ownerConfig));
        assert(ownerA.GetId() != 0 && ownerB.GetId() != 0 && ownerA.GetId() != ownerB.GetId());
        AudioVoice ownedVoice = ownerA.PlayFile(wavePath);
        assert(ownedVoice);
        assert(ownedVoice.GetOwnerEngineId() == ownerA.GetId());
        assert(ownerA.OwnsVoice(ownedVoice));
        assert(!ownerB.OwnsVoice(ownedVoice));
        assert(!ownerB.RecordPlaybackHistory(ownedVoice));
        AudioVoice foreignGapless = ownerB.QueueGaplessNext(ownedVoice, wavePath);
        assert(!foreignGapless);
        const auto statsA = ownerA.GetVoiceOwnershipStats();
        const auto statsB = ownerB.GetVoiceOwnershipStats();
        assert(statsA.ownerEngineId == ownerA.GetId());
        assert(statsA.activeOwnedVoices == 1);
        assert(statsA.acceptedOwnershipChecks >= 1);
        assert(statsB.rejectedForeignOwnership >= 1);
        assert(ownerB.GetVoiceOwnershipStats().activeOwnedVoices == 0);
        ownedVoice = {};
        ownerA.Shutdown();
        ownerB.Shutdown();
    }

    // Playback state snapshots preserve live/paused state and restore by explicit policy.
    {
        const auto statePath = wavePath.parent_path() / "gplatform-playback-state-test.dat";
        std::error_code stateCleanup;
        std::filesystem::remove(statePath, stateCleanup);
        AudioEngine stateEngine;
        AudioEngineConfig stateConfig{};
        stateConfig.noDevice = true;
        stateConfig.maxBuses = 1;
        stateConfig.timelineBufferFrames = 256;
        assert(stateEngine.Initialize(stateConfig));
        AudioPlaybackOptions stateOptions{};
        stateOptions.metadata.title = "Persisted Playing Voice";
        stateOptions.bus = "Master";
        stateOptions.volume = 0.37f;
        stateOptions.pitch = 1.25f;
        stateOptions.looping = true;
        stateOptions.spatialized = true;
        stateOptions.spatialBlend = 0.65f;
        stateOptions.position = {3.0f, 2.0f, -4.0f};
        stateOptions.direction = {0.0f, 0.0f, -1.0f};
        stateOptions.velocity = {1.0f, 0.0f, 0.0f};
        stateOptions.priority = 0.8f;
        stateOptions.concurrencySource = "snapshot-test";
        stateOptions.concurrencyCategory = "ambience";
        stateOptions.concurrencyGroup = "world";
        AudioVoice playingVoice = stateEngine.PlayFile(wavePath, stateOptions);
        assert(playingVoice);
        assert(playingVoice.SetListenerIndex(1));
        AudioVoiceEnvelopeConfig snapshotEnvelope{};
        snapshotEnvelope.attackSeconds = 0.3f;
        snapshotEnvelope.decaySeconds = 0.2f;
        snapshotEnvelope.sustainLevel = 0.55f;
        snapshotEnvelope.releaseSeconds = 0.4f;
        assert(playingVoice.StartEnvelope(snapshotEnvelope));
        assert(stateEngine.UpdateVoiceEnvelopes(0.1f).voicesEvaluated == 1);
        AudioVoice pausedVoice = stateEngine.PlayFile(wavePath);
        assert(pausedVoice);
        std::vector<float> statePcm(600u * 2u);
        std::uint64_t stateRead = 0;
        assert(stateEngine.ReadPcmFrames(statePcm.data(), 600, stateRead));
        assert(stateRead == 600);
        assert(pausedVoice.Pause());
        assert(stateEngine.SavePlaybackState(statePath));
        playingVoice = {};
        pausedVoice = {};
        stateEngine.Shutdown();

        AudioEngine restoreEngine;
        assert(restoreEngine.Initialize(stateConfig));
        auto restored = restoreEngine.RestorePlaybackState(statePath,
            AudioPlaybackRestorePolicy::RestoreAllPaused);
        assert(restored.size() == 2);
        for (const auto& voice : restored) {
            assert(voice);
            assert(voice.GetPlaybackState() == AudioPlaybackState::Paused);
        }
        std::size_t restoredConfiguredIndex = restored[0].GetMetadata().title == "Persisted Playing Voice" ? 0u : 1u;
        assert(restored[restoredConfiguredIndex].GetVolume() == 0.37f);
        assert(std::abs(restored[restoredConfiguredIndex].GetPitch() - 1.25f) < 0.001f);
        assert(restored[restoredConfiguredIndex].GetLooping());
        assert(restored[restoredConfiguredIndex].GetBus() == "Master");
        assert(restored[restoredConfiguredIndex].GetListenerIndex() == 1);
        const auto restoredSpatialStats = restoreEngine.UpdateVoiceSpatialStates();
        assert(restoredSpatialStats.voicesEvaluated >= 1);
        AudioVoiceSpatialState restoredSpatial{};
        assert(restored[restoredConfiguredIndex].GetSpatialState(restoredSpatial));
        assert(std::abs(restoredSpatial.spatialBlend - 0.65f) < 0.001f);
        assert(std::abs(restoredSpatial.position[0] - 3.0f) < 0.001f);
        AudioVoiceEnvelopeState restoredEnvelope{};
        assert(restored[restoredConfiguredIndex].GetEnvelopeState(restoredEnvelope));
        assert(restoredEnvelope.active && restoredEnvelope.stage == AudioVoiceEnvelopeStage::Attack);
        assert(std::abs(restoredEnvelope.gain - 0.1f / 0.3f) < 0.01f);
        assert(restored[0].GetMetadata().title == "Persisted Playing Voice" ||
            restored[1].GetMetadata().title == "Persisted Playing Voice");
        const auto corruptStatePath = statePath.parent_path() / "gplatform-playback-state-corrupt-test.dat";
        {
            std::ifstream sourceState(statePath, std::ios::binary);
            std::ofstream corruptState(corruptStatePath, std::ios::binary | std::ios::trunc);
            assert(sourceState && corruptState);
            corruptState << sourceState.rdbuf();
            corruptState << "UNEXPECTED_TRAILING_DATA";
            assert(corruptState.good());
        }
        assert(restoreEngine.RestorePlaybackState(corruptStatePath,
            AudioPlaybackRestorePolicy::RestoreAllPaused).empty());
        restored.clear();
        restoreEngine.Shutdown();
        std::filesystem::remove(statePath, stateCleanup);
        std::filesystem::remove(corruptStatePath, stateCleanup);
    }

    // Playback history persists real PCM positions and resumes a matching source.
    {
        const auto historyPath = wavePath.parent_path() / "gplatform-playback-history-test.dat";
        std::error_code historyCleanup;
        std::filesystem::remove(historyPath, historyCleanup);
        AudioEngine historyEngine;
        AudioEngineConfig historyConfig{};
        historyConfig.noDevice = true;
        historyConfig.maxBuses = 1;
        historyConfig.timelineBufferFrames = 256;
        assert(historyEngine.Initialize(historyConfig));
        AudioPlaybackOptions historyOptions{};
        historyOptions.metadata.title = "History Resume Track";
        historyOptions.metadata.artist = "GPlatform";
        AudioVoice historyVoice = historyEngine.PlayFile(wavePath, historyOptions);
        assert(historyVoice);
        std::vector<float> historyPcm(1200u * 2u);
        std::uint64_t historyRead = 0;
        assert(historyEngine.ReadPcmFrames(historyPcm.data(), 1200, historyRead));
        assert(historyRead == 1200);
        assert(historyEngine.RecordPlaybackHistory(historyVoice));
        auto historyEntries = historyEngine.GetPlaybackHistory();
        assert(historyEntries.size() == 1);
        assert(historyEntries[0].positionFrames >= 1100);
        assert(historyEntries[0].metadata.title == "History Resume Track");
        assert(historyEngine.SavePlaybackHistory(historyPath));
        assert(historyVoice.Stop());
        historyVoice = {};
        historyEngine.Shutdown();

        AudioEngine resumedEngine;
        assert(resumedEngine.Initialize(historyConfig));
        assert(resumedEngine.LoadPlaybackHistory(historyPath));
        AudioVoice resumedVoice = resumedEngine.ResumeFromHistory(wavePath);
        assert(resumedVoice);
        std::uint64_t resumedCursor = 0;
        assert(resumedVoice.GetCursorInPcmFrames(resumedCursor));
        assert(resumedCursor >= 1100 && resumedCursor < 4800);
        assert(resumedVoice.GetMetadata().title == "History Resume Track");
        assert(resumedVoice.Stop());
        resumedVoice = {};
        resumedEngine.Shutdown();
        std::filesystem::remove(historyPath, historyCleanup);
    }

    // Memory budget admission uses exact engine-owned buffer accounting and
    // bounded per-voice reservations; failed decoder creation releases its charge.
    {
        AudioEngine budgetEngine;
        AudioEngineConfig budgetConfig{};
        budgetConfig.noDevice = true;
        budgetConfig.maxBuses = 1;
        budgetConfig.timelineBufferFrames = 256;
        budgetConfig.memoryBudgetBytes = 1024ull * 1024ull;
        budgetConfig.maxEffectsPerBus = 0;
        budgetConfig.maxPooledVoices = 1;
        budgetConfig.streamVoiceReservationBytes = 1024;
        budgetConfig.decodedVoiceReservationBytes = 512ull * 1024ull;
        assert(budgetEngine.Initialize(budgetConfig));
        auto budget = budgetEngine.GetMemoryBudgetStats();
        assert(budget.budgetBytes == 1024ull * 1024ull);
        assert(budget.timelineBufferBytes == 256u * 2u * sizeof(float));
        assert(budget.dspScratchBytes == 64u);
        assert(budget.dspEffectCapacityBytes == 0);
        assert(budget.dspBusStateBytes > 0);
        assert(budget.voicePoolCapacityBytes > 0);
        assert(budget.voiceRegistryCapacityBytes > 0);
        assert(budget.engineControlStateBytes > 0);
        assert(budget.spatialListenerStateBytes > 0);
        assert(budget.engineOwnedBytes == budget.timelineBufferBytes +
            budget.dspScratchBytes + budget.dspBusStateBytes +
            budget.engineControlStateBytes + budget.voicePoolCapacityBytes +
            budget.voiceRegistryCapacityBytes);
        assert(budget.committedBytes == budget.engineOwnedBytes);
        AudioPlaybackOptions budgetPlayback{};
        budgetPlayback.stream = true;
        AudioVoice budgetVoice = budgetEngine.PlayFile(wavePath, budgetPlayback);
        assert(budgetVoice);
        budget = budgetEngine.GetMemoryBudgetStats();
        assert(budget.currentVoiceReservations == 1);
        assert(budget.streamVoiceReservations == 1);
        assert(budget.decoderReservationBytes == 2048);
        assert(budget.streamingBufferReservationBytes == 2048);
        assert(budget.decodedBufferReservationBytes == 0);
        assert(budget.voiceStateReservationBytes == 0);
        assert(budget.spatialStateReservationBytes == 0);
        assert(budget.voicePoolCapacityBytes > 0);
        assert(budget.reservedVoiceBytes ==
            budget.decoderReservationBytes + budget.voiceStateReservationBytes);
        assert(budget.committedBytes == budget.engineOwnedBytes + budget.reservedVoiceBytes);
        // A second decoded voice cannot fit and is rejected before native allocation.
        assert(!budgetEngine.PlayFile(wavePath));
        budget = budgetEngine.GetMemoryBudgetStats();
        assert(budget.rejectedVoiceRequests == 1);
        assert(budget.committedBytes <= budget.budgetBytes);
        budgetVoice = {};
        budget = budgetEngine.GetMemoryBudgetStats();
        assert(budget.currentVoiceReservations == 0);
        assert(budget.reservedVoiceBytes == 0);
        assert(budget.decoderReservationBytes == 0);
        assert(budget.streamingBufferReservationBytes == 0);
        assert(budget.decodedBufferReservationBytes == 0);
        assert(budget.voiceStateReservationBytes == 0);
        assert(budget.spatialStateReservationBytes == 0);
        assert(budget.committedBytes == budget.engineOwnedBytes);
        budgetEngine.Shutdown();
        budget = budgetEngine.GetMemoryBudgetStats();
        assert(budget.engineOwnedBytes == 0);
        assert(budget.committedBytes == 0);
        assert(budget.currentVoiceReservations == 0);
    }

    // DSP effect slots contain fixed reverb/echo delay lines and limiter history.
    // Admission reserves the configured effect capacity before any bus can publish it.
    {
        AudioEngine dspBudgetEngine;
        AudioEngineConfig dspBudgetConfig{};
        dspBudgetConfig.noDevice = true;
        dspBudgetConfig.maxBuses = 1;
        dspBudgetConfig.maxEffectsPerBus = 2;
        dspBudgetConfig.maxPooledVoices = 1;
        dspBudgetConfig.timelineBufferFrames = 256;
        dspBudgetConfig.memoryBudgetBytes = 4ull * 1024ull * 1024ull;
        assert(dspBudgetEngine.Initialize(dspBudgetConfig));
        const auto dspBudget = dspBudgetEngine.GetMemoryBudgetStats();
        assert(dspBudget.dspBusStateBytes > 0);
        assert(dspBudget.dspEffectCapacityBytes ==
            4u * AudioDspChain::EffectSlotMemoryBytes());
        assert(dspBudget.reverbStateCapacityBytes ==
            4u * AudioDspChain::ReverbStateMemoryBytes());
        assert(dspBudget.voicePoolCapacityBytes > 0);
        assert(dspBudget.voiceRegistryCapacityBytes > 0);
        assert(dspBudget.spatialStateCapacityBytes > 0);
        assert(dspBudget.engineControlStateBytes > 0);
        assert(dspBudget.spatialListenerStateBytes > 0);
        assert(dspBudget.engineOwnedBytes == dspBudget.timelineBufferBytes +
            dspBudget.dspScratchBytes + dspBudget.dspBusStateBytes +
            dspBudget.dspEffectCapacityBytes + dspBudget.engineControlStateBytes +
            dspBudget.voicePoolCapacityBytes + dspBudget.voiceRegistryCapacityBytes);
        assert(dspBudget.committedBytes == dspBudget.engineOwnedBytes);
        dspBudgetEngine.Shutdown();
    }

    // Spatial voice admission explicitly accounts the spatial state embedded
    // in each voice rather than treating it as free alongside decoder buffers.
    {
        AudioEngine spatialBudgetEngine;
        AudioEngineConfig spatialBudgetConfig{};
        spatialBudgetConfig.noDevice = true;
        spatialBudgetConfig.maxBuses = 2;
        spatialBudgetConfig.maxEffectsPerBus = 2;
        spatialBudgetConfig.maxPooledVoices = 1;
        spatialBudgetConfig.timelineBufferFrames = 256;
        spatialBudgetConfig.memoryBudgetBytes = 8ull * 1024ull * 1024ull;
        spatialBudgetConfig.decodedVoiceReservationBytes = 1024;
        assert(spatialBudgetEngine.Initialize(spatialBudgetConfig));
        AudioPlaybackOptions spatialOptions{};
        spatialOptions.spatialized = true;
        AudioVoice spatialVoice = spatialBudgetEngine.PlayFile(wavePath, spatialOptions);
        assert(spatialVoice);
        const auto spatialBudget = spatialBudgetEngine.GetMemoryBudgetStats();
        assert(spatialBudget.spatialStateCapacityBytes == sizeof(AudioVoiceSpatialState));
        assert(spatialBudget.spatialStateReservationBytes == 0);
        assert(spatialBudget.voiceStateReservationBytes == 0);
        assert(spatialBudget.decoderReservationBytes == 2048);
        assert(spatialBudget.decodedBufferReservationBytes == 2048);
        assert(spatialBudget.streamingBufferReservationBytes == 0);
        AudioAcousticTriangle spatialTriangle{};
        spatialTriangle.a = {0.0f, 0.0f, 0.0f};
        spatialTriangle.b = {1.0f, 0.0f, 0.0f};
        spatialTriangle.c = {0.0f, 1.0f, 0.0f};
        assert(spatialBudgetEngine.SetAcousticGeometry({spatialTriangle}));
        AudioAcousticZone spatialZone{};
        spatialZone.name = "AdmissionRoom";
        spatialZone.busName = "AdmissionRoomBus";
        assert(spatialBudgetEngine.SetAcousticZones({spatialZone}));
        const auto sceneBudget = spatialBudgetEngine.GetMemoryBudgetStats();
        assert(sceneBudget.spatialGeometryBytes > 0);
        assert(sceneBudget.spatialZoneStateBytes > 0);
        assert(sceneBudget.spatialSceneStateBytes ==
            sceneBudget.spatialGeometryBytes + sceneBudget.spatialZoneStateBytes);
        assert(sceneBudget.committedBytes == sceneBudget.engineOwnedBytes +
            sceneBudget.reservedVoiceBytes);
        assert(spatialBudgetEngine.SetAcousticZones({}));
        const auto clearedZoneBudget = spatialBudgetEngine.GetMemoryBudgetStats();
        assert(clearedZoneBudget.spatialZoneStateBytes == 0);
        spatialVoice = {};
        const auto releasedSpatialBudget = spatialBudgetEngine.GetMemoryBudgetStats();
        assert(releasedSpatialBudget.spatialStateReservationBytes == 0);
        assert(releasedSpatialBudget.voiceStateReservationBytes == 0);
        spatialBudgetEngine.Shutdown();
    }

    // Performance profiling reports live voice states, callback CPU timing and
    // engine memory-budget accounting from the actual initialized audio graph.
    {
        AudioEngine profilingEngine;
        AudioEngineConfig profilingConfig{};
        profilingConfig.noDevice = true;
        profilingConfig.maxBuses = 1;
        profilingConfig.timelineBufferFrames = 256;
        assert(profilingEngine.Initialize(profilingConfig));
        AudioVoice profilingPlaying = profilingEngine.PlayFile(wavePath);
        AudioVoice profilingPaused = profilingEngine.PlayFile(wavePath);
        assert(profilingPlaying && profilingPaused);
        assert(profilingPaused.Pause());
        std::array<float, 256> profilingPcm{};
        std::uint64_t profilingFrames = 0;
        assert(profilingEngine.ReadPcmFrames(profilingPcm.data(), 128, profilingFrames));
        assert(profilingFrames == 128);
        const auto profile = profilingEngine.GetPlaybackPerformanceProfile();
        assert(profile.initialized);
        assert(profile.activeVoices == 2);
        assert(profile.playingVoices == 1);
        assert(profile.pausedVoices == 1);
        assert(profile.scheduledVoices == 0);
        assert(profile.engineManagedMemoryBytes > 0);
        assert(profile.memoryBudgetBytes == profilingConfig.memoryBudgetBytes);
        assert(profile.nativeSoundResources >= 2);
        assert(profile.callbackCount > 0);
        const auto artifactStats = profilingEngine.GetBusQualityDiagnosticsStats("Master");
        assert(artifactStats.analyzedBlocks > 0);
        assert(artifactStats.analyzedSamples > 0);
        assert(artifactStats.maximumSamplePeak >= 0.0f);
        profilingPlaying = {};
        profilingPaused = {};
        profilingEngine.Shutdown();
        const auto stoppedProfile = profilingEngine.GetPlaybackPerformanceProfile();
        assert(!stoppedProfile.initialized);
        assert(stoppedProfile.activeVoices == 0);
    }

    // Sustained offline stress: repeated ring wraparound, voice/decoder churn,
    // streaming and decoded sources, and bounded resource accounting.
    {
        AudioEngine stressEngine;
        AudioEngineConfig stressConfig{};
        stressConfig.noDevice = true;
        stressConfig.sampleRate = 48000;
        stressConfig.channels = 2;
        stressConfig.maxVoices = 8;
        stressConfig.maxBuses = 1;
        stressConfig.timelineBufferFrames = 512;
        assert(stressEngine.Initialize(stressConfig));

        std::vector<float> stressInput(128u * stressConfig.channels, 0.125f);
        std::vector<float> stressOutput(128u * stressConfig.channels, 0.0f);
        std::uint64_t stressFrames = 0;
        constexpr std::uint32_t ringIterations = 10000;
        for (std::uint32_t iteration = 0; iteration < ringIterations; ++iteration) {
            assert(stressEngine.WriteTimelinePcmFrames(stressInput.data(), 128, stressFrames));
            assert(stressFrames == 128);
            assert(stressEngine.ReadPcmFrames(stressOutput.data(), 128, stressFrames));
            assert(stressFrames == 128);
            for (float sample : stressOutput) assert(std::isfinite(sample));
        }
        const auto ringStats = stressEngine.GetTimelinePcmBufferStats();
        assert(ringStats.framesWritten >= static_cast<std::uint64_t>(ringIterations) * 128);
        assert(ringStats.framesConsumed >= static_cast<std::uint64_t>(ringIterations) * 128);
        assert(ringStats.currentOccupancyFrames == 0);
        assert(ringStats.overflowEvents == 0);

        constexpr std::uint32_t voiceChurnIterations = 512;
        for (std::uint32_t iteration = 0; iteration < voiceChurnIterations; ++iteration) {
            AudioPlaybackOptions stressOptions{};
            stressOptions.stream = (iteration % 2u) == 0u;
            AudioVoice stressVoice = stressEngine.PlayFile(wavePath, stressOptions);
            assert(stressVoice);
            assert(stressEngine.ReadPcmFrames(stressOutput.data(), 128, stressFrames));
            assert(stressFrames == 128);
            assert(stressVoice.Stop());
            stressVoice = {};
            const auto ownership = stressEngine.GetResourceOwnershipStats();
            assert(ownership.activeNativeSounds == 0);
            const auto memory = stressEngine.GetMemoryBudgetStats();
            assert(memory.currentVoiceReservations == 0);
            assert(memory.committedBytes <= memory.budgetBytes);
        }
        const auto beforeShutdown = stressEngine.GetResourceOwnershipStats();
        assert(beforeShutdown.nativeSoundsAcquired == static_cast<std::uint64_t>(voiceChurnIterations) * 2);
        assert(beforeShutdown.nativeSoundsReleased == beforeShutdown.nativeSoundsAcquired);
        assert(beforeShutdown.activeNativeSounds == 0);
        stressEngine.Shutdown();
        const auto afterShutdown = stressEngine.GetMemoryBudgetStats();
        assert(afterShutdown.engineOwnedBytes == 0);
        assert(afterShutdown.committedBytes == 0);
    }

    // Real-time callback stress: CPU contention, UI-like frame preparation/sort work,
    // delayed decoder availability, and a source disappearing between disk reads.
    // All blocking filesystem and decoder work stays on the worker thread; the
    // callback only observes atomics, fills the supplied buffer, and records metrics.
    {
        AudioEngine stressCallbackEngine;
        AudioEngineConfig stressCallbackConfig{};
        stressCallbackConfig.noDevice = true;
        stressCallbackConfig.sampleRate = 48000;
        stressCallbackConfig.channels = 2;
        stressCallbackConfig.maxBuses = 1;
        stressCallbackConfig.maxCallbackFrames = 256;
        assert(stressCallbackEngine.Initialize(stressCallbackConfig));

        CallbackStressContext context;
        assert(stressCallbackEngine.SetTimelinePcmCallback(
            &CallbackStressCallback, &context));

        // Keep a real miniaudio streaming decoder active during the same stress
        // window, independently of the injected external-source delay/failure below.
        const auto decoderPath = std::filesystem::temp_directory_path() /
            "gplatform-audio-callback-stress-stream.wav";
        WriteStreamingTestWave(decoderPath);
        AudioPlaybackOptions decoderOptions{};
        decoderOptions.stream = true;
        decoderOptions.spatialBlend = 0.0f;
        AudioVoice decoderVoice = stressCallbackEngine.PlayFile(decoderPath, decoderOptions);
        assert(decoderVoice);

        const auto faultPath = std::filesystem::temp_directory_path() /
            "gplatform-audio-callback-disk-fault.wav";
        std::error_code faultCleanup;
        std::filesystem::remove(faultPath, faultCleanup);
        {
            std::ofstream source(faultPath, std::ios::binary | std::ios::trunc);
            assert(source);
            std::array<char, 4096> bytes{};
            bytes.fill(static_cast<char>(0x5a));
            source.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            source.flush();
            assert(source);
        }

        std::atomic<bool> running{true};
        std::atomic<bool> begin{false};
        std::atomic<std::uint64_t> cpuWork{0};
        std::atomic<std::uint64_t> uiWork{0};
        std::thread cpuWorkerA([&] {
            while (!begin.load(std::memory_order_acquire)) std::this_thread::yield();
            std::uint64_t value = 0x12345678u;
            while (running.load(std::memory_order_acquire)) {
                value = value * 1664525u + 1013904223u;
                cpuWork.fetch_xor(value, std::memory_order_relaxed);
            }
        });
        std::thread cpuWorkerB([&] {
            while (!begin.load(std::memory_order_acquire)) std::this_thread::yield();
            std::uint64_t value = 0x87654321u;
            while (running.load(std::memory_order_acquire)) {
                value ^= value << 13;
                value ^= value >> 7;
                value ^= value << 17;
                cpuWork.fetch_add(value & 0xffu, std::memory_order_relaxed);
            }
        });
        std::thread uiLoadWorker([&] {
            while (!begin.load(std::memory_order_acquire)) std::this_thread::yield();
            while (running.load(std::memory_order_acquire)) {
                std::array<std::uint32_t, 1024> frameWork{};
                for (std::size_t i = 0; i < frameWork.size(); ++i)
                    frameWork[i] = static_cast<std::uint32_t>(
                        (frameWork.size() - i) * ((i % 31u) + 1u));
                std::sort(frameWork.begin(), frameWork.end());
                uiWork.fetch_add(frameWork.back(), std::memory_order_relaxed);
            }
        });
        std::thread decoderWorker([&] {
            while (!begin.load(std::memory_order_acquire)) std::this_thread::yield();

            // Startup decode latency is intentionally injected off the audio thread.
            std::this_thread::sleep_for(std::chrono::milliseconds{20});
            std::ifstream decoder(faultPath, std::ios::binary);
            std::array<char, 256> decodedBlock{};
            decoder.read(decodedBlock.data(), static_cast<std::streamsize>(decodedBlock.size()));
            if (decoder.gcount() == static_cast<std::streamsize>(decodedBlock.size()))
                context.decoderReady.store(true, std::memory_order_release);
            decoder.close();

            // Model a disk/source failure after playback has begun. The next open
            // must fail, and the callback must continue with deterministic silence.
            std::filesystem::remove(faultPath, faultCleanup);
            std::this_thread::sleep_for(std::chrono::milliseconds{20});
            std::ifstream failedRead(faultPath, std::ios::binary);
            if (!failedRead)
                context.sourceFailed.store(true, std::memory_order_release);
        });

        std::array<float, 256> stressOutput{};
        begin.store(true, std::memory_order_release);
        const auto stressEnd = std::chrono::steady_clock::now() +
            std::chrono::milliseconds{120};
        while (std::chrono::steady_clock::now() < stressEnd) {
            std::uint64_t framesRead = 0;
            assert(stressCallbackEngine.ReadPcmFrames(stressOutput.data(), 128, framesRead));
            assert(framesRead == 128);
        }

        running.store(false, std::memory_order_release);
        cpuWorkerA.join();
        cpuWorkerB.join();
        uiLoadWorker.join();
        decoderWorker.join();
        assert(decoderVoice.Stop());
        decoderVoice = {};
        assert(stressCallbackEngine.SetTimelinePcmCallback(nullptr, nullptr));
        std::filesystem::remove(faultPath, faultCleanup);
        std::filesystem::remove(decoderPath, faultCleanup);

        assert(cpuWork.load(std::memory_order_relaxed) != 0);
        assert(uiWork.load(std::memory_order_relaxed) != 0);
        assert(context.invocations.load(std::memory_order_relaxed) > 0);
        assert(context.renderedFrames.load(std::memory_order_relaxed) >= 128);
        assert(context.delayedSilenceBlocks.load(std::memory_order_relaxed) > 0);
        assert(context.audibleBlocks.load(std::memory_order_relaxed) > 0);
        assert(context.sourceFailed.load(std::memory_order_acquire));
        assert(context.failedSourceSilenceBlocks.load(std::memory_order_relaxed) > 0);
        // A 128-frame block at 48 kHz has a 2.667 ms callback budget.
        assert(context.deadlineMisses.load(std::memory_order_relaxed) == 0);
        assert(context.maxCallbackNanoseconds.load(std::memory_order_relaxed) <
            (128ull * 1000000000ull / 48000ull));
        stressCallbackEngine.Shutdown();
    }

    // Race engine shutdown against every externally admitted control path:
    // native-style PCM callback execution, MPSC command producers/consumer,
    // voice release, and playback callback registration/dispatch.
    {
        AudioEngine raceEngine;
        AudioEngineConfig raceConfig{};
        raceConfig.noDevice = true;
        raceConfig.maxBuses = 2;
        raceConfig.timelineBufferFrames = 256;
        raceConfig.commandQueueCapacity = 64;
        assert(raceEngine.Initialize(raceConfig));
        AudioVoice raceVoice = raceEngine.PlayFile(wavePath);
        assert(raceVoice);

        TimelineRaceContext timelineContext;
        assert(raceEngine.SetTimelinePcmCallback(&TimelineRaceCallback, &timelineContext));

        std::atomic<bool> running{true};
        std::atomic<bool> begin{false};
        std::thread renderer([&] {
            std::array<float, 128> pcm{};
            while (!begin.load(std::memory_order_acquire)) std::this_thread::yield();
            while (running.load(std::memory_order_acquire)) {
                std::uint64_t frames = 0;
                (void)raceEngine.ReadPcmFrames(pcm.data(), 64, frames);
            }
        });

        std::vector<std::thread> producers;
        for (unsigned int producer = 0; producer < 4; ++producer) {
            producers.emplace_back([&, producer] {
                while (!begin.load(std::memory_order_acquire)) std::this_thread::yield();
                std::uint64_t sequence = 0;
                while (running.load(std::memory_order_acquire)) {
                    AudioVoiceCommand command{};
                    command.voiceId = raceVoice.GetId();
                    command.type = AudioVoiceCommandType::SetVolume;
                    command.value = 0.25f + static_cast<float>((sequence++ + producer) % 4) * 0.1f;
                    if (raceEngine.SubmitVoiceCommand(command) ==
                        AudioCommandSubmissionResult::EngineNotInitialized) break;
                }
            });
        }

        std::thread consumer([&] {
            while (!begin.load(std::memory_order_acquire)) std::this_thread::yield();
            while (running.load(std::memory_order_acquire)) {
                if (raceEngine.ProcessVoiceCommandQueue(16) == 0) std::this_thread::yield();
            }
        });

        std::atomic<std::uint64_t> userCallbackInvocations{0};
        std::thread registrar([&] {
            while (!begin.load(std::memory_order_acquire)) std::this_thread::yield();
            while (running.load(std::memory_order_acquire)) {
                const auto handle = raceEngine.RegisterPlaybackCallback(
                    [&](const AudioPlaybackEvent&) {
                        userCallbackInvocations.fetch_add(1, std::memory_order_relaxed);
                    });
                if (handle != 0) (void)raceEngine.UnregisterPlaybackCallback(handle);
            }
        });

        std::thread dispatcher([&] {
            while (!begin.load(std::memory_order_acquire)) std::this_thread::yield();
            while (running.load(std::memory_order_acquire)) {
                if (raceEngine.DispatchPlaybackCallbacks(16) == 0) std::this_thread::yield();
            }
        });

        AudioVoice releaseCopy = raceVoice;
        std::thread releaser([voice = std::move(releaseCopy), &begin]() mutable {
            while (!begin.load(std::memory_order_acquire)) std::this_thread::yield();
            std::this_thread::sleep_for(std::chrono::milliseconds{5});
            (void)voice.Release();
        });

        begin.store(true, std::memory_order_release);
        std::this_thread::sleep_for(std::chrono::milliseconds{20});
        raceEngine.Shutdown();
        running.store(false, std::memory_order_release);

        renderer.join();
        for (auto& producer : producers) producer.join();
        consumer.join();
        registrar.join();
        dispatcher.join();
        releaser.join();

        assert(!raceEngine.IsInitialized());
        assert(raceEngine.GetMemoryBudgetStats().engineOwnedBytes == 0);
        // The timeline callback is detached before its context leaves scope.
        assert(timelineContext.callbackInvocations.load(std::memory_order_relaxed) > 0);
    }


    // Deterministic capacity-edge matrix: every runtime-configured bounded
    // resource is driven to its exact limit, one request beyond it, then
    // exercised again after release to prove that rejection is recoverable.
    {
        AudioEngine capacityEngine;
        AudioEngineConfig capacityConfig{};
        capacityConfig.noDevice = true;
        capacityConfig.maxBuses = 2;                 // Master + one user bus.
        capacityConfig.maxVoices = 2;
        capacityConfig.commandQueueCapacity = 4;
        capacityConfig.maxCommandsPerCallback = 1;
        capacityConfig.maxCallbackFrames = 64;
        capacityConfig.maxEffectsPerBus = 1;
        capacityConfig.maxListeners = 1;
        capacityConfig.maxPooledVoices = 2;
        capacityConfig.maxQueuedVoiceRequests = 2;
        capacityConfig.timelineBufferFrames = 64;
        capacityConfig.memoryBudgetBytes = 32ull * 1024ull * 1024ull;
        capacityConfig.streamVoiceReservationBytes = 64ull * 1024ull;
        capacityConfig.decodedVoiceReservationBytes = 128ull * 1024ull;
        assert(capacityEngine.Initialize(capacityConfig));

        // Bus slots include Master: exactly one additional bus fits.
        assert(capacityEngine.CreateBus(AudioBusConfig{"CapacityBus", "Master", 1.0f}) != 0);
        assert(capacityEngine.CreateBus(AudioBusConfig{"OverCapacityBus", "Master", 1.0f}) == 0);
        assert(capacityEngine.GetBusNames().size() == capacityConfig.maxBuses);

        // Listener indices are bounded by the configured listener count.
        assert(capacityEngine.GetListenerCount() == capacityConfig.maxListeners);
        assert(capacityEngine.SetListener(0, {0.0f, 0.0f, 0.0f},
            {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}));
        assert(!capacityEngine.SetListener(1, {0.0f, 0.0f, 0.0f},
            {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}));

        // DSP slots accept exactly the configured count and reject the next one.
        AudioDspChain::EffectConfig capacityEffect{};
        capacityEffect.type = AudioDspChain::EffectType::Reverb;
        std::size_t capacityEffectIndex = 0;
        assert(capacityEngine.AddBusDspEffect("Master", capacityEffect, capacityEffectIndex));
        assert(capacityEffectIndex == 0);
        assert(!capacityEngine.AddBusDspEffect("Master", capacityEffect, capacityEffectIndex));
        assert(capacityEngine.GetBusDspEffectCount("Master") == capacityConfig.maxEffectsPerBus);

        // The priority request queue is deterministic and bounded independently
        // from active voices. The third request is rejected without displacing either.
        const auto queuedA = capacityEngine.QueueVoicePlayback(wavePath);
        const auto queuedB = capacityEngine.QueueVoicePlayback(wavePath);
        const auto queuedOverflow = capacityEngine.QueueVoicePlayback(wavePath);
        assert(queuedA != 0 && queuedB != 0 && queuedOverflow == 0);
        auto schedulerStats = capacityEngine.GetVoicePrioritySchedulerStats();
        assert(schedulerStats.requestsQueued == 2);
        assert(schedulerStats.pendingRequests == capacityConfig.maxQueuedVoiceRequests);
        assert(schedulerStats.peakQueued == capacityConfig.maxQueuedVoiceRequests);
        assert(schedulerStats.queueFullRejections == 1);
        assert(capacityEngine.CancelVoicePlaybackRequest(queuedA));
        assert(capacityEngine.CancelVoicePlaybackRequest(queuedB));
        schedulerStats = capacityEngine.GetVoicePrioritySchedulerStats();
        assert(schedulerStats.pendingRequests == 0);

        // Voice admission reaches maxVoices exactly. An equal-priority third
        // request cannot steal either existing voice and must be rejected.
        AudioVoice capacityVoiceA = capacityEngine.PlayFile(wavePath);
        AudioVoice capacityVoiceB = capacityEngine.PlayFile(wavePath);
        assert(capacityVoiceA && capacityVoiceB);
        assert(!capacityEngine.PlayFile(wavePath));
        auto allocationAtLimit = capacityEngine.GetVoiceAllocationStats();
        assert(allocationAtLimit.activeVoiceSlots == capacityConfig.maxVoices);
        assert(allocationAtLimit.maxVoiceSlots == capacityConfig.maxVoices);
        assert(allocationAtLimit.voiceLimitRejections == 1);

        // The bus command queue accepts its exact capacity and reports the
        // first over-capacity submission. One command per callback forces
        // deterministic deferral while the offline mixer is advanced.
        const auto masterCommand = capacityEngine.GetBusCommandHandle("Master");
        assert(masterCommand);
        for (std::uint32_t i = 0; i < capacityConfig.commandQueueCapacity; ++i) {
            const float gain = 0.5f + 0.05f * static_cast<float>(i);
            assert(capacityEngine.SubmitBusDspGainCommand(masterCommand, gain) ==
                AudioCommandSubmissionResult::Accepted);
        }
        assert(capacityEngine.SubmitBusDspGainCommand(masterCommand, 0.9f) ==
            AudioCommandSubmissionResult::QueueFull);
        auto busCommandStats = capacityEngine.GetCommandQueueStats();
        assert(busCommandStats.capacity == capacityConfig.commandQueueCapacity);
        assert(busCommandStats.approximateDepth == capacityConfig.commandQueueCapacity);
        assert(busCommandStats.queueFull == 1);
        std::array<float, 128> capacityPcm{};
        std::uint64_t capacityFramesRead = 0;
        assert(capacityEngine.ReadPcmFrames(capacityPcm.data(), 64, capacityFramesRead));
        assert(capacityFramesRead == 64);
        busCommandStats = capacityEngine.GetCommandQueueStats();
        assert(busCommandStats.executed <= capacityConfig.maxCommandsPerCallback);
        assert(busCommandStats.deferredCallbacks > 0);

        // The timeline ring accepts its exact frame capacity. The next write
        // reports a one-frame partial write and records exactly one overflow frame.
        std::array<float, 130> timelineInput{};
        std::uint64_t timelineWritten = 0;
        assert(!capacityEngine.WriteTimelinePcmFrames(timelineInput.data(), 65, timelineWritten));
        assert(timelineWritten == capacityConfig.timelineBufferFrames);
        const auto timelineAtLimit = capacityEngine.GetTimelinePcmBufferStats();
        assert(timelineAtLimit.capacityFrames == capacityConfig.timelineBufferFrames);
        assert(timelineAtLimit.currentOccupancyFrames == capacityConfig.timelineBufferFrames);
        assert(timelineAtLimit.overflowEvents == 1 && timelineAtLimit.overflowFrames == 1);
        assert(capacityEngine.ClearTimelinePcmBuffer());

        // Releasing active voices restores admission; repeated churn cannot
        // grow the retained state pool beyond maxPooledVoices.
        assert(capacityVoiceA.Release());
        assert(capacityVoiceB.Release());
        capacityVoiceA = {};
        capacityVoiceB = {};
        for (std::uint32_t i = 0; i < 8; ++i) {
            AudioVoice churnVoice = capacityEngine.PlayFile(wavePath);
            assert(churnVoice);
            assert(churnVoice.Release());
            churnVoice = {};
            const auto pool = capacityEngine.GetVoicePoolStats();
            assert(pool.pooledSlots <= capacityConfig.maxPooledVoices);
            assert(pool.peakPooledSlots <= capacityConfig.maxPooledVoices);
            const auto memory = capacityEngine.GetMemoryBudgetStats();
            assert(memory.committedBytes <= memory.budgetBytes);
        }
        const auto fullPool = capacityEngine.GetVoicePoolStats();
        assert(fullPool.pooledSlots == capacityConfig.maxPooledVoices);
        assert(fullPool.peakPooledSlots == capacityConfig.maxPooledVoices);
        capacityEngine.Shutdown();
        assert(capacityEngine.GetMemoryBudgetStats().committedBytes == 0);
    }

    // Exact memory-budget boundary derived from the engine's own accounting:
    // one complete voice reservation fits exactly; the next is rejected
    // before decoder allocation, and releasing the first restores the budget.
    {
        AudioEngine probeEngine;
        AudioEngineConfig probeConfig{};
        probeConfig.noDevice = true;
        probeConfig.maxBuses = 1;
        probeConfig.maxEffectsPerBus = 0;
        probeConfig.maxVoices = 4;
        probeConfig.timelineBufferFrames = 64;
        probeConfig.memoryBudgetBytes = 64ull * 1024ull * 1024ull;
        probeConfig.decodedVoiceReservationBytes = 256ull * 1024ull;
        assert(probeEngine.Initialize(probeConfig));
        AudioVoice probeVoice = probeEngine.PlayFile(wavePath);
        assert(probeVoice);
        const auto probeBudget = probeEngine.GetMemoryBudgetStats();
        const std::uint64_t exactOneVoiceBudget = probeBudget.committedBytes;
        assert(exactOneVoiceBudget > probeBudget.engineOwnedBytes);
        assert(probeVoice.Release());
        probeVoice = {};
        probeEngine.Shutdown();

        AudioEngine exactBudgetEngine;
        probeConfig.memoryBudgetBytes = exactOneVoiceBudget;
        assert(exactBudgetEngine.Initialize(probeConfig));
        AudioVoice exactFitVoice = exactBudgetEngine.PlayFile(wavePath);
        assert(exactFitVoice);
        auto exactFitStats = exactBudgetEngine.GetMemoryBudgetStats();
        assert(exactFitStats.committedBytes == exactOneVoiceBudget);
        assert(exactFitStats.withinBudget);
        assert(!exactBudgetEngine.PlayFile(wavePath));
        exactFitStats = exactBudgetEngine.GetMemoryBudgetStats();
        assert(exactFitStats.rejectedVoiceRequests == 1);
        assert(exactFitStats.committedBytes == exactOneVoiceBudget);
        assert(exactFitStats.committedBytes <= exactFitStats.budgetBytes);
        assert(exactFitVoice.Release());
        exactFitVoice = {};
        exactFitStats = exactBudgetEngine.GetMemoryBudgetStats();
        assert(exactFitStats.committedBytes == exactFitStats.engineOwnedBytes);
        assert(exactBudgetEngine.PlayFile(wavePath));
        exactBudgetEngine.Shutdown();
        assert(exactBudgetEngine.GetMemoryBudgetStats().committedBytes == 0);
    }

    std::error_code ignored;
    std::filesystem::remove(wavePath, ignored);

    std::array<float, 256> output{};
    std::uint64_t framesRead = 0;
    assert(engine.ReadPcmFrames(output.data(), 128, framesRead));
    assert(framesRead <= 128);

    engine.Shutdown();
    assert(!engine.IsInitialized());
    return 0;
}
