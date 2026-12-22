#include "GPlatform/Audio/AudioWorkstationSession.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>

using namespace GPlatform::Audio;

int main() {
    const auto root = std::filesystem::temp_directory_path() / "gplatform-audio-workstation-session-tests";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root);
    const auto source = root / "Assets" / "Audio" / "original.wav";
    std::filesystem::create_directories(source.parent_path());
    {
        std::ofstream file(source, std::ios::binary);
        file << "ORIGINAL SOURCE MUST NOT CHANGE";
    }

    AudioWorkstationSession session;
    session.projectId = "project-42";
    session.sessionId = "audio-session-main";
    session.sampleRate = 48000;
    assert(session.AddTrack({"track-1", "Dialogue", 1.0f, 0.0f, false, false}));
    assert(session.AddTrack({"track-2", "Music", 0.8f, -0.1f, false, false}));

    AudioWorkstationClip clip;
    clip.id = "clip-1";
    clip.trackId = "track-1";
    clip.sourceAssetId = "asset-audio-0001";
    clip.sourceFingerprint = "sha256:fixture-original";
    clip.sourceUri = "Assets/Audio/original.wav";
    clip.timelineStartFrame = 48000;
    clip.sourceStartFrame = 1200;
    clip.durationFrames = 96000;
    assert(session.AddClip(clip));
    const auto originalSize = std::filesystem::file_size(source);

    assert(session.SplitClip("clip-1", 96000, "clip-2"));
    assert(session.clips.size() == 2);
    assert(session.clips[0].durationFrames == 48000);
    assert(session.clips[1].timelineStartFrame == 96000);
    assert(session.clips[1].sourceStartFrame == 49200);
    assert(session.MoveClip("clip-2", 144000));
    assert(session.TrimClipStart("clip-2", 150000));
    assert(session.clips[1].sourceStartFrame == 55200);
    assert(session.TrimClipEnd("clip-2", 180000));
    assert(session.clips[1].durationFrames == 30000);
    assert(std::filesystem::file_size(source) == originalSize);

    std::string error;
    assert(AudioWorkstationSessionStore::Save(root, session, &error));
    AudioWorkstationSession loaded;
    assert(AudioWorkstationSessionStore::Load(root, "project-42", "audio-session-main", loaded, &error));
    assert(loaded.projectId == session.projectId && loaded.sessionId == session.sessionId);
    assert(loaded.revision == session.revision && loaded.tracks.size() == 2 && loaded.clips.size() == 2);
    assert(loaded.clips[1].timelineStartFrame == 150000 && loaded.clips[1].sourceStartFrame == 55200);

    AudioWorkstationSession wrongProject;
    assert(!AudioWorkstationSessionStore::Load(root, "another-project", "audio-session-main", wrongProject, &error));

    AudioWorkstationSession alternate;
    alternate.projectId = "project-42";
    alternate.sessionId = "audio-session-sfx";
    assert(alternate.AddTrack({"sfx-track", "SFX"}));
    assert(AudioWorkstationSessionStore::Save(root, alternate, &error));
    AudioWorkstationSession loadedAlternate;
    assert(AudioWorkstationSessionStore::Load(root, "project-42", "audio-session-sfx", loadedAlternate, &error));
    assert(loadedAlternate.sessionId == "audio-session-sfx" && loadedAlternate.tracks.size() == 1);
    AudioWorkstationSession mixedRate;
    mixedRate.projectId = "project-42"; mixedRate.sessionId = "audio-session-mixed-rate"; mixedRate.sampleRate = 48000;
    assert(mixedRate.AddTrack({"mixed-track", "Mixed Rate"}));
    AudioWorkstationClip mixedClip;
    mixedClip.id = "mixed-clip"; mixedClip.trackId = "mixed-track"; mixedClip.sourceAssetId = "asset-44k1";
    mixedClip.sourceUri = "Assets/Audio/original.wav"; mixedClip.sourceSampleRate = 44100; mixedClip.durationFrames = 96000;
    assert(mixedRate.AddClip(mixedClip));
    assert(mixedRate.SplitClip("mixed-clip", 48000, "mixed-clip-right"));
    assert(mixedRate.clips[1].sourceStartFrame == 44100);
    assert(mixedRate.TrimClipStart("mixed-clip-right", 48001));
    assert(mixedRate.clips[1].sourceStartFrame == 44100 && mixedRate.clips[1].sourceFrameRemainder == 44100);
    assert(mixedRate.TrimClipStart("mixed-clip-right", 48002));
    assert(mixedRate.clips[1].sourceStartFrame == 44101 && mixedRate.clips[1].sourceFrameRemainder == 40200);
    assert(mixedRate.TrimClipStart("mixed-clip-right", 95999));
    assert(mixedRate.clips[1].sourceStartFrame == 88199 && mixedRate.clips[1].sourceFrameRemainder == 3900);
    const auto timelineClock = mixedRate.GetTimelineClockPosition(96000);
    assert(timelineClock.available && timelineClock.domain == AudioClockDomain::WorkstationTimeline);
    assert(timelineClock.sampleRate == 48000 && timelineClock.Seconds() == 2.0);
    assert(AudioWorkstationSessionStore::Save(root, mixedRate, &error));
    AudioWorkstationSession mixedRateLoaded;
    assert(AudioWorkstationSessionStore::Load(root, "project-42", "audio-session-mixed-rate", mixedRateLoaded, &error));
    assert(mixedRateLoaded.clips.size() == 2 && mixedRateLoaded.clips[1].sourceSampleRate == 44100);
    assert(mixedRateLoaded.clips[1].sourceStartFrame == 88199 && mixedRateLoaded.clips[1].sourceFrameRemainder == 3900);

    assert(AudioWorkstationSessionStore::SessionPath(root, "audio-session-main") !=
        AudioWorkstationSessionStore::SessionPath(root, "audio-session-sfx"));

    auto invalid = session;
    invalid.clips[0].sourceUri = "../../outside.wav";
    assert(!AudioWorkstationSessionStore::Save(root, invalid, &error));
    assert(!session.AddClip({"bad", "track-1", "", "", "C:/absolute.wav", 0, 0, 10}, &error));
    assert(!session.AddClip({"bad2", "missing-track", "", "", "Assets/Audio/original.wav", 0, 0, 10}, &error));

    // Simulate interruption after the previous file was moved to its recovery name.
    const auto saved = AudioWorkstationSessionStore::SessionPath(root, "audio-session-main");
    std::filesystem::copy_file(saved, saved.string() + ".bak",
        std::filesystem::copy_options::overwrite_existing);
    {
        std::fstream file(saved, std::ios::binary | std::ios::in | std::ios::out);
        file.seekp(16);
        const char corrupt = '\x7f';
        file.write(&corrupt, 1);
    }
    AudioWorkstationSession recovered;
    assert(AudioWorkstationSessionStore::Load(root, "project-42", "audio-session-main", recovered, &error));
    assert(recovered.projectId == "project-42" && recovered.clips.size() == 2);

    AudioWorkstationSession sentinel;
    sentinel.projectId = "sentinel";
    sentinel.sessionId = "sentinel-session";
    assert(!AudioWorkstationSessionStore::Load(root, "different-project", "audio-session-main", sentinel, &error));
    assert(sentinel.projectId == "sentinel");

    assert(session.RemoveTrack("track-1"));
    assert(session.clips.empty());
    std::filesystem::remove_all(root, ec);
    return 0;
}
