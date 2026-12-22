#include <Engine/Memory/IAllocator.hpp>
#include <GPlatform/Audio/AudioCapture.hpp>
#include <GPlatform/Audio/AudioCommandQueue.hpp>
#include <GPlatform/Audio/AudioDeviceRecovery.hpp>
#include <GPlatform/Audio/AudioEngine.hpp>
#include <GPlatform/Audio/AudioHeapInstrumentation.hpp>
#include <GPlatform/Audio/AudioMixingGraph.hpp>
#include <GPlatform/Audio/AudioPlaybackC.h>
#include <GPlatform/Audio/AudioPlaybackQueue.hpp>
#include <GPlatform/Audio/AudioQualityDiagnostics.hpp>
#include <GPlatform/Audio/AudioUndoRedo.hpp>
#include <GPlatform/Audio/AudioWaveform.hpp>
#include <GPlatform/Audio/AudioWaveformEditor.hpp>
#include <GPlatform/Audio/AudioAutomation.hpp>
#include <GPlatform/Audio/AudioWorkstationSession.hpp>
#include <GPlatform/Audio/AudioWorkstationWorkspace.hpp>
#include <GPlatform/Audio/FixedMemoryPool.hpp>
#include <GPlatform/AudioDSP/AudioDspChain.hpp>
#include <GPlatform/Audio/PitchPreservationEngine.hpp>

int main() {
    GpAudioEngineConfig config{};
    gp_audio_engine_config_init(&config);
    if (config.sample_rate == 0 || config.channels == 0) {
        return 1;
    }

    GPlatform::Audio::AudioQualityDiagnostics diagnostics;
    float samples[2]{0.0f, 0.0f};
    diagnostics.ProcessBlock(samples, 1, 2);
    if (diagnostics.GetStats().analyzedSamples != 2) {
        return 2;
    }

    GPlatform::Audio::AudioInterruptionController interruptions;
    if (interruptions.GetStats().interrupted) {
        return 3;
    }

    const auto sessionPath =
        GPlatform::Audio::AudioWorkstationSessionStore::SessionPath("consumer-root", "consumer-session");
    return sessionPath.empty() ? 4 : 0;
}
