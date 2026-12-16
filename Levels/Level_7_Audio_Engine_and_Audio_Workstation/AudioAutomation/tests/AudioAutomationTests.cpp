#include <GPlatform/Audio/AudioAutomation.hpp>

#include <array>
#include <cassert>
#include <cmath>
#include <limits>

using namespace GPlatform::Audio;

int main()
{
    AudioAutomationLane lane;
    assert(lane.Empty());
    assert(lane.Evaluate(50, 0.25f) == 0.25f);

    assert(lane.Insert(100, 1.0f));
    assert(lane.Insert(0, 0.0f));
    assert(lane.Insert(200, 2.0f));
    assert(lane.Size() == 3);
    assert(lane.Keys()[0].frame == 0);
    assert(lane.Keys()[1].frame == 100);
    assert(lane.Keys()[2].frame == 200);
    assert(std::abs(lane.Evaluate(50) - 0.5f) < 0.0001f);
    assert(std::abs(lane.Evaluate(150) - 1.5f) < 0.0001f);
    assert(lane.Evaluate(0) == 0.0f);
    assert(lane.Evaluate(300) == 2.0f);

    // Inserting an existing frame replaces its value without creating a duplicate.
    assert(lane.Insert(100, 1.5f));
    assert(lane.Size() == 3);
    assert(std::abs(lane.Evaluate(100) - 1.5f) < 0.0001f);

    assert(!lane.Insert(125, std::numeric_limits<float>::quiet_NaN()));
    assert(!lane.Insert(125, std::numeric_limits<float>::infinity()));
    assert(!lane.Insert(125, -0.1f));
    assert(!lane.Insert(125, 4.1f));
    assert(!lane.Insert(125, 1.0f, 2.0f, 1.0f));
    assert(lane.Size() == 3);

    assert(lane.Erase(100));
    assert(!lane.Erase(100));
    assert(lane.Size() == 2);

    const std::array<AudioAutomationKey, 3> validKeys{{
        {10, 0.0f}, {20, 0.5f}, {40, 1.0f}
    }};
    assert(lane.Assign(validKeys));
    assert(lane.Size() == validKeys.size());
    assert(std::abs(lane.Evaluate(30) - 0.75f) < 0.0001f);

    // Failed assignment is transactional: the previous valid lane remains intact.
    const std::array<AudioAutomationKey, 2> invalidKeys{{
        {10, 0.25f}, {10, 0.75f}
    }};
    assert(!lane.Assign(invalidKeys));
    assert(lane.Size() == validKeys.size());
    assert(std::abs(lane.Evaluate(30) - 0.75f) < 0.0001f);

    AudioAutomationBinding bus;
    bus.targetId = "master";
    assert(bus.IsValid());
    bus.parameter = AudioAutomationParameter::Pitch;
    assert(!bus.IsValid());

    AudioAutomationBinding source;
    source.targetKind = AudioAutomationTargetKind::AudioSource;
    source.targetId = "voice-01";
    source.parameter = AudioAutomationParameter::Pitch;
    assert(source.IsValid());

    AudioAutomationBinding effect;
    effect.targetKind = AudioAutomationTargetKind::DspEffect;
    effect.targetId = "compressor";
    effect.parameter = AudioAutomationParameter::ThresholdDb;
    assert(effect.IsValid());
    effect.parameter = AudioAutomationParameter::Volume;
    assert(!effect.IsValid());

    AudioAutomationTrack track;
    track.binding = source;
    assert(!track.IsValid());
    assert(track.lane.Insert(0, 1.0f));
    assert(track.IsValid());

    lane.Clear();
    assert(lane.Empty());
    assert(lane.Evaluate(100, 0.75f) == 0.75f);
    return 0;
}
