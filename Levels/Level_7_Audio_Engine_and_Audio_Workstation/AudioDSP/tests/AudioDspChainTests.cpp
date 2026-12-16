#include "GPlatform/AudioDSP/AudioDspChain.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>

using GPlatform::Audio::AudioDspChain;

int main() {
    AudioDspChain chain(48000, 2);
    assert(chain.IsValid());

    const std::array<AudioDspChain::EffectType, 15> effects{{
        AudioDspChain::EffectType::ParametricEq,
        AudioDspChain::EffectType::LowPass,
        AudioDspChain::EffectType::HighPass,
        AudioDspChain::EffectType::LowShelf,
        AudioDspChain::EffectType::HighShelf,
        AudioDspChain::EffectType::Compressor,
        AudioDspChain::EffectType::Limiter,
        AudioDspChain::EffectType::Reverb,
        AudioDspChain::EffectType::RoomReverb,
        AudioDspChain::EffectType::Delay,
        AudioDspChain::EffectType::Saturation,
        AudioDspChain::EffectType::GainRamp,
        AudioDspChain::EffectType::StereoPan,
        AudioDspChain::EffectType::Tremolo,
        AudioDspChain::EffectType::BitCrusher
    }};

    for (const auto type : effects) {
        AudioDspChain local(48000, 2);
        AudioDspChain::EffectConfig config{};
        config.type = type;
        std::size_t index = 0;
        assert(local.AddEffect(config, index));
        assert(index == 0 && local.EffectCount() == 1);
        std::array<float, 512> pcm{};
        pcm.fill(0.1f);
        local.Process(pcm.data(), pcm.size() / 2);
        for (float sample : pcm) assert(std::isfinite(sample));
        assert(local.SetEnabled(0, false));
        assert(local.SetEnabled(0, true));
        assert(local.RemoveEffect(0));
        assert(local.EffectCount() == 0);
    }

    AudioDspChain ordered(48000, 2);
    AudioDspChain::EffectConfig eq{};
    eq.type = AudioDspChain::EffectType::ParametricEq;
    std::size_t first = 0, second = 0;
    assert(ordered.AddEffect(eq, first));
    AudioDspChain::EffectConfig delay{};
    delay.type = AudioDspChain::EffectType::Delay;
    assert(ordered.AddEffect(delay, second));
    assert(ordered.MoveEffect(1, 0));
    AudioDspChain::EffectConfig moved{};
    assert(ordered.GetEffectConfig(0, moved));
    assert(moved.type == AudioDspChain::EffectType::Delay);

    AudioDspChain::EffectConfig invalid{};
    invalid.type = AudioDspChain::EffectType::Compressor;
    invalid.ratio = 0.0f;
    assert(!ordered.AddEffect(invalid, first));
    return 0;
}
