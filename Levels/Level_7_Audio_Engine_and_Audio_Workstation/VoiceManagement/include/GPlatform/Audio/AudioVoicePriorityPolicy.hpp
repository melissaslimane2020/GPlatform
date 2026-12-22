#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace GPlatform::Audio::Detail {

// Lower-ranked voices are preferred victims. The final identity comparison makes
// selection independent of weak-pointer/container iteration order.
struct AudioVoiceStealCandidate {
    float priority = 0.0f;
    float audibility = 0.0f;
    std::uint64_t startEngineFrame = 0;
    std::uint64_t voiceIdentity = 0;
};

[[nodiscard]] inline bool IsBetterVoiceStealVictim(
    const AudioVoiceStealCandidate& candidate,
    const AudioVoiceStealCandidate& current) noexcept {
    if (candidate.priority != current.priority)
        return candidate.priority < current.priority;
    if (candidate.audibility != current.audibility)
        return candidate.audibility < current.audibility;
    if (candidate.startEngineFrame != current.startEngineFrame)
        return candidate.startEngineFrame < current.startEngineFrame;
    return candidate.voiceIdentity < current.voiceIdentity;
}

// A replacement must be strictly more important than the selected victim.
// Equal-priority requests never evict an existing voice.
[[nodiscard]] inline bool CanStealForIncomingPriority(
    float incomingPriority, float victimPriority) noexcept {
    return std::isfinite(incomingPriority) && std::isfinite(victimPriority) &&
        incomingPriority > victimPriority;
}

// Estimate linear pre-master audibility from the gains that directly affect a
// voice before its routed bus chain. The caller supplies the already-resolved
// distance/spatial blend and bus-path gains. Invalid factors fail closed to zero.
[[nodiscard]] inline float CalculateVoiceAudibility(
    float voiceGain,
    float groupGain,
    float envelopeGain,
    float occlusionGain,
    float spatialGain,
    float busPathGain,
    bool groupMuted) noexcept {
    if (groupMuted) return 0.0f;
    const float factors[] = {
        voiceGain, groupGain, envelopeGain, occlusionGain, spatialGain, busPathGain
    };
    for (const float factor : factors) {
        if (!std::isfinite(factor) || factor < 0.0f) return 0.0f;
    }
    float result = 1.0f;
    for (const float factor : factors) result *= factor;
    if (!std::isfinite(result)) return 4.0f;
    return std::clamp(result, 0.0f, 4.0f);
}

} // namespace GPlatform::Audio::Detail
