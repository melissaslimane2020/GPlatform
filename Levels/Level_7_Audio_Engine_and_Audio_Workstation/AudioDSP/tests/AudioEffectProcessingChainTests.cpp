#include "GPlatform/AudioDSP/AudioEffectProcessingChain.hpp"
#include "GPlatform/AudioDSP/AudioDspChain.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>

using GPlatform::Audio::AudioEffectProcessingChain;
using GPlatform::Audio::AudioDspChain;

namespace {
bool Square(void*, float* channels, std::size_t count) noexcept {
    for (std::size_t i = 0; i < count; ++i) channels[i] *= channels[i];
    return true;
}
bool Double(void*, float* channels, std::size_t count) noexcept {
    for (std::size_t i = 0; i < count; ++i) channels[i] *= 2.0f;
    return true;
}
bool DelayOneFrame(void* state, float* channels, std::size_t count) noexcept {
    auto* previous = static_cast<std::array<float, AudioEffectProcessingChain::MaxChannels>*>(state);
    for (std::size_t i = 0; i < count; ++i) {
        const float current = channels[i];
        channels[i] = (*previous)[i];
        (*previous)[i] = current;
    }
    return true;
}
}

int main() {
    // Position around the fader is observable for nonlinear processors.
    AudioEffectProcessingChain pre(1);
    AudioEffectProcessingChain::EffectConfig effect;
    effect.process = Square;
    effect.position = AudioEffectProcessingChain::Position::PreFader;
    effect.dryGain = 0.0f;
    std::size_t index = 0;
    assert(pre.AddEffect(effect, index));
    float preSample = 0.5f;
    assert(pre.ProcessFrame(&preSample, 0.5f));
    assert(std::abs(preSample - 0.125f) < 1.0e-6f);

    AudioEffectProcessingChain post(1);
    effect.position = AudioEffectProcessingChain::Position::PostFader;
    assert(post.AddEffect(effect, index));
    float postSample = 0.5f;
    assert(post.ProcessFrame(&postSample, 0.5f));
    assert(std::abs(postSample - 0.0625f) < 1.0e-6f);

    // Per-effect dry/wet mixing and bypass retain the signal without deleting
    // the processor or changing its position in the ordered chain.
    AudioEffectProcessingChain mix(1);
    effect.position = AudioEffectProcessingChain::Position::PostFader;
    effect.dryGain = 0.25f;
    effect.wetGain = 0.5f;
    assert(mix.AddEffect(effect, index));
    float mixed = 0.5f;
    assert(mix.ProcessFrame(&mixed));
    assert(std::abs(mixed - 0.25f) < 1.0e-6f);
    assert(mix.SetBypassed(0, true));
    float bypassed = 0.5f;
    assert(mix.ProcessFrame(&bypassed));
    assert(std::abs(bypassed - 0.5f) < 1.0e-6f);

    // Explicit reordering changes serial DSP execution deterministically.
    AudioEffectProcessingChain ordered(1);
    effect.dryGain = 0.0f;
    effect.wetGain = 1.0f;
    effect.process = Square;
    assert(ordered.AddEffect(effect, index));
    effect.process = Double;
    assert(ordered.AddEffect(effect, index));
    float forward = 0.5f;
    assert(ordered.ProcessFrame(&forward));
    assert(std::abs(forward - 0.5f) < 1.0e-6f);
    assert(ordered.MoveEffect(1, 0));
    // Reset the chain to clear state after the move.
    assert(ordered.SetEffect(0, effect));
    float reversed = 0.5f;
    assert(ordered.ProcessFrame(&reversed));
    assert(std::abs(reversed - 1.0f) < 1.0e-6f);

    // Matrix mapping supports stereo-to-mono processing and mono-to-stereo return.
    AudioEffectProcessingChain mapped(2);
    AudioEffectProcessingChain::EffectConfig mono;
    mono.process = Double;
    mono.processingChannels = 1;
    mono.dryGain = 0.0f;
    mono.wetGain = 1.0f;
    mono.inputMatrix.fill(0.0f);
    mono.outputMatrix.fill(0.0f);
    mono.inputMatrix[0] = 0.5f;
    mono.inputMatrix[1] = 0.5f;
    mono.outputMatrix[0] = 1.0f;
    mono.outputMatrix[AudioEffectProcessingChain::MaxChannels] = 1.0f;
    assert(mapped.AddEffect(mono, index));
    std::array<float, 2> stereo{0.2f, 0.4f};
    assert(mapped.ProcessFrame(stereo.data()));
    assert(std::abs(stereo[0] - 0.6f) < 1.0e-6f);
    assert(std::abs(stereo[1] - 0.6f) < 1.0e-6f);

    // Dry path receives the declared plugin latency so wet and dry remain phase-aligned.
    AudioEffectProcessingChain latency(1);
    std::array<float, AudioEffectProcessingChain::MaxChannels> delayState{};
    AudioEffectProcessingChain::EffectConfig delayed;
    delayed.process = DelayOneFrame;
    delayed.userData = &delayState;
    delayed.latencyFrames = 1;
    delayed.dryGain = 1.0f;
    delayed.wetGain = 1.0f;
    assert(latency.AddEffect(delayed, index));
    std::array<float, 3> impulse{1.0f, 0.0f, 0.0f};
    assert(latency.ProcessBlock(impulse.data(), impulse.size()));
    assert(std::abs(impulse[0]) < 1.0e-6f);
    assert(std::abs(impulse[1] - 2.0f) < 1.0e-6f);
    assert(std::abs(impulse[2]) < 1.0e-6f);
    assert(latency.TotalLatencyFrames() == 1);
    assert(latency.RemoveEffect(0));
    assert(latency.EffectCount() == 0);
    assert(latency.TotalLatencyFrames() == 0);
    assert(!latency.RemoveEffect(0));

    // The rack adapter invokes the repository's actual AudioDspChain effect
    // implementation and rejects mismatched channel contracts safely.
    AudioDspChain builtInDsp(48000, 1);
    AudioDspChain::EffectConfig eq;
    eq.type = AudioDspChain::EffectType::ParametricEq;
    std::size_t dspIndex = 0;
    assert(builtInDsp.AddEffect(eq, dspIndex));
    AudioEffectProcessingChain integrated(1);
    AudioEffectProcessingChain::EffectConfig builtIn;
    builtIn.process = GPlatform::Audio::ProcessAudioDspChainAdapter;
    builtIn.userData = &builtInDsp;
    builtIn.dryGain = 0.0f;
    builtIn.wetGain = 1.0f;
    assert(integrated.AddEffect(builtIn, index));
    float integratedSample = 0.25f;
    assert(integrated.ProcessFrame(&integratedSample));
    assert(std::abs(integratedSample - 0.25f) < 1.0e-5f);

    AudioDspChain wetOnlyDsp(48000, 1);
    AudioDspChain::EffectConfig reverb;
    reverb.type = AudioDspChain::EffectType::Reverb;
    assert(wetOnlyDsp.AddEffect(reverb, dspIndex));
    assert(GPlatform::Audio::PrepareAudioDspChainForRackMix(wetOnlyDsp));
    AudioDspChain::EffectConfig preparedReverb;
    assert(wetOnlyDsp.GetEffectConfig(0, preparedReverb));
    assert(preparedReverb.dry == 0.0f && preparedReverb.wet == 1.0f);

    AudioDspChain mismatchedDsp(48000, 1);
    AudioEffectProcessingChain mismatchedRack(2);
    builtIn.userData = &mismatchedDsp;
    builtIn.processingChannels = 2;
    assert(mismatchedRack.AddEffect(builtIn, index));
    std::array<float, 2> mismatchInput{0.3f, 0.4f};
    assert(mismatchedRack.ProcessFrame(mismatchInput.data()));
    assert(std::abs(mismatchInput[0] - 0.3f) < 1.0e-6f);
    assert(std::abs(mismatchInput[1] - 0.4f) < 1.0e-6f);
    assert(mismatchedRack.GetProcessingStats().failedEffectFrames == 1);

    AudioEffectProcessingChain::EffectConfig invalid;
    invalid.process = nullptr;
    assert(!latency.AddEffect(invalid, index));
    assert(!latency.SetBypassed(9, true));
    return 0;
}
