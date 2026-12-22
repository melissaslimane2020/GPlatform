#include "GPlatform/Audio/AudioWorkstationSession.hpp"
#include "GPlatform/Audio/AudioFrameQuantization.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <system_error>
#include <type_traits>
#include <unordered_set>
#include <utility>

namespace GPlatform::Audio {
namespace {
constexpr std::array<char, 8> Magic{'G','P','A','U','D','I','O','S'};
constexpr std::uint32_t SchemaVersion = 2;
constexpr std::uint64_t MaxFileBytes = 64ull * 1024ull * 1024ull;
constexpr std::uint32_t MaxTracks = 4096;
constexpr std::uint32_t MaxClips = 100000;
constexpr std::uint32_t MaxStringBytes = 4096;

void SetError(std::string* error, std::string message) { if (error) *error = std::move(message); }
bool ValidId(const std::string& id) {
    return !id.empty() && id.size() <= 128 && std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}
bool ValidProjectUri(const std::string& uri) {
    if (uri.empty() || uri.size() > 2048 || uri.find('\0') != std::string::npos) return false;
    if (uri.size() >= 2 && ((uri[0] >= 'A' && uri[0] <= 'Z') || (uri[0] >= 'a' && uri[0] <= 'z')) && uri[1] == ':') return false;
    if (uri.starts_with("\\\\") || uri.starts_with("//")) return false;
    std::string portable = uri;
    std::replace(portable.begin(), portable.end(), '\\', '/');
    const std::filesystem::path path(portable);
    if (path.is_absolute() || path.has_root_name() || path.has_root_directory()) return false;
    for (const auto& part : path) if (part == "..") return false;
    return true;
}
bool ValidMix(float value, float low, float high) { return std::isfinite(value) && value >= low && value <= high; }

std::uint32_t Crc32(const std::uint8_t* data, std::size_t size) {
    std::uint32_t crc = 0xffffffffu;
    for (std::size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1u) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

class Writer {
public:
    std::vector<std::uint8_t> bytes;
    template<class T> void Integer(T value) {
        using U = std::make_unsigned_t<T>;
        U v = static_cast<U>(value);
        for (std::size_t i = 0; i < sizeof(T); ++i)
            bytes.push_back(static_cast<std::uint8_t>((v >> (i * 8u)) & 0xffu));
    }
    void Float(float value) {
        std::uint32_t bits{};
        std::memcpy(&bits, &value, sizeof(bits));
        Integer(bits);
    }
    void String(const std::string& value) {
        Integer<std::uint32_t>(static_cast<std::uint32_t>(value.size()));
        bytes.insert(bytes.end(), value.begin(), value.end());
    }
};

class Reader {
public:
    explicit Reader(const std::vector<std::uint8_t>& source) : data(source) {}
    template<class T> bool Integer(T& value) {
        if (position + sizeof(T) > data.size()) return false;
        using U = std::make_unsigned_t<T>;
        U v = 0;
        for (std::size_t i = 0; i < sizeof(T); ++i)
            v |= static_cast<U>(data[position++]) << (i * 8u);
        value = static_cast<T>(v);
        return true;
    }
    bool Float(float& value) {
        std::uint32_t bits{};
        if (!Integer(bits)) return false;
        std::memcpy(&value, &bits, sizeof(value));
        return std::isfinite(value);
    }
    bool String(std::string& value) {
        std::uint32_t size{};
        if (!Integer(size) || size > MaxStringBytes || position + size > data.size()) return false;
        value.assign(reinterpret_cast<const char*>(data.data() + position), size);
        position += size;
        return value.find('\0') == std::string::npos;
    }
    bool Done() const { return position == data.size(); }
private:
    const std::vector<std::uint8_t>& data;
    std::size_t position = 0;
};

std::vector<std::uint8_t> Encode(const AudioWorkstationSession& session) {
    Writer writer;
    writer.bytes.insert(writer.bytes.end(), Magic.begin(), Magic.end());
    writer.Integer(SchemaVersion);
    writer.String(session.projectId);
    writer.String(session.sessionId);
    writer.Integer(session.sampleRate);
    writer.Integer(session.revision);
    writer.Integer<std::uint32_t>(static_cast<std::uint32_t>(session.tracks.size()));
    writer.Integer<std::uint32_t>(static_cast<std::uint32_t>(session.clips.size()));
    for (const auto& track : session.tracks) {
        writer.String(track.id);
        writer.String(track.name);
        writer.Float(track.gain);
        writer.Float(track.pan);
        writer.Integer<std::uint8_t>(track.muted ? 1 : 0);
        writer.Integer<std::uint8_t>(track.solo ? 1 : 0);
    }
    for (const auto& clip : session.clips) {
        writer.String(clip.id);
        writer.String(clip.trackId);
        writer.String(clip.sourceAssetId);
        writer.String(clip.sourceFingerprint);
        writer.String(clip.sourceUri);
        writer.Integer(clip.timelineStartFrame);
        writer.Integer(clip.sourceStartFrame);
        writer.Integer(clip.sourceSampleRate);
        writer.Integer(clip.sourceFrameRemainder);
        writer.Integer(clip.durationFrames);
        writer.Float(clip.gain);
        writer.Float(clip.pan);
        writer.Integer<std::uint8_t>(clip.muted ? 1 : 0);
    }
    writer.Integer(Crc32(writer.bytes.data(), writer.bytes.size()));
    return std::move(writer.bytes);
}

bool Decode(const std::vector<std::uint8_t>& bytes, AudioWorkstationSession& session, std::string* error) {
    if (bytes.size() < Magic.size() + sizeof(std::uint32_t) * 3 || bytes.size() > MaxFileBytes) {
        SetError(error, "Session file size is invalid.");
        return false;
    }
    if (!std::equal(Magic.begin(), Magic.end(), bytes.begin())) {
        SetError(error, "Session signature is invalid.");
        return false;
    }
    const std::size_t payloadSize = bytes.size() - sizeof(std::uint32_t);
    std::uint32_t storedCrc{};
    for (std::size_t i = 0; i < sizeof(storedCrc); ++i)
        storedCrc |= static_cast<std::uint32_t>(bytes[payloadSize + i]) << (i * 8u);
    if (Crc32(bytes.data(), payloadSize) != storedCrc) {
        SetError(error, "Session checksum mismatch; file may be truncated or corrupted.");
        return false;
    }

    std::vector<std::uint8_t> payload(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(payloadSize));
    Reader reader(payload);
    AudioWorkstationSession candidate;
    for (char expected : Magic) {
        std::uint8_t actual{};
        if (!reader.Integer(actual) || actual != static_cast<std::uint8_t>(expected)) {
            SetError(error, "Session signature is invalid.");
            return false;
        }
    }

    std::uint32_t schema{}, trackCount{}, clipCount{};
    if (!reader.Integer(schema) || (schema != 1 && schema != SchemaVersion) ||
        !reader.String(candidate.projectId) || !reader.String(candidate.sessionId) ||
        !reader.Integer(candidate.sampleRate) || !reader.Integer(candidate.revision) ||
        !reader.Integer(trackCount) || !reader.Integer(clipCount) ||
        trackCount > MaxTracks || clipCount > MaxClips) {
        SetError(error, "Session header or schema is invalid.");
        return false;
    }

    candidate.tracks.reserve(trackCount);
    candidate.clips.reserve(clipCount);
    for (std::uint32_t i = 0; i < trackCount; ++i) {
        AudioWorkstationTrack track;
        std::uint8_t muted{}, solo{};
        if (!reader.String(track.id) || !reader.String(track.name) ||
            !reader.Float(track.gain) || !reader.Float(track.pan) ||
            !reader.Integer(muted) || !reader.Integer(solo) || muted > 1 || solo > 1) {
            SetError(error, "Track record is malformed.");
            return false;
        }
        track.muted = muted != 0;
        track.solo = solo != 0;
        candidate.tracks.push_back(std::move(track));
    }
    for (std::uint32_t i = 0; i < clipCount; ++i) {
        AudioWorkstationClip clip;
        std::uint8_t muted{};
        if (!reader.String(clip.id) || !reader.String(clip.trackId) || !reader.String(clip.sourceAssetId) ||
            !reader.String(clip.sourceFingerprint) || !reader.String(clip.sourceUri) ||
            !reader.Integer(clip.timelineStartFrame) || !reader.Integer(clip.sourceStartFrame) ||
            (schema >= 2 && (!reader.Integer(clip.sourceSampleRate) || !reader.Integer(clip.sourceFrameRemainder))) ||
            !reader.Integer(clip.durationFrames) || !reader.Float(clip.gain) ||
            !reader.Float(clip.pan) || !reader.Integer(muted) || muted > 1) {
            SetError(error, "Clip record is malformed.");
            return false;
        }
        if (schema == 1) { clip.sourceSampleRate = candidate.sampleRate; clip.sourceFrameRemainder = 0; }
        clip.muted = muted != 0;
        candidate.clips.push_back(std::move(clip));
    }
    if (!reader.Done() || !candidate.IsValid(error)) {
        if (error && error->empty()) *error = "Session payload has trailing or invalid data.";
        return false;
    }
    session = std::move(candidate);
    return true;
}

bool WriteAll(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes, std::string* error) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        SetError(error, "Could not create the temporary session file.");
        return false;
    }
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.flush();
    if (!stream.good()) {
        SetError(error, "Writing the session file failed.");
        stream.close();
        std::error_code ec;
        std::filesystem::remove(path, ec);
        return false;
    }
    stream.close();
    if (!stream) {
        SetError(error, "Closing the session file failed.");
        return false;
    }
    return true;
}
} // namespace

bool AudioWorkstationSession::IsValid(std::string* error) const {
    if (!ValidId(projectId) || !ValidId(sessionId) || sampleRate < 8000 || sampleRate > 384000 ||
        tracks.size() > MaxTracks || clips.size() > MaxClips) {
        SetError(error, "Project/session identity, sample rate, or collection size is invalid.");
        return false;
    }
    std::unordered_set<std::string> trackIds, clipIds;
    for (const auto& track : tracks) {
        if (!ValidId(track.id) || track.name.size() > 1024 ||
            !ValidMix(track.gain, 0.0f, 16.0f) || !ValidMix(track.pan, -1.0f, 1.0f) ||
            !trackIds.insert(track.id).second) {
            SetError(error, "Track identity or mixer values are invalid.");
            return false;
        }
    }
    for (const auto& clip : clips) {
        std::uint64_t sourceDurationFrames = 0; std::uint32_t ignoredRemainder = 0;
        if (!ValidId(clip.id) || !trackIds.contains(clip.trackId) || (clip.sourceAssetId.empty() && !ValidProjectUri(clip.sourceUri)) ||
            clip.sourceAssetId.size() > 512 || clip.sourceFingerprint.size() > 256 ||
            clip.sourceSampleRate < 8000 || clip.sourceSampleRate > 384000 || clip.sourceFrameRemainder >= sampleRate ||
            clip.durationFrames == 0 ||
            clip.timelineStartFrame > std::numeric_limits<std::uint64_t>::max() - clip.durationFrames ||
            !ConvertAudioFrameDeltaWithRemainder(clip.durationFrames, sampleRate, clip.sourceSampleRate, clip.sourceFrameRemainder, sourceDurationFrames, ignoredRemainder) ||
            sourceDurationFrames == 0 ||
            clip.sourceStartFrame > std::numeric_limits<std::uint64_t>::max() - sourceDurationFrames ||
            !IsValidAudioFrameRange(clip.timelineStartFrame, clip.timelineStartFrame + clip.durationFrames) ||
            !IsValidAudioFrameRange(clip.sourceStartFrame, clip.sourceStartFrame + sourceDurationFrames) ||
            !ValidMix(clip.gain, 0.0f, 16.0f) || !ValidMix(clip.pan, -1.0f, 1.0f) ||
            !clipIds.insert(clip.id).second) {
            SetError(error, "Clip identity, source URI, range, or gain/pan is invalid.");
            return false;
        }
    }
    return true;
}

AudioClockPosition AudioWorkstationSession::GetTimelineClockPosition(std::uint64_t timelineFrame) const noexcept {
    return {AudioClockDomain::WorkstationTimeline, timelineFrame, sampleRate, sampleRate >= 8000 && sampleRate <= 384000};
}

bool AudioWorkstationSession::AddTrack(AudioWorkstationTrack track, std::string* error) {
    if (tracks.size() >= MaxTracks || !ValidId(track.id) || track.name.size() > 1024 ||
        !ValidMix(track.gain, 0.0f, 16.0f) || !ValidMix(track.pan, -1.0f, 1.0f)) {
        SetError(error, "Invalid track.");
        return false;
    }
    if (std::any_of(tracks.begin(), tracks.end(), [&](const auto& item) { return item.id == track.id; })) {
        SetError(error, "Track ID already exists.");
        return false;
    }
    tracks.push_back(std::move(track));
    ++revision;
    return true;
}

bool AudioWorkstationSession::AddClip(AudioWorkstationClip clip, std::string* error) {
    if (clip.sourceSampleRate == 0) clip.sourceSampleRate = sampleRate;
    std::uint64_t sourceDurationFrames = 0; std::uint32_t ignoredRemainder = 0;
    if (clips.size() >= MaxClips || !ValidId(clip.id) ||
        std::none_of(tracks.begin(), tracks.end(), [&](const auto& track) { return track.id == clip.trackId; }) ||
        !ValidProjectUri(clip.sourceUri) || clip.sourceSampleRate < 8000 || clip.sourceSampleRate > 384000 ||
        clip.sourceFrameRemainder >= sampleRate || clip.durationFrames == 0 ||
        !ConvertAudioFrameDeltaWithRemainder(clip.durationFrames, sampleRate, clip.sourceSampleRate, clip.sourceFrameRemainder, sourceDurationFrames, ignoredRemainder) || sourceDurationFrames == 0 ||
        clip.timelineStartFrame > UINT64_MAX - clip.durationFrames ||
        clip.sourceStartFrame > UINT64_MAX - sourceDurationFrames ||
        !ValidMix(clip.gain, 0.0f, 16.0f) || !ValidMix(clip.pan, -1.0f, 1.0f)) {
        SetError(error, "Invalid non-destructive clip reference or range.");
        return false;
    }
    if (std::any_of(clips.begin(), clips.end(), [&](const auto& item) { return item.id == clip.id; })) {
        SetError(error, "Clip ID already exists.");
        return false;
    }
    clips.push_back(std::move(clip));
    ++revision;
    return true;
}

bool AudioWorkstationSession::MoveClip(const std::string& id, std::uint64_t start) {
    auto it = std::find_if(clips.begin(), clips.end(), [&](const auto& clip) { return clip.id == id; });
    if (it == clips.end() || start > UINT64_MAX - it->durationFrames) return false;
    it->timelineStartFrame = start;
    ++revision;
    return true;
}

bool AudioWorkstationSession::TrimClipStart(const std::string& id, std::uint64_t start) {
    auto it = std::find_if(clips.begin(), clips.end(), [&](const auto& clip) { return clip.id == id; });
    if (it == clips.end() || start < it->timelineStartFrame ||
        start >= it->timelineStartFrame + it->durationFrames) return false;
    const auto delta = start - it->timelineStartFrame;
    std::uint64_t sourceDelta = 0; std::uint32_t sourceRemainder = 0;
    if (!ConvertAudioFrameDeltaWithRemainder(delta, sampleRate, it->sourceSampleRate, it->sourceFrameRemainder, sourceDelta, sourceRemainder) || it->sourceStartFrame > UINT64_MAX - sourceDelta) return false;
    it->timelineStartFrame = start; it->sourceStartFrame += sourceDelta;
    it->sourceFrameRemainder = sourceRemainder; it->durationFrames -= delta;
    ++revision;
    return true;
}

bool AudioWorkstationSession::TrimClipEnd(const std::string& id, std::uint64_t end) {
    auto it = std::find_if(clips.begin(), clips.end(), [&](const auto& clip) { return clip.id == id; });
    if (it == clips.end() || end <= it->timelineStartFrame ||
        end > it->timelineStartFrame + it->durationFrames) return false;
    it->durationFrames = end - it->timelineStartFrame;
    ++revision;
    return true;
}

bool AudioWorkstationSession::SplitClip(const std::string& id, std::uint64_t split,
    std::string rightId, std::string* error) {
    auto it = std::find_if(clips.begin(), clips.end(), [&](const auto& clip) { return clip.id == id; });
    if (it == clips.end() || clips.size() >= MaxClips || !ValidId(rightId) ||
        split <= it->timelineStartFrame || split >= it->timelineStartFrame + it->durationFrames ||
        std::any_of(clips.begin(), clips.end(), [&](const auto& clip) { return clip.id == rightId; })) {
        SetError(error, "Split point or new clip identity is invalid.");
        return false;
    }
    AudioWorkstationClip right = *it;
    const auto leftLength = split - it->timelineStartFrame;
    right.id = std::move(rightId);
    std::uint64_t sourceLeftLength = 0; std::uint32_t sourceRemainder = 0;
    if (!ConvertAudioFrameDeltaWithRemainder(leftLength, sampleRate, right.sourceSampleRate, right.sourceFrameRemainder, sourceLeftLength, sourceRemainder) || right.sourceStartFrame > UINT64_MAX - sourceLeftLength) return false;
    right.timelineStartFrame = split; right.sourceStartFrame += sourceLeftLength;
    right.sourceFrameRemainder = sourceRemainder; right.durationFrames -= leftLength;
    it->durationFrames = leftLength;
    clips.push_back(std::move(right));
    ++revision;
    return true;
}

bool AudioWorkstationSession::RemoveClip(const std::string& id) {
    const auto oldSize = clips.size();
    std::erase_if(clips, [&](const auto& clip) { return clip.id == id; });
    if (clips.size() == oldSize) return false;
    ++revision;
    return true;
}

bool AudioWorkstationSession::RemoveTrack(const std::string& id) {
    const auto oldSize = tracks.size();
    std::erase_if(tracks, [&](const auto& track) { return track.id == id; });
    if (tracks.size() == oldSize) return false;
    std::erase_if(clips, [&](const auto& clip) { return clip.trackId == id; });
    ++revision;
    return true;
}

std::filesystem::path AudioWorkstationSessionStore::SessionPath(const std::filesystem::path& root, const std::string& sessionId) {
    if (!ValidId(sessionId)) return {};
    return root / ".gplatform" / "audio" / "sessions" / (sessionId + ".gpaudio");
}

bool AudioWorkstationSessionStore::Save(const std::filesystem::path& root,
    const AudioWorkstationSession& session, std::string* error) {
    if (root.empty() || !session.IsValid(error)) return false;
    std::error_code ec;
    const auto destination = SessionPath(root, session.sessionId);
    if (destination.empty()) {
        SetError(error, "Audio session ID is not a safe persistent identifier.");
        return false;
    }
    std::filesystem::create_directories(destination.parent_path(), ec);
    if (ec) {
        SetError(error, "Could not create the project audio-session directory: " + ec.message());
        return false;
    }
    const auto temporary = std::filesystem::path(destination.string() + ".tmp");
    const auto backup = std::filesystem::path(destination.string() + ".bak");
    const auto bytes = Encode(session);
    if (bytes.size() > MaxFileBytes || !WriteAll(temporary, bytes, error)) return false;

    const bool hadOriginal = std::filesystem::exists(destination, ec) && !ec;
    if (hadOriginal) {
        std::filesystem::remove(backup, ec);
        ec.clear();
        std::filesystem::rename(destination, backup, ec);
        if (ec) {
            std::filesystem::remove(temporary);
            SetError(error, "Could not preserve the previous session before replacement: " + ec.message());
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
        SetError(error, "Could not publish the new session file: " + ec.message());
        return false;
    }
    // Retain the previous valid snapshot so Load can recover after later corruption.
    return true;
}

bool AudioWorkstationSessionStore::Load(const std::filesystem::path& root,
    const std::string& expectedProjectId, const std::string& sessionId,
    AudioWorkstationSession& out, std::string* error) {
    if (root.empty() || !ValidId(expectedProjectId) || !ValidId(sessionId)) {
        SetError(error, "Project root or expected project/session ID is invalid.");
        return false;
    }
    const auto primaryPath = SessionPath(root, sessionId);
    auto readCandidate = [&](const std::filesystem::path& path,
        AudioWorkstationSession& candidate, std::string& failure) {
        std::ifstream stream(path, std::ios::binary | std::ios::ate);
        if (!stream) {
            failure = "Session file cannot be opened: " + path.string();
            return false;
        }
        const auto end = stream.tellg();
        if (end < 0 || static_cast<std::uint64_t>(end) > MaxFileBytes) {
            failure = "Session file exceeds the supported size.";
            return false;
        }
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(end));
        stream.seekg(0);
        stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!stream && !bytes.empty()) {
            failure = "Reading the session file failed.";
            return false;
        }
        return Decode(bytes, candidate, &failure);
    };

    AudioWorkstationSession candidate;
    std::string primaryError;
    if (readCandidate(primaryPath, candidate, primaryError)) {
        if (candidate.projectId != expectedProjectId || candidate.sessionId != sessionId) {
            SetError(error, "Audio session belongs to a different project; refusing cross-project load.");
            return false;
        }
        out = std::move(candidate);
        return true;
    }

    AudioWorkstationSession recovered;
    std::string backupError;
    if (readCandidate(std::filesystem::path(primaryPath.string() + ".bak"), recovered, backupError) &&
        recovered.projectId == expectedProjectId && recovered.sessionId == sessionId) {
        out = std::move(recovered);
        return true;
    }
    if (error) *error = primaryError + (backupError.empty() ? std::string{} : " Recovery backup: " + backupError);
    return false;
}

} // namespace GPlatform::Audio
