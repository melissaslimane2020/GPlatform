#include "GPlatform/Audio/AudioWorkstationWorkspace.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>

using namespace GPlatform::Audio;

int main() {
    const auto root = std::filesystem::temp_directory_path() / "gplatform-audio-workspace-tests";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);

    AudioWorkstationWorkspace workspace;
    workspace.session.projectId = "workspace-project";
    workspace.session.sessionId = "workstation-main";
    workspace.session.sampleRate = 48000;
    assert(workspace.session.AddTrack({"dialogue", "Dialogue"}));
    assert(workspace.session.AddTrack({"music", "Music"}));

    AudioWorkstationClip clip;
    clip.id = "dialogue-region";
    clip.trackId = "dialogue";
    clip.sourceAssetId = "asset-dialogue";
    clip.sourceUri = "Assets/Audio/dialogue.wav";
    clip.timelineStartFrame = 48000;
    clip.sourceStartFrame = 0;
    clip.durationFrames = 96000;
    assert(workspace.session.AddClip(clip));

    assert(workspace.AddLayer({"dialogue-layer", "Dialogue", "#38bdf8", 0}));
    assert(workspace.AddLayer({"music-layer", "Music", "#a78bfa", 1}));
    assert(workspace.AssignTrackToLayer("dialogue", "dialogue-layer"));
    assert(workspace.AssignTrackToLayer("music", "music-layer"));
    assert(!workspace.AssignTrackToLayer("dialogue", "missing-layer"));

    assert(workspace.AddMarker({"marker-intro", "Intro", 0, "#eab308"}));
    assert(workspace.AddMarker({"marker-verse", "Verse", 48000, "#22c55e"}));
    assert(workspace.markers[0].id == "marker-intro");

    AudioWorkstationAutomationLane gain;
    gain.id = "dialogue-gain";
    gain.targetId = "dialogue";
    gain.parameter = "gain";
    gain.points.push_back({0, 1.0f});
    assert(workspace.AddAutomationLane(gain));
    assert(workspace.SetAutomationPoint("dialogue-gain", 24000, 0.75f));
    assert(workspace.SetAutomationPoint("dialogue-gain", 24000, 0.5f));
    assert(workspace.automation[0].points.size() == 2);
    assert(workspace.automation[0].points[1].value == 0.5f);

    workspace.editor.playheadFrame = 72000;
    workspace.editor.selectionStartFrame = 48000;
    workspace.editor.selectionEndFrame = 96000;
    workspace.editor.selectedTrackId = "dialogue";
    workspace.editor.selectedClipId = "dialogue-region";
    workspace.editor.activeTool = AudioWorkstationTool::Range;
    workspace.editor.horizontalZoom = 3.5;
    workspace.editor.horizontalScroll = 12.0;
    workspace.editor.snapEnabled = true;
    workspace.editor.snapFrames = 240;
    workspace.editor.showMixer = false;
    assert(workspace.IsValid());

    std::string error;
    assert(AudioWorkstationWorkspaceStore::Save(root, workspace, &error));
    AudioWorkstationWorkspace loaded;
    assert(AudioWorkstationWorkspaceStore::Load(root, "workspace-project", "workstation-main", loaded, &error));
    assert(loaded.layers.size() == 2 && loaded.layers[0].trackIds[0] == "dialogue");
    assert(loaded.markers.size() == 2 && loaded.automation.size() == 1);
    assert(loaded.editor.playheadFrame == 72000);
    assert(loaded.editor.selectionEndFrame == 96000);
    assert(loaded.editor.activeTool == AudioWorkstationTool::Range);
    assert(loaded.editor.horizontalZoom == 3.5 && !loaded.editor.showMixer);

    // Editing operations are non-destructive and preserve source offsets.
    assert(loaded.SplitClip("dialogue-region", 72000, "dialogue-region-right"));
    assert(loaded.MoveClip("dialogue-region-right", 120000));
    assert(loaded.TrimClipStart("dialogue-region-right", 124800));
    assert(loaded.TrimClipEnd("dialogue-region-right", 150000));
    assert(loaded.session.clips[1].sourceStartFrame == 28800);
    assert(loaded.session.clips[1].durationFrames == 25200);
    loaded.layers[0].locked = true;
    assert(!loaded.MoveClip("dialogue-region-right", 160000));
    assert(!loaded.SetAutomationPoint("dialogue-gain", 30000, 0.25f));
    loaded.layers[0].locked = false;

    auto invalid = loaded;
    invalid.layers[1].trackIds.push_back("dialogue");
    assert(!invalid.IsValid(&error));
    invalid = loaded;
    invalid.editor.horizontalZoom = 0.0;
    assert(!invalid.IsValid(&error));
    invalid = loaded;
    invalid.automation[0].points[1].value = 100.0f;
    assert(!invalid.IsValid(&error));

    // A later successful save retains a previous valid snapshot for recovery.
    assert(AudioWorkstationWorkspaceStore::Save(root, loaded, &error));
    const auto workspacePath = AudioWorkstationWorkspaceStore::WorkspacePath(root, "workstation-main");
    assert(std::filesystem::exists(workspacePath.string() + ".bak"));
    {
        std::fstream file(workspacePath, std::ios::binary | std::ios::in | std::ios::out);
        assert(file);
        file.seekp(20);
        const char damaged = '\x7f';
        file.write(&damaged, 1);
    }
    AudioWorkstationWorkspace recovered;
    assert(AudioWorkstationWorkspaceStore::Load(root, "workspace-project", "workstation-main", recovered, &error));
    assert(recovered.session.sessionId == "workstation-main");

    AudioWorkstationWorkspace sentinel;
    sentinel.session.projectId = "sentinel";
    sentinel.session.sessionId = "sentinel-session";
    assert(!AudioWorkstationWorkspaceStore::Load(root, "another-project", "workstation-main", sentinel, &error));
    assert(sentinel.session.projectId == "sentinel");

    std::filesystem::remove_all(root, ec);
    return 0;
}
