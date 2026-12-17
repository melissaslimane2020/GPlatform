#include "GPlatform/Timeline/TimelineSerializer.hpp"

#include <Windows.h>

#include <array>
#include <cmath>
#include <fstream>
#include <limits>
#include <string>
#include <type_traits>

namespace GPlatform::Timeline
{
    namespace
    {
        constexpr std::array<char, 8> Magic{'G','P','L','T','L','N','0','1'};
        constexpr std::uint32_t Version = 5;
        constexpr std::uint32_t MaxTracks = 256;
        constexpr std::uint32_t MaxClips = 100000;
        constexpr std::uint32_t MaxTransitions = 100000;
        constexpr std::uint32_t MaxMarkers = 100000;
        constexpr std::uint32_t MaxLanesPerClip = 8;
        constexpr std::uint32_t MaxKeysPerLane = 1000000;
        constexpr std::uint32_t MaxStringBytes = 4096;
        constexpr std::uint64_t MaxTotalKeys = 2'000'000;
        constexpr std::uintmax_t MaxFileBytes = 512ULL * 1024ULL * 1024ULL;

        template<class T>
        bool Write(std::ostream& stream, const T& value)
        {
            static_assert(std::is_trivially_copyable_v<T>);
            stream.write(reinterpret_cast<const char*>(&value), sizeof(T));
            return stream.good();
        }

        template<class T>
        bool Read(std::istream& stream, T& value)
        {
            static_assert(std::is_trivially_copyable_v<T>);
            stream.read(reinterpret_cast<char*>(&value), sizeof(T));
            return stream.good();
        }

        bool WriteString(std::ostream& stream, const std::string& value)
        {
            if (value.size() > MaxStringBytes) return false;
            const auto size = static_cast<std::uint32_t>(value.size());
            if (!Write(stream, size)) return false;
            stream.write(value.data(), static_cast<std::streamsize>(value.size()));
            return stream.good();
        }

        bool ReadString(std::istream& stream, std::string& value)
        {
            std::uint32_t size = 0;
            if (!Read(stream, size) || size > MaxStringBytes) return false;
            value.resize(size);
            if (size != 0) stream.read(value.data(), static_cast<std::streamsize>(size));
            return stream.good();
        }

        bool WriteBool(std::ostream& stream, bool value)
        {
            const std::uint8_t raw = value ? 1 : 0;
            return Write(stream, raw);
        }

        bool ReadBool(std::istream& stream, bool& value)
        {
            std::uint8_t raw = 0;
            if (!Read(stream, raw) || raw > 1) return false;
            value = raw != 0;
            return true;
        }

        template<class Enum>
        bool WriteEnum(std::ostream& stream, Enum value)
        {
            using Underlying = std::underlying_type_t<Enum>;
            return Write(stream, static_cast<Underlying>(value));
        }

        template<class Enum>
        bool ReadEnum(std::istream& stream, Enum& value, std::uint8_t maximum)
        {
            using Underlying = std::underlying_type_t<Enum>;
            Underlying raw{};
            if (!Read(stream, raw) || raw > maximum) return false;
            value = static_cast<Enum>(raw);
            return true;
        }


        bool WriteAssetReference(std::ostream& out, const Project::AssetReference& reference,
            const std::string& legacyAssetId)
        {
            const bool present = !reference.assetGuid.empty();
            if (!WriteBool(out, present)) return false;
            if (!present)
                return reference.expectedType == Project::AssetType::Unknown &&
                    reference.lastKnownRelativePath.empty() && reference.contentSha256.empty() &&
                    reference.registryNamespace.projectId.value.empty();
            if (reference.assetGuid != legacyAssetId ||
                static_cast<std::uint8_t>(reference.expectedType) >
                    static_cast<std::uint8_t>(Project::AssetType::Video) ||
                (!reference.registryNamespace.projectId.value.empty() &&
                    !reference.registryNamespace.IsValid())) return false;
            const auto encodedPath = reference.lastKnownRelativePath.generic_u8string();
            const std::string relative(reinterpret_cast<const char*>(encodedPath.data()),
                encodedPath.size());
            const auto& path = reference.lastKnownRelativePath;
            if (!path.empty())
            {
                if (path.is_absolute() || path.has_root_name() || path.has_root_directory()) return false;
                for (const auto& part : path)
                    if (part == L"." || part == L"..") return false;
            }
            if (!reference.contentSha256.empty())
            {
                if (reference.contentSha256.size() != 64) return false;
                for (const unsigned char ch : reference.contentSha256)
                    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
            }
            return WriteString(out, reference.assetGuid) &&
                WriteEnum(out, reference.expectedType) &&
                WriteString(out, relative) &&
                WriteString(out, reference.contentSha256) &&
                WriteString(out, reference.registryNamespace.projectId.value);
        }

        bool ReadAssetReference(std::istream& in, Project::AssetReference& reference,
            const std::string& legacyAssetId)
        {
            bool present = false;
            if (!ReadBool(in, present)) return false;
            if (!present) return true;
            std::string relative, projectId;
            if (!ReadString(in, reference.assetGuid) || reference.assetGuid.empty() ||
                reference.assetGuid != legacyAssetId ||
                !ReadEnum(in, reference.expectedType, static_cast<std::uint8_t>(Project::AssetType::Video)) ||
                !ReadString(in, relative) || !ReadString(in, reference.contentSha256) ||
                !ReadString(in, projectId)) return false;
            reference.lastKnownRelativePath = std::filesystem::u8path(relative);
            reference.registryNamespace.projectId.value = std::move(projectId);
            const auto& path = reference.lastKnownRelativePath;
            if ((!reference.registryNamespace.projectId.value.empty() &&
                    !reference.registryNamespace.IsValid()) ||
                (!reference.contentSha256.empty() && reference.contentSha256.size() != 64) ||
                path.is_absolute() || path.has_root_name() || path.has_root_directory()) return false;
            for (const auto& part : path)
                if (part == L"." || part == L"..") return false;
            for (const unsigned char ch : reference.contentSha256)
                if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
            return true;
        }

        constexpr std::uint32_t MaxCurvePoints = 64;
        bool WriteCurve(std::ostream& out, const ColorCurve& curve) {
            if (curve.points.size() < 2 || curve.points.size() > MaxCurvePoints) return false;
            const auto count = static_cast<std::uint32_t>(curve.points.size());
            if (!Write(out, count)) return false;
            for (const auto& point : curve.points)
                if (!Write(out, point.x) || !Write(out, point.y)) return false;
            return true;
        }
        bool ReadCurve(std::istream& in, ColorCurve& curve) {
            std::uint32_t count = 0;
            if (!Read(in, count) || count < 2 || count > MaxCurvePoints) return false;
            curve.points.resize(count);
            for (auto& point : curve.points)
                if (!Read(in, point.x) || !Read(in, point.y)) return false;
            return ColorGradingDetail::ValidCurve(curve);
        }
        bool WriteWheel(std::ostream& out, const ColorWheel& wheel) {
            for (double value : wheel.offset) if (!Write(out, value)) return false;
            return Write(out, wheel.strength);
        }
        bool ReadWheel(std::istream& in, ColorWheel& wheel) {
            for (double& value : wheel.offset) if (!Read(in, value)) return false;
            return Read(in, wheel.strength) && ColorGradingDetail::ValidWheel(wheel);
        }
        bool WriteColorCorrection(std::ostream& out, const ColorCorrectionParameters& p) {
            if (!ColorScience::Valid(p) || !Write(out, p.exposureStops) ||
                !Write(out, p.contrast) || !Write(out, p.pivot) ||
                !Write(out, p.saturation) || !Write(out, p.temperature) ||
                !Write(out, p.tint)) return false;
            for (double value : p.lift) if (!Write(out, value)) return false;
            for (double value : p.gamma) if (!Write(out, value)) return false;
            for (double value : p.gain) if (!Write(out, value)) return false;
            return WriteEnum(out, p.toneMap);
        }

        bool ReadColorCorrection(std::istream& in, ColorCorrectionParameters& p) {
            if (!Read(in, p.exposureStops) || !Read(in, p.contrast) ||
                !Read(in, p.pivot) || !Read(in, p.saturation) ||
                !Read(in, p.temperature) || !Read(in, p.tint)) return false;
            for (double& value : p.lift) if (!Read(in, value)) return false;
            for (double& value : p.gamma) if (!Read(in, value)) return false;
            for (double& value : p.gain) if (!Read(in, value)) return false;
            return ReadEnum(in, p.toneMap, static_cast<std::uint8_t>(ColorToneMap::Neutral)) &&
                ColorScience::Valid(p);
        }

        bool WriteColorGrading(std::ostream& out, const ColorGradingParameters& p) {
            if (!ColorGradingDetail::Valid(p) || !WriteCurve(out, p.master) ||
                !WriteCurve(out, p.red) || !WriteCurve(out, p.green) ||
                !WriteCurve(out, p.blue) || !WriteCurve(out, p.luma) ||
                !WriteWheel(out, p.shadows) || !WriteWheel(out, p.midtones) ||
                !WriteWheel(out, p.highlights) || !WriteString(out, p.lutReference) ||
                !Write(out, p.lutIntensity) || !WriteEnum(out, p.lutInterpolation)) return false;
            for (const auto& band : p.hueBands)
                if (!Write(out, band.centerDegrees) || !Write(out, band.widthDegrees) ||
                    !Write(out, band.hueShiftDegrees) || !Write(out, band.saturation) ||
                    !Write(out, band.luma)) return false;
            return true;
        }
        bool ReadColorGrading(std::istream& in, ColorGradingParameters& p) {
            if (!ReadCurve(in, p.master) || !ReadCurve(in, p.red) ||
                !ReadCurve(in, p.green) || !ReadCurve(in, p.blue) ||
                !ReadCurve(in, p.luma) || !ReadWheel(in, p.shadows) ||
                !ReadWheel(in, p.midtones) || !ReadWheel(in, p.highlights) ||
                !ReadString(in, p.lutReference) || !Read(in, p.lutIntensity) ||
                !ReadEnum(in, p.lutInterpolation, static_cast<std::uint8_t>(CubeInterpolation::Tetrahedral))) return false;
            for (auto& band : p.hueBands)
                if (!Read(in, band.centerDegrees) || !Read(in, band.widthDegrees) ||
                    !Read(in, band.hueShiftDegrees) || !Read(in, band.saturation) ||
                    !Read(in, band.luma)) return false;
            return ColorGradingDetail::Valid(p);
        }

        bool WriteState(std::ostream& out, const TimelineState& s)
        {
            if (s.tracks.size() > MaxTracks || s.clips.size() > MaxClips) return false;
            if (!WriteString(out, s.id) || !WriteString(out, s.name) ||
                !Write(out, s.frameRate.numerator) || !Write(out, s.frameRate.denominator) ||
                !Write(out, s.duration) || !Write(out, s.playhead) ||
                !Write(out, s.inPoint) || !Write(out, s.outPoint)) return false;

            const auto trackCount = static_cast<std::uint32_t>(s.tracks.size());
            if (!Write(out, trackCount)) return false;
            for (const auto& t : s.tracks)
            {
                if (!WriteString(out, t.id) || !WriteString(out, t.name) ||
                    !WriteEnum(out, t.type) || !Write(out, t.order) ||
                    !WriteBool(out, t.enabled) || !WriteBool(out, t.visible) ||
                    !WriteBool(out, t.locked) || !WriteBool(out, t.muted) ||
                    !WriteBool(out, t.solo) || !Write(out, t.volume) || !Write(out, t.pan))
                    return false;
            }

            const auto clipCount = static_cast<std::uint32_t>(s.clips.size());
            if (!Write(out, clipCount)) return false;
            std::uint64_t totalKeys = 0;
            for (const auto& c : s.clips)
            {
                if (c.automation.size() > MaxLanesPerClip ||
                    !WriteString(out, c.id) || !WriteString(out, c.assetId) ||
                    !WriteString(out, c.trackId) || !Write(out, c.sourceIn) ||
                    !Write(out, c.sourceOut) || !Write(out, c.timelineStart) ||
                    !Write(out, c.playbackRate) || !WriteBool(out, c.enabled) ||
                    !WriteAssetReference(out, c.assetReference, c.assetId))
                    return false;
                const auto laneCount = static_cast<std::uint32_t>(c.automation.size());
                if (!Write(out, laneCount)) return false;
                for (const auto& lane : c.automation)
                {
                    if (lane.keys.size() > MaxKeysPerLane ||
                        totalKeys + lane.keys.size() > MaxTotalKeys ||
                        !WriteEnum(out, lane.property)) return false;
                    totalKeys += lane.keys.size();
                    const auto keyCount = static_cast<std::uint32_t>(lane.keys.size());
                    if (!Write(out, keyCount)) return false;
                    for (const auto& key : lane.keys)
                        if (!Write(out, key.position) || !Write(out, key.value) ||
                            !WriteEnum(out, key.interpolation)) return false;
                }
                if (!WriteColorCorrection(out, c.colorCorrection) ||
                    !WriteColorGrading(out, c.colorGrading)) return false;
            }
            if (s.transitions.size() > MaxTransitions) return false;
            const auto transitionCount = static_cast<std::uint32_t>(s.transitions.size());
            if (!Write(out, transitionCount)) return false;
            for (const auto& transition : s.transitions)
                if (!WriteString(out, transition.id) || !WriteString(out, transition.outgoingClipId) ||
                    !WriteString(out, transition.incomingClipId) || !Write(out, transition.timelineStart) ||
                    !Write(out, transition.duration) || !WriteEnum(out, transition.type)) return false;
            if (s.markers.size() > MaxMarkers) return false;
            const auto markerCount = static_cast<std::uint32_t>(s.markers.size());
            if (!Write(out, markerCount)) return false;
            for (const auto& marker : s.markers)
                if (!WriteString(out, marker.id) || !WriteString(out, marker.name) ||
                    !Write(out, marker.position) || !Write(out, marker.duration)) return false;
            return out.good();
        }

        bool ReadState(std::istream& in, TimelineState& s, std::uint32_t version)
        {
            if (!ReadString(in, s.id) || !ReadString(in, s.name) || s.name.size() > 256 ||
                !Read(in, s.frameRate.numerator) || !Read(in, s.frameRate.denominator) ||
                !Read(in, s.duration) || !Read(in, s.playhead) ||
                !Read(in, s.inPoint) || !Read(in, s.outPoint)) return false;

            std::uint32_t count = 0;
            if (!Read(in, count) || count > MaxTracks) return false;
            s.tracks.resize(count);
            for (auto& t : s.tracks)
            {
                if (!ReadString(in, t.id) || !ReadString(in, t.name) || t.name.size() > 128 ||
                    !ReadEnum(in, t.type, static_cast<std::uint8_t>(TrackType::Adjustment)) ||
                    !Read(in, t.order) || !ReadBool(in, t.enabled) || !ReadBool(in, t.visible) ||
                    !ReadBool(in, t.locked) || !ReadBool(in, t.muted) || !ReadBool(in, t.solo) ||
                    !Read(in, t.volume) || !Read(in, t.pan)) return false;
            }

            if (!Read(in, count) || count > MaxClips) return false;
            s.clips.resize(count);
            std::uint64_t totalKeys = 0;
            for (auto& c : s.clips)
            {
                if (!ReadString(in, c.id) || !ReadString(in, c.assetId) || c.assetId.size() > 1024 ||
                    !ReadString(in, c.trackId) || !Read(in, c.sourceIn) ||
                    !Read(in, c.sourceOut) || !Read(in, c.timelineStart) ||
                    !Read(in, c.playbackRate) || !ReadBool(in, c.enabled)) return false;
                if (version >= 5 && !ReadAssetReference(in, c.assetReference, c.assetId)) return false;
                std::uint32_t laneCount = 0;
                if (!Read(in, laneCount) || laneCount > MaxLanesPerClip) return false;
                c.automation.resize(laneCount);
                for (auto& lane : c.automation)
                {
                    if (!ReadEnum(in, lane.property, static_cast<std::uint8_t>(ClipProperty::AudioFadeOut)))
                        return false;
                    std::uint32_t keyCount = 0;
                    if (!Read(in, keyCount) || keyCount > MaxKeysPerLane ||
                        totalKeys + keyCount > MaxTotalKeys) return false;
                    totalKeys += keyCount;
                    lane.keys.resize(keyCount);
                    for (auto& key : lane.keys)
                    {
                        if (!Read(in, key.position) || !Read(in, key.value) ||
                            !ReadEnum(in, key.interpolation, static_cast<std::uint8_t>(Interpolation::EaseInOut)))
                            return false;
                    }
                    if (!lane.NormalizeAndValidate()) return false;
                }
                if (version >= 3 && (!ReadColorCorrection(in, c.colorCorrection) ||
                    !ReadColorGrading(in, c.colorGrading))) return false;
                const auto clipDuration = c.Duration();
                if (!clipDuration) return false;
                for (const auto& lane : c.automation)
                    for (const auto& key : lane.keys)
                        if (key.position > *clipDuration) return false;
            }
            if (version >= 2)
            {
                if (!Read(in, count) || count > MaxTransitions) return false;
                s.transitions.resize(count);
                for (auto& transition : s.transitions)
                    if (!ReadString(in, transition.id) || !ReadString(in, transition.outgoingClipId) ||
                        !ReadString(in, transition.incomingClipId) || !Read(in, transition.timelineStart) ||
                        !Read(in, transition.duration) || !ReadEnum(in, transition.type, static_cast<std::uint8_t>(TimelineTransitionType::LumaFade)))
                        return false;
            }
            if (version >= 4)
            {
                if (!Read(in, count) || count > MaxMarkers) return false;
                s.markers.resize(count);
                for (auto& marker : s.markers)
                    if (!ReadString(in, marker.id) || !ReadString(in, marker.name) ||
                        !Read(in, marker.position) || !Read(in, marker.duration)) return false;
            }
            return in.good();
        }
    }

    bool TimelineSerializer::Save(const TimelineEngine& timeline,
        const std::filesystem::path& path) noexcept
    {
        try
        {
            if (path.empty()) return false;
            const auto parent = path.parent_path();
            std::error_code error;
            if (!parent.empty()) std::filesystem::create_directories(parent, error);
            if (error) return false;

            auto temporary = path;
            temporary += L".tmp";
            {
                std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
                if (!out) return false;
                const auto state = timeline.Snapshot();
                if (!Write(out, Magic) || !Write(out, Version) || !WriteState(out, state))
                {
                    out.close();
                    std::filesystem::remove(temporary, error);
                    return false;
                }
                out.flush();
                if (!out.good())
                {
                    out.close();
                    std::filesystem::remove(temporary, error);
                    return false;
                }
            }
            if (!MoveFileExW(temporary.c_str(), path.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                std::filesystem::remove(temporary, error);
                return false;
            }
            return true;
        }
        catch (...) { return false; }
    }

    bool TimelineSerializer::Load(TimelineEngine& timeline,
        const std::filesystem::path& path) noexcept
    {
        try
        {
            std::error_code fileError;
            const auto fileBytes = std::filesystem::file_size(path, fileError);
            if (fileError || fileBytes > MaxFileBytes) return false;
            std::ifstream in(path, std::ios::binary);
            if (!in) return false;
            std::array<char, 8> magic{};
            std::uint32_t version = 0;
            if (!Read(in, magic) || magic != Magic || !Read(in, version) || version < 1 || version > Version)
                return false;
            TimelineState candidate;
            if (!ReadState(in, candidate, version)) return false;
            if (in.peek() != std::char_traits<char>::eof()) return false;
            return timeline.ReplaceState(std::move(candidate));
        }
        catch (...) { return false; }
    }
}
