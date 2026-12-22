#pragma once

#include "GPlatform/Audio/AudioClock.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace GPlatform::Audio {

struct AudioWorkstationTrack {
    std::string id;
    std::string name;
    float gain = 1.0f;
    float pan = 0.0f;
    bool muted = false;
    bool solo = false;
};

// A clip is a non-destructive reference into a project-owned source asset.
// Timeline and source ranges are metadata; sourceUri always identifies the untouched source.
struct AudioWorkstationClip {
    std::string id;
    std::string trackId;
    std::string sourceAssetId; // Opaque Level 2 AssetRegistry identity; Level 7 does not redefine it.
    std::string sourceFingerprint; // Optional source-content fingerprint for relink/change detection.
    std::string sourceUri; // Project-relative URI, never an absolute machine path.
    std::uint64_t timelineStartFrame = 0;
    std::uint64_t sourceStartFrame = 0;
    std::uint64_t durationFrames = 0;
    float gain = 1.0f;
    float pan = 0.0f;
    bool muted = false;
    std::uint32_t sourceSampleRate = 0;
    std::uint32_t sourceFrameRemainder = 0;
};

struct AudioWorkstationSession {
    std::string projectId;
    std::string sessionId;
    std::uint32_t sampleRate = 48000;
    std::uint64_t revision = 0;
    std::vector<AudioWorkstationTrack> tracks;
    std::vector<AudioWorkstationClip> clips;

    [[nodiscard]] bool IsValid(std::string* error = nullptr) const;
    [[nodiscard]] AudioClockPosition GetTimelineClockPosition(std::uint64_t timelineFrame) const noexcept;
    [[nodiscard]] bool AddTrack(AudioWorkstationTrack track, std::string* error = nullptr);
    [[nodiscard]] bool AddClip(AudioWorkstationClip clip, std::string* error = nullptr);
    [[nodiscard]] bool MoveClip(const std::string& clipId, std::uint64_t timelineStartFrame);
    [[nodiscard]] bool TrimClipStart(const std::string& clipId, std::uint64_t newTimelineStartFrame);
    [[nodiscard]] bool TrimClipEnd(const std::string& clipId, std::uint64_t newTimelineEndFrame);
    [[nodiscard]] bool SplitClip(const std::string& clipId, std::uint64_t splitTimelineFrame,
        std::string rightClipId, std::string* error = nullptr);
    [[nodiscard]] bool RemoveClip(const std::string& clipId);
    [[nodiscard]] bool RemoveTrack(const std::string& trackId);
};

// Stores one durable session inside the project. Save uses a same-directory temporary
// file and replacement/rollback; Load validates the complete payload before publishing it.
class AudioWorkstationSessionStore final {
public:
    [[nodiscard]] static std::filesystem::path SessionPath(const std::filesystem::path& projectRoot, const std::string& sessionId);
    [[nodiscard]] static bool Save(const std::filesystem::path& projectRoot,
        const AudioWorkstationSession& session, std::string* error = nullptr);
    [[nodiscard]] static bool Load(const std::filesystem::path& projectRoot,
        const std::string& expectedProjectId, const std::string& sessionId, AudioWorkstationSession& outSession,
        std::string* error = nullptr);
};

} // namespace GPlatform::Audio
