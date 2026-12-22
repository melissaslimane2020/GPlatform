#pragma once

#include "GPlatform/Audio/AudioWorkstationSession.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace GPlatform::Audio {

// A layer is an organizational and visibility/lock boundary. Tracks remain the
// canonical mixer objects; a track may belong to at most one layer.
struct AudioWorkstationLayer {
    std::string id;
    std::string name;
    std::string color = "#64748b";
    std::uint32_t order = 0;
    bool visible = true;
    bool locked = false;
    std::vector<std::string> trackIds;
};

struct AudioWorkstationMarker {
    std::string id;
    std::string name;
    std::uint64_t frame = 0;
    std::string color = "#eab308";
};

struct AudioWorkstationAutomationPoint {
    std::uint64_t frame = 0;
    float value = 0.0f;
};

struct AudioWorkstationAutomationLane {
    std::string id;
    std::string targetId; // Track or clip identity, never a UI pointer.
    std::string parameter; // gain, pan, or clip-gain.
    std::vector<AudioWorkstationAutomationPoint> points;
};

enum class AudioWorkstationTool : std::uint8_t {
    Select = 0, Range = 1, Split = 2, Slip = 3, DrawAutomation = 4
};

// Persisted editor state is intentionally data-only and safe to restore.
struct AudioWorkstationEditorState {
    std::uint64_t playheadFrame = 0;
    std::uint64_t selectionStartFrame = 0;
    std::uint64_t selectionEndFrame = 0;
    std::string selectedTrackId;
    std::string selectedClipId;
    AudioWorkstationTool activeTool = AudioWorkstationTool::Select;
    double horizontalZoom = 1.0;
    double horizontalScroll = 0.0;
    bool snapEnabled = true;
    std::uint64_t snapFrames = 240;
    bool showMixer = true;
    bool showInspector = true;
    bool showBrowser = true;
};

// The document composes the Level 7 session with its layer/marker/automation
// model and the user's editor state. Source media remains owned by Level 2.
struct AudioWorkstationWorkspace {
    AudioWorkstationSession session;
    std::vector<AudioWorkstationLayer> layers;
    std::vector<AudioWorkstationMarker> markers;
    std::vector<AudioWorkstationAutomationLane> automation;
    AudioWorkstationEditorState editor;

    [[nodiscard]] bool IsValid(std::string* error = nullptr) const;
    [[nodiscard]] bool AddLayer(AudioWorkstationLayer layer, std::string* error = nullptr);
    [[nodiscard]] bool AssignTrackToLayer(const std::string& trackId, const std::string& layerId);
    [[nodiscard]] bool AddMarker(AudioWorkstationMarker marker, std::string* error = nullptr);
    [[nodiscard]] bool AddAutomationLane(AudioWorkstationAutomationLane lane, std::string* error = nullptr);
    [[nodiscard]] bool SetAutomationPoint(const std::string& laneId, std::uint64_t frame, float value);
    [[nodiscard]] bool RemoveAutomationLane(const std::string& laneId);
    [[nodiscard]] bool MoveClip(const std::string& clipId, std::uint64_t frame);
    [[nodiscard]] bool TrimClipStart(const std::string& clipId, std::uint64_t frame);
    [[nodiscard]] bool TrimClipEnd(const std::string& clipId, std::uint64_t frame);
    [[nodiscard]] bool SplitClip(const std::string& clipId, std::uint64_t frame,
        std::string rightClipId, std::string* error = nullptr);
};

class AudioWorkstationWorkspaceStore final {
public:
    [[nodiscard]] static std::filesystem::path WorkspacePath(
        const std::filesystem::path& projectRoot, const std::string& sessionId);
    // Saves the canonical session first, then the workspace extension. Both
    // files have independent verified backups; success means both are durable.
    [[nodiscard]] static bool Save(const std::filesystem::path& projectRoot,
        const AudioWorkstationWorkspace& workspace, std::string* error = nullptr);
    [[nodiscard]] static bool Load(const std::filesystem::path& projectRoot,
        const std::string& expectedProjectId, const std::string& sessionId,
        AudioWorkstationWorkspace& outWorkspace, std::string* error = nullptr);
};

} // namespace GPlatform::Audio
