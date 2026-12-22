#include "GPlatform/Audio/AudioPlaybackC.h"

#include <cassert>

int main() {
    GpAudioEngineConfig config{};
    gp_audio_engine_config_init(&config);

    assert(config.sample_rate == 48000);
    assert(config.channels == 2);
    assert(config.max_voices == 256);
    assert(config.max_buses == 64);
    assert(config.timeline_buffer_frames == 16384);
    assert(config.memory_budget_bytes == 512ull * 1024ull * 1024ull);

    GpAudioPlayOptions options{};
    gp_audio_play_options_init(&options);

    assert(options.stealable == 1);
    assert(options.virtualizable == 1);
    assert(options.volume == 1.0f);
    assert(options.pitch == 1.0f);
    assert(options.bus != nullptr);

    return 0;
}
