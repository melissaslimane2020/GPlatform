#include "GPlatform/Audio/AudioWorkstationWorkspace.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <unordered_set>
#include <utility>

namespace GPlatform::Audio {
namespace {
constexpr std::uint64_t MaxWorkspaceBytes = 32ull * 1024ull * 1024ull;
constexpr std::size_t MaxLayers = 4096;
constexpr std::size_t MaxMarkers = 100000;
constexpr std::size_t MaxLanes = 100000;
constexpr std::size_t MaxPointsPerLane = 100000;

void Error(std::string* out, std::string value) { if (out) *out = std::move(value); }

bool TrackIsLocked(const AudioWorkstationWorkspace& workspace, const std::string& trackId) {
    return std::any_of(workspace.layers.begin(), workspace.layers.end(), [&](const auto& layer) {
        return layer.locked && std::find(layer.trackIds.begin(), layer.trackIds.end(), trackId) != layer.trackIds.end();
    });
}

std::string ClipTrack(const AudioWorkstationWorkspace& workspace, const std::string& clipId) {
    const auto clip = std::find_if(workspace.session.clips.begin(), workspace.session.clips.end(),
        [&](const auto& item) { return item.id == clipId; });
    return clip == workspace.session.clips.end() ? std::string{} : clip->trackId;
}

bool Id(const std::string& value) {
    return !value.empty() && value.size() <= 128 &&
        std::all_of(value.begin(), value.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-';
        });
}

std::uint32_t Crc32(const std::string& value) {
    std::uint32_t crc = 0xffffffffu;
    for (unsigned char byte : value) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1u) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

std::string Encode(const AudioWorkstationWorkspace& workspace) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "GPAUDIOWORKSPACE 1\n";
    out << "IDENTITY " << std::quoted(workspace.session.projectId) << ' '
        << std::quoted(workspace.session.sessionId) << '\n';
    out << "LAYERS " << workspace.layers.size() << '\n';
    for (const auto& layer : workspace.layers) {
        out << "LAYER " << std::quoted(layer.id) << ' ' << std::quoted(layer.name) << ' '
            << std::quoted(layer.color) << ' ' << layer.order << ' '
            << layer.visible << ' ' << layer.locked << ' ' << layer.trackIds.size();
        for (const auto& trackId : layer.trackIds) out << ' ' << std::quoted(trackId);
        out << '\n';
    }
    out << "MARKERS " << workspace.markers.size() << '\n';
    for (const auto& marker : workspace.markers)
        out << "MARKER " << std::quoted(marker.id) << ' ' << std::quoted(marker.name) << ' '
            << marker.frame << ' ' << std::quoted(marker.color) << '\n';
    out << "AUTOMATION " << workspace.automation.size() << '\n';
    for (const auto& lane : workspace.automation) {
        out << "LANE " << std::quoted(lane.id) << ' ' << std::quoted(lane.targetId) << ' '
            << std::quoted(lane.parameter) << ' ' << lane.points.size() << '\n';
        for (const auto& point : lane.points)
            out << "POINT " << point.frame << ' ' << std::setprecision(9) << point.value << '\n';
    }
    const auto& e = workspace.editor;
    out << "EDITOR " << e.playheadFrame << ' ' << e.selectionStartFrame << ' '
        << e.selectionEndFrame << ' ' << std::quoted(e.selectedTrackId) << ' '
        << std::quoted(e.selectedClipId) << ' ' << static_cast<unsigned>(e.activeTool) << ' '
        << std::setprecision(17) << e.horizontalZoom << ' ' << e.horizontalScroll << ' '
        << e.snapEnabled << ' ' << e.snapFrames << ' ' << e.showMixer << ' '
        << e.showInspector << ' ' << e.showBrowser << '\n';
    const std::string payload = out.str();
    out << "CHECKSUM " << Crc32(payload) << '\n';
    return out.str();
}

bool Decode(const std::string& bytes, AudioWorkstationWorkspace& workspace, std::string* error) {
    const auto checksumAt = bytes.rfind("CHECKSUM ");
    if (checksumAt == std::string::npos || checksumAt == 0) {
        Error(error, "Workspace checksum record is missing.");
        return false;
    }
    std::uint32_t stored{};
    std::istringstream checksumStream(bytes.substr(checksumAt + 9));
    if (!(checksumStream >> stored) || stored != Crc32(bytes.substr(0, checksumAt))) {
        Error(error, "Workspace checksum mismatch; file may be damaged.");
        return false;
    }

    std::istringstream in(bytes.substr(0, checksumAt));
    in.imbue(std::locale::classic());
    std::string token;
    unsigned version{};
    AudioWorkstationWorkspace candidate;
    candidate.session = workspace.session; // Track/clip/source data is loaded by the canonical session store.
    if (!(in >> token >> version) || token != "GPAUDIOWORKSPACE" || version != 1 ||
        !(in >> token) || token != "IDENTITY" ||
        !(in >> std::quoted(candidate.session.projectId) >> std::quoted(candidate.session.sessionId))) {
        Error(error, "Workspace header or identity is invalid.");
        return false;
    }

    std::size_t count{};
    if (!(in >> token >> count) || token != "LAYERS" || count > MaxLayers) {
        Error(error, "Workspace layer table is invalid.");
        return false;
    }
    candidate.layers.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        AudioWorkstationLayer layer;
        std::size_t trackCount{};
        if (!(in >> token) || token != "LAYER" ||
            !(in >> std::quoted(layer.id) >> std::quoted(layer.name) >> std::quoted(layer.color)
                >> layer.order >> layer.visible >> layer.locked >> trackCount) ||
            trackCount > 4096) {
            Error(error, "Workspace layer record is malformed.");
            return false;
        }
        layer.trackIds.resize(trackCount);
        for (auto& id : layer.trackIds) if (!(in >> std::quoted(id))) {
            Error(error, "Workspace layer membership is truncated.");
            return false;
        }
        candidate.layers.push_back(std::move(layer));
    }

    if (!(in >> token >> count) || token != "MARKERS" || count > MaxMarkers) {
        Error(error, "Workspace marker table is invalid.");
        return false;
    }
    candidate.markers.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        AudioWorkstationMarker marker;
        if (!(in >> token) || token != "MARKER" ||
            !(in >> std::quoted(marker.id) >> std::quoted(marker.name) >> marker.frame >> std::quoted(marker.color))) {
            Error(error, "Workspace marker record is malformed.");
            return false;
        }
        candidate.markers.push_back(std::move(marker));
    }

    if (!(in >> token >> count) || token != "AUTOMATION" || count > MaxLanes) {
        Error(error, "Workspace automation table is invalid.");
        return false;
    }
    candidate.automation.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        AudioWorkstationAutomationLane lane;
        std::size_t pointCount{};
        if (!(in >> token) || token != "LANE" ||
            !(in >> std::quoted(lane.id) >> std::quoted(lane.targetId) >>
                std::quoted(lane.parameter) >> pointCount) || pointCount > MaxPointsPerLane) {
            Error(error, "Workspace automation lane is malformed.");
            return false;
        }
        lane.points.resize(pointCount);
        for (auto& point : lane.points) {
            if (!(in >> token) || token != "POINT" || !(in >> point.frame >> point.value)) {
                Error(error, "Workspace automation points are truncated.");
                return false;
            }
        }
        candidate.automation.push_back(std::move(lane));
    }

    unsigned tool{};
    auto& e = candidate.editor;
    if (!(in >> token) || token != "EDITOR" ||
        !(in >> e.playheadFrame >> e.selectionStartFrame >> e.selectionEndFrame >>
            std::quoted(e.selectedTrackId) >> std::quoted(e.selectedClipId) >> tool >>
            e.horizontalZoom >> e.horizontalScroll >> e.snapEnabled >> e.snapFrames >>
            e.showMixer >> e.showInspector >> e.showBrowser) ||
        tool > static_cast<unsigned>(AudioWorkstationTool::DrawAutomation)) {
        Error(error, "Workspace editor state is malformed.");
        return false;
    }
    e.activeTool = static_cast<AudioWorkstationTool>(tool);
    in >> std::ws;
    if (!in.eof()) {
        Error(error, "Workspace contains unexpected trailing records.");
        return false;
    }
    if (!candidate.IsValid(error)) return false;
    workspace = std::move(candidate);
    return true;
}

bool WriteAtomic(const std::filesystem::path& destination, const std::string& bytes, std::string* error) {
    std::error_code ec;
    std::filesystem::create_directories(destination.parent_path(), ec);
    if (ec) {
        Error(error, "Could not create workspace directory: " + ec.message());
        return false;
    }
    const auto temporary = std::filesystem::path(destination.string() + ".tmp");
    const auto backup = std::filesystem::path(destination.string() + ".bak");
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) { Error(error, "Could not create workspace temporary file."); return false; }
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            std::filesystem::remove(temporary, ec);
            Error(error, "Workspace write failed.");
            return false;
        }
    }
    const bool hadOriginal = std::filesystem::exists(destination, ec) && !ec;
    if (hadOriginal) {
        std::filesystem::remove(backup, ec);
        ec.clear();
        std::filesystem::rename(destination, backup, ec);
        if (ec) {
            std::filesystem::remove(temporary);
            Error(error, "Could not preserve the previous workspace: " + ec.message());
            return false;
        }
    }
    std::filesystem::rename(temporary, destination, ec);
    if (ec) {
        if (hadOriginal) {
            std::error_code rollback;
            std::filesystem::rename(backup, destination, rollback);
        }
        std::filesystem::remove(temporary);
        Error(error, "Could not publish workspace: " + ec.message());
        return false;
    }
    // Keep the last committed snapshot as a recovery point until the next save.\n    return true;
}

bool ReadWorkspace(const std::filesystem::path& path, AudioWorkstationWorkspace& candidate,
    std::string* error) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) { Error(error, "Workspace file cannot be opened."); return false; }
    const auto end = in.tellg();
    if (end < 0 || static_cast<std::uint64_t>(end) > MaxWorkspaceBytes) {
        Error(error, "Workspace file exceeds the supported size.");
        return false;
    }
    std::string bytes(static_cast<std::size_t>(end), '\0');
    in.seekg(0);
    in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!in && !bytes.empty()) { Error(error, "Workspace file read failed."); return false; }
    return Decode(bytes, candidate, error);
}
} // namespace

bool AudioWorkstationWorkspace::IsValid(std::string* error) const {
    if (!session.IsValid(error) || layers.size() > MaxLayers || markers.size() > MaxMarkers ||
        automation.size() > MaxLanes) return false;
    std::unordered_set<std::string> trackIds, clipIds, layerIds, markerIds, laneIds, assigned;
    for (const auto& track : session.tracks) trackIds.insert(track.id);
    for (const auto& clip : session.clips) clipIds.insert(clip.id);
    for (const auto& layer : layers) {
        if (!Id(layer.id) || layer.name.size() > 1024 || layer.color.size() > 32 ||
            !layerIds.insert(layer.id).second) {
            Error(error, "Layer identity, name, color, or uniqueness is invalid.");
            return false;
        }
        for (const auto& trackId : layer.trackIds) {
            if (!trackIds.contains(trackId) || !assigned.insert(trackId).second) {
                Error(error, "Layer contains an unknown or multiply assigned track.");
                return false;
            }
        }
    }
    for (const auto& marker : markers) {
        if (!Id(marker.id) || marker.name.size() > 1024 || marker.color.size() > 32 ||
            !markerIds.insert(marker.id).second) {
            Error(error, "Marker identity or metadata is invalid.");
            return false;
        }
    }
    for (const auto& lane : automation) {
        if (!Id(lane.id) || (!trackIds.contains(lane.targetId) && !clipIds.contains(lane.targetId)) ||
            (lane.parameter != "gain" && lane.parameter != "pan" && lane.parameter != "clip-gain") ||
            !laneIds.insert(lane.id).second || lane.points.empty() ||
            lane.points.size() > MaxPointsPerLane) {
            Error(error, "Automation lane identity, target, parameter, or point count is invalid.");
            return false;
        }
        std::uint64_t previous = 0;
        bool first = true;
        for (const auto& point : lane.points) {
            if (!std::isfinite(point.value) || point.value < -16.0f || point.value > 16.0f ||
                (!first && point.frame <= previous)) {
                Error(error, "Automation points must be finite, bounded, and strictly time ordered.");
                return false;
            }
            first = false;
            previous = point.frame;
        }
    }
    const auto& e = editor;
    if (e.selectionEndFrame < e.selectionStartFrame || !std::isfinite(e.horizontalZoom) ||
        e.horizontalZoom < 0.01 || e.horizontalZoom > 100000.0 ||
        !std::isfinite(e.horizontalScroll) || e.horizontalScroll < 0.0 || (e.snapEnabled && e.snapFrames == 0) ||
        (!e.selectedTrackId.empty() && !trackIds.contains(e.selectedTrackId)) ||
        (!e.selectedClipId.empty() && !clipIds.contains(e.selectedClipId))) {
        Error(error, "Persisted editor selection or viewport state is invalid.");
        return false;
    }
    return true;
}

bool AudioWorkstationWorkspace::AddLayer(AudioWorkstationLayer layer, std::string* error) {
    if (layers.size() >= MaxLayers || !Id(layer.id) || layer.name.size() > 1024 ||
        layer.color.size() > 32 || std::any_of(layers.begin(), layers.end(),
            [&](const auto& item) { return item.id == layer.id; })) {
        Error(error, "Invalid or duplicate audio layer.");
        return false;
    }
    layer.trackIds.clear();
    layers.push_back(std::move(layer));
    ++session.revision;
    return true;
}

bool AudioWorkstationWorkspace::AssignTrackToLayer(const std::string& trackId, const std::string& layerId) {
    if (std::none_of(session.tracks.begin(), session.tracks.end(),
        [&](const auto& track) { return track.id == trackId; })) return false;
    auto layer = std::find_if(layers.begin(), layers.end(),
        [&](const auto& item) { return item.id == layerId; });
    if (layer == layers.end() || layer->locked || TrackIsLocked(*this, trackId)) return false;
    for (auto& item : layers) std::erase(item.trackIds, trackId);
    layer->trackIds.push_back(trackId);
    ++session.revision;
    return true;
}

bool AudioWorkstationWorkspace::AddMarker(AudioWorkstationMarker marker, std::string* error) {
    if (markers.size() >= MaxMarkers || !Id(marker.id) || marker.name.size() > 1024 ||
        marker.color.size() > 32 || std::any_of(markers.begin(), markers.end(),
            [&](const auto& item) { return item.id == marker.id; })) {
        Error(error, "Invalid or duplicate timeline marker.");
        return false;
    }
    markers.push_back(std::move(marker));
    std::sort(markers.begin(), markers.end(), [](const auto& a, const auto& b) { return a.frame < b.frame; });
    ++session.revision;
    return true;
}

bool AudioWorkstationWorkspace::AddAutomationLane(AudioWorkstationAutomationLane lane, std::string* error) {
    if (automation.size() >= MaxLanes || !Id(lane.id) || lane.points.empty() ||
        std::any_of(automation.begin(), automation.end(), [&](const auto& item) { return item.id == lane.id; })) {
        Error(error, "Invalid or duplicate automation lane.");
        return false;
    }
    const auto targetTrack = std::any_of(session.tracks.begin(), session.tracks.end(),
        [&](const auto& track) { return track.id == lane.targetId; })
        ? lane.targetId : ClipTrack(*this, lane.targetId);
    if (targetTrack.empty() || TrackIsLocked(*this, targetTrack)) {
        Error(error, "Automation target is missing or belongs to a locked layer.");
        return false;
    }
    automation.push_back(std::move(lane));
    if (!IsValid(error)) { automation.pop_back(); return false; }
    ++session.revision;
    return true;
}

bool AudioWorkstationWorkspace::SetAutomationPoint(const std::string& laneId, std::uint64_t frame, float value) {
    if (!std::isfinite(value) || value < -16.0f || value > 16.0f) return false;
    auto lane = std::find_if(automation.begin(), automation.end(),
        [&](const auto& item) { return item.id == laneId; });
    if (lane == automation.end()) return false;
    const auto targetTrack = std::any_of(session.tracks.begin(), session.tracks.end(),
        [&](const auto& track) { return track.id == lane->targetId; })
        ? lane->targetId : ClipTrack(*this, lane->targetId);
    if (targetTrack.empty() || TrackIsLocked(*this, targetTrack)) return false;
    if (lane->points.size() >= MaxPointsPerLane &&
        std::none_of(lane->points.begin(), lane->points.end(),
            [&](const auto& item) { return item.frame == frame; })) return false;
    auto point = std::lower_bound(lane->points.begin(), lane->points.end(), frame,
        [](const auto& item, std::uint64_t at) { return item.frame < at; });
    if (point != lane->points.end() && point->frame == frame) point->value = value;
    else lane->points.insert(point, {frame, value});
    ++session.revision;
    return true;
}

bool AudioWorkstationWorkspace::RemoveAutomationLane(const std::string& laneId) {
    const auto lane = std::find_if(automation.begin(), automation.end(),
        [&](const auto& item) { return item.id == laneId; });
    if (lane == automation.end()) return false;
    const auto targetTrack = std::any_of(session.tracks.begin(), session.tracks.end(),
        [&](const auto& track) { return track.id == lane->targetId; })
        ? lane->targetId : ClipTrack(*this, lane->targetId);
    if (targetTrack.empty() || TrackIsLocked(*this, targetTrack)) return false;
    const auto before = automation.size();
    std::erase_if(automation, [&](const auto& item) { return item.id == laneId; });
    if (before == automation.size()) return false;
    ++session.revision;
    return true;
}

bool AudioWorkstationWorkspace::MoveClip(const std::string& id, std::uint64_t frame) {
    const auto trackId = ClipTrack(*this, id);
    return !trackId.empty() && !TrackIsLocked(*this, trackId) && session.MoveClip(id, frame);
}
bool AudioWorkstationWorkspace::TrimClipStart(const std::string& id, std::uint64_t frame) {
    const auto trackId = ClipTrack(*this, id);
    return !trackId.empty() && !TrackIsLocked(*this, trackId) && session.TrimClipStart(id, frame);
}
bool AudioWorkstationWorkspace::TrimClipEnd(const std::string& id, std::uint64_t frame) {
    const auto trackId = ClipTrack(*this, id);
    return !trackId.empty() && !TrackIsLocked(*this, trackId) && session.TrimClipEnd(id, frame);
}
bool AudioWorkstationWorkspace::SplitClip(const std::string& id, std::uint64_t frame,
    std::string rightId, std::string* error) {
    const auto trackId = ClipTrack(*this, id);
    return !trackId.empty() && !TrackIsLocked(*this, trackId) && session.SplitClip(id, frame, std::move(rightId), error);
}

std::filesystem::path AudioWorkstationWorkspaceStore::WorkspacePath(
    const std::filesystem::path& root, const std::string& sessionId) {
    if (!Id(sessionId)) return {};
    return root / ".gplatform" / "audio" / "workspaces" / (sessionId + ".gpworkspace");
}

bool AudioWorkstationWorkspaceStore::Save(const std::filesystem::path& root,
    const AudioWorkstationWorkspace& workspace, std::string* error) {
    if (root.empty() || !workspace.IsValid(error)) return false;
    // The session store remains the canonical owner of track/clip/source data.
    if (!AudioWorkstationSessionStore::Save(root, workspace.session, error)) return false;
    const auto path = WorkspacePath(root, workspace.session.sessionId);
    if (path.empty()) { Error(error, "Workspace session ID is invalid."); return false; }
    const auto bytes = Encode(workspace);
    if (bytes.size() > MaxWorkspaceBytes) { Error(error, "Workspace exceeds the supported size."); return false; }
    return WriteAtomic(path, bytes, error);
}

bool AudioWorkstationWorkspaceStore::Load(const std::filesystem::path& root,
    const std::string& projectId, const std::string& sessionId,
    AudioWorkstationWorkspace& out, std::string* error) {
    AudioWorkstationWorkspace candidate;
    if (!AudioWorkstationSessionStore::Load(root, projectId, sessionId, candidate.session, error)) return false;
    const auto path = WorkspacePath(root, sessionId);
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || ec) {
        // Existing v1 sessions remain readable and open as a single ungrouped layer.
        if (!candidate.session.tracks.empty()) {
            AudioWorkstationLayer layer;
            layer.id = "default-layer";
            layer.name = "Tracks";
            for (const auto& track : candidate.session.tracks) layer.trackIds.push_back(track.id);
            candidate.layers.push_back(std::move(layer));
        }
        out = std::move(candidate);
        return true;
    }
    std::string primaryError;
    if (!ReadWorkspace(path, candidate, &primaryError)) {
        AudioWorkstationWorkspace recovered;
        recovered.session = candidate.session; // Keep canonical track/clip data while recovering editor metadata.
        std::string backupError;
        if (!ReadWorkspace(std::filesystem::path(path.string() + ".bak"), recovered, &backupError) ||
            recovered.session.projectId != projectId || recovered.session.sessionId != sessionId) {
            Error(error, primaryError + " Backup: " + backupError);
            return false;
        }
        candidate = std::move(recovered);
    }
    if (candidate.session.projectId != projectId || candidate.session.sessionId != sessionId ||
        !candidate.IsValid(error)) {
        Error(error, "Workspace identity does not match the requested project/session.");
        return false;
    }
    out = std::move(candidate);
    return true;
}

} // namespace GPlatform::Audio
