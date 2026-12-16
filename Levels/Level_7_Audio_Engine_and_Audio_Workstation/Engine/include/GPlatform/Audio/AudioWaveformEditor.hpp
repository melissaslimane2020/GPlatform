#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace GPlatform::Audio
{
    struct AudioFrameSelection
    {
        std::size_t begin = 0;
        std::size_t end = 0; // exclusive
        [[nodiscard]] bool ValidFor(std::size_t frames) const noexcept
        { return begin < end && end <= frames; }
        [[nodiscard]] std::size_t Length() const noexcept { return end > begin ? end - begin : 0; }
    };

    // Destructive PCM editor model. All edits are performed on decoded interleaved
    // float samples on the editor/control thread; no operation runs in the audio callback.
    class AudioWaveformEditor final
    {
    public:
        [[nodiscard]] bool Load(std::span<const float> pcm, std::uint32_t sampleRate,
            std::uint32_t channels)
        {
            if (pcm.empty() || sampleRate == 0 || channels == 0 || channels > 8 ||
                pcm.size() % channels != 0) return false;
            for (float sample : pcm) if (!std::isfinite(sample)) return false;
            m_samples.assign(pcm.begin(), pcm.end());
            m_sampleRate = sampleRate;
            m_channels = channels;
            m_selection = {};
            m_clipboard.clear();
            m_undo.clear(); m_redo.clear(); m_undoBytes = m_redoBytes = 0;
            m_saved = true;
            m_savedHash = HashSamples(m_samples);
            return true;
        }

        void Clear() noexcept
        {
            m_samples.clear(); m_clipboard.clear(); m_undo.clear(); m_redo.clear(); m_undoBytes = m_redoBytes = 0;
            m_sampleRate = 0; m_channels = 0; m_selection = {}; m_saved = true; m_savedHash = 0;
        }
        [[nodiscard]] bool Empty() const noexcept { return m_samples.empty(); }
        [[nodiscard]] std::size_t FrameCount() const noexcept
        { return m_channels ? m_samples.size() / m_channels : 0; }
        [[nodiscard]] std::uint32_t SampleRate() const noexcept { return m_sampleRate; }
        [[nodiscard]] std::uint32_t ChannelCount() const noexcept { return m_channels; }
        [[nodiscard]] std::span<const float> Samples() const noexcept { return m_samples; }
        [[nodiscard]] AudioFrameSelection Selection() const noexcept { return m_selection; }
        [[nodiscard]] bool IsDirty() const noexcept { return HashSamples(m_samples) != m_savedHash; }
        void SetSelection(AudioFrameSelection selection) noexcept
        { m_selection = selection.ValidFor(FrameCount()) ? selection : AudioFrameSelection{}; }

        // Restore an exact editor snapshot for the shared project-level audio history.
        // This is a control-thread operation and deliberately clears the legacy local stacks.
        [[nodiscard]] bool RestoreSnapshot(std::span<const float> pcm,
            AudioFrameSelection selection, bool saved = false)
        {
            if (pcm.empty() || m_channels == 0 || pcm.size() % m_channels != 0) return false;
            for (float sample : pcm) if (!std::isfinite(sample)) return false;
            m_samples.assign(pcm.begin(), pcm.end());
            m_selection = selection.ValidFor(FrameCount()) ? selection : AudioFrameSelection{};
            m_undo.clear(); m_redo.clear(); m_undoBytes = m_redoBytes = 0;
            m_saved = saved;
            if (saved) m_savedHash = HashSamples(m_samples);
            return true;
        }

        void ClearLocalHistory() noexcept
        { m_undo.clear(); m_redo.clear(); m_undoBytes = m_redoBytes = 0; }

        [[nodiscard]] bool UndoAvailable() const noexcept { return !m_undo.empty(); }
        [[nodiscard]] bool RedoAvailable() const noexcept { return !m_redo.empty(); }
        [[nodiscard]] bool Undo()
        {
            if (m_undo.empty()) return false;
            if(!PushHistory(m_redo,m_redoBytes,m_samples)){m_redo.clear();m_redoBytes=0;}
            m_undoBytes -= m_undo.back().size() * sizeof(float);
            m_samples = std::move(m_undo.back()); m_undo.pop_back();
            ClampSelection(); m_saved = false; return true;
        }
        [[nodiscard]] bool Redo()
        {
            if (m_redo.empty()) return false;
            if(!PushHistory(m_undo,m_undoBytes,m_samples)){m_undo.clear();m_undoBytes=0;}
            m_redoBytes -= m_redo.back().size() * sizeof(float);
            m_samples = std::move(m_redo.back()); m_redo.pop_back();
            ClampSelection(); m_saved = false; return true;
        }

        [[nodiscard]] bool TrimToSelection()
        {
            if (!m_selection.ValidFor(FrameCount())) return false;
            return CommitRange(m_selection.begin, m_selection.end, true);
        }
        [[nodiscard]] bool DeleteSelection()
        {
            if (!m_selection.ValidFor(FrameCount())) return false;
            return CommitRange(m_selection.begin, m_selection.end, false);
        }
        [[nodiscard]] bool CopySelection()
        {
            if (!m_selection.ValidFor(FrameCount())) return false;
            const auto first = m_samples.begin() + static_cast<std::ptrdiff_t>(m_selection.begin * m_channels);
            const auto last = m_samples.begin() + static_cast<std::ptrdiff_t>(m_selection.end * m_channels);
            m_clipboard.assign(first, last); return true;
        }
        [[nodiscard]] bool CutSelection()
        { return CopySelection() && DeleteSelection(); }
        [[nodiscard]] bool PasteAtSelectionStart()
        {
            if (m_clipboard.empty() || m_channels == 0 || m_clipboard.size() % m_channels) return false;
            const std::size_t frame = m_selection.ValidFor(FrameCount()) ? m_selection.begin : FrameCount();
            if (m_clipboard.size() > m_samples.max_size() - m_samples.size()) return false;
            auto candidate = m_samples;
            const auto offset = candidate.begin() + static_cast<std::ptrdiff_t>(frame * m_channels);
            candidate.insert(offset, m_clipboard.begin(), m_clipboard.end());
            return Commit(std::move(candidate), {frame, frame + m_clipboard.size() / m_channels});
        }
        [[nodiscard]] bool ReverseSelection()
        {
            if (!m_selection.ValidFor(FrameCount())) return false;
            auto candidate = m_samples;
            for (std::size_t left = m_selection.begin, right = m_selection.end - 1; left < right; ++left, --right)
                for (std::uint32_t ch = 0; ch < m_channels; ++ch)
                    std::swap(candidate[left * m_channels + ch], candidate[right * m_channels + ch]);
            return Commit(std::move(candidate), m_selection);
        }
        [[nodiscard]] bool FadeSelection(bool fadeIn)
        {
            if (!m_selection.ValidFor(FrameCount())) return false;
            auto candidate = m_samples;
            const auto count = m_selection.Length();
            if (count == 1) {
                for (std::uint32_t ch = 0; ch < m_channels; ++ch)
                    candidate[m_selection.begin * m_channels + ch] = 0.0f;
            } else {
                for (std::size_t i = 0; i < count; ++i) {
                    const float gain = fadeIn ? static_cast<float>(i) / static_cast<float>(count - 1)
                        : 1.0f - static_cast<float>(i) / static_cast<float>(count - 1);
                    for (std::uint32_t ch = 0; ch < m_channels; ++ch)
                        candidate[(m_selection.begin + i) * m_channels + ch] *= gain;
                }
            }
            return Commit(std::move(candidate), m_selection);
        }
        [[nodiscard]] bool NormalizeSelection(float targetPeak = 0.999f)
        {
            if (!m_selection.ValidFor(FrameCount()) || !std::isfinite(targetPeak) ||
                targetPeak <= 0.0f || targetPeak > 1.0f) return false;
            float peak = 0.0f;
            for (std::size_t frame = m_selection.begin; frame < m_selection.end; ++frame)
                for (std::uint32_t ch = 0; ch < m_channels; ++ch)
                    peak = (std::max)(peak, std::abs(m_samples[frame * m_channels + ch]));
            if (!(peak > 0.0f)) return false;
            const float gain = targetPeak / peak;
            auto candidate = m_samples;
            for (std::size_t frame = m_selection.begin; frame < m_selection.end; ++frame)
                for (std::uint32_t ch = 0; ch < m_channels; ++ch)
                    candidate[frame * m_channels + ch] *= gain;
            return Commit(std::move(candidate), m_selection);
        }
        [[nodiscard]] bool SplitSelection(std::vector<float>& selectedClip)
        {
            if (!m_selection.ValidFor(FrameCount())) return false;
            const auto first = m_samples.begin() + static_cast<std::ptrdiff_t>(m_selection.begin * m_channels);
            const auto last = m_samples.begin() + static_cast<std::ptrdiff_t>(m_selection.end * m_channels);
            selectedClip.assign(first, last);
            return true;
        }

        // Writes a new PCM16 WAV file via a sibling temporary file and atomic rename.
        // Existing destinations are rejected so a failed save can never destroy the source.
        [[nodiscard]] bool SaveWavNew(const std::filesystem::path& destination,
            std::string* errorMessage = nullptr, bool markSaved = true)
        {
            auto fail = [&](const char* message) { if (errorMessage) *errorMessage = message; return false; };
            if (Empty() || m_sampleRate == 0 || m_channels == 0 || m_channels > 8)
                return fail("No valid PCM data to save.");
            if (destination.empty() || std::filesystem::exists(destination))
                return fail("Destination must be a new file; the source is never overwritten.");
            const std::uint64_t dataBytes64 = static_cast<std::uint64_t>(m_samples.size()) * 2u;
            if (dataBytes64 > std::numeric_limits<std::uint32_t>::max() - 36u)
                return fail("WAV exceeds the RIFF size limit.");
            const auto dataBytes = static_cast<std::uint32_t>(dataBytes64);
            const std::uint64_t byteRate = static_cast<std::uint64_t>(m_sampleRate) * m_channels * 2u;
            if (byteRate > std::numeric_limits<std::uint32_t>::max())
                return fail("WAV byte rate exceeds the format limit.");
            auto temporary = destination;
            temporary += ".gplatform-tmp";
            if (std::filesystem::exists(temporary)) return fail("Temporary save file already exists.");
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            if (!out) return fail("Could not create temporary WAV file.");
            auto u16 = [&](std::uint16_t v) { out.put(static_cast<char>(v)); out.put(static_cast<char>(v >> 8)); };
            auto u32 = [&](std::uint32_t v) { out.put(static_cast<char>(v)); out.put(static_cast<char>(v >> 8)); out.put(static_cast<char>(v >> 16)); out.put(static_cast<char>(v >> 24)); };
            out.write("RIFF", 4); u32(36u + dataBytes); out.write("WAVEfmt ", 8); u32(16);
            u16(1); u16(static_cast<std::uint16_t>(m_channels)); u32(m_sampleRate);
            u32(static_cast<std::uint32_t>(byteRate)); u16(static_cast<std::uint16_t>(m_channels * 2)); u16(16);
            out.write("data", 4); u32(dataBytes);
            for (float sample : m_samples) {
                const float clamped = (std::max)(-1.0f, (std::min)(1.0f, sample));
                const auto value = static_cast<std::int16_t>(std::lround(clamped < 0.0f ? clamped * 32768.0f : clamped * 32767.0f));
                u16(static_cast<std::uint16_t>(value));
            }
            out.flush();
            if (!out) { out.close(); std::error_code ec; std::filesystem::remove(temporary, ec); return fail("Writing WAV data failed."); }
            out.close();
            std::error_code ec;
            std::filesystem::rename(temporary, destination, ec);
            if (ec) { std::filesystem::remove(temporary, ec); return fail("Could not atomically publish the WAV file."); }
            if (markSaved) { m_saved = true; m_savedHash = HashSamples(m_samples); }
            return true;
        }

    private:
        static constexpr std::size_t MaxHistoryEntries = 64;
        static constexpr std::size_t MaxHistoryBytes = 128u * 1024u * 1024u;
        std::vector<float> m_samples, m_clipboard;
        std::vector<std::vector<float>> m_undo, m_redo;
        std::size_t m_undoBytes = 0, m_redoBytes = 0;
        std::uint32_t m_sampleRate = 0, m_channels = 0;
        AudioFrameSelection m_selection{};
        bool m_saved = true;
        std::uint64_t m_savedHash = 0;

        static std::uint64_t HashSamples(const std::vector<float>& samples) noexcept
        {
            std::uint64_t hash = 1469598103934665603ull;
            const auto* bytes = reinterpret_cast<const unsigned char*>(samples.data());
            const std::size_t count = samples.size() * sizeof(float);
            for (std::size_t i = 0; i < count; ++i) { hash ^= bytes[i]; hash *= 1099511628211ull; }
            hash ^= static_cast<std::uint64_t>(samples.size());
            return hash;
        }

        static bool PushHistory(std::vector<std::vector<float>>& history, std::size_t& bytes,
            const std::vector<float>& snapshot)
        {
            const std::size_t snapshotBytes = snapshot.size() * sizeof(float);
            if (snapshotBytes > MaxHistoryBytes) return false;
            while (!history.empty() && (history.size() >= MaxHistoryEntries || bytes > MaxHistoryBytes - snapshotBytes)) {
                bytes -= history.front().size() * sizeof(float);
                history.erase(history.begin());
            }
            history.push_back(snapshot);
            bytes += snapshotBytes;
            return true;
        }

        void ClampSelection() noexcept
        {
            const auto frames = FrameCount();
            if (m_selection.begin > frames) m_selection = {};
            else if (m_selection.end > frames) m_selection.end = frames;
            if (!m_selection.ValidFor(frames)) m_selection = {};
        }
        [[nodiscard]] bool Commit(std::vector<float>&& candidate, AudioFrameSelection selection)
        {
            if (candidate.empty() || candidate.size() % m_channels != 0) return false;
            for (float sample : candidate) if (!std::isfinite(sample)) return false;
            if(!PushHistory(m_undo,m_undoBytes,m_samples)){m_undo.clear();m_undoBytes=0;}
            m_samples = std::move(candidate);
            m_redo.clear(); m_redoBytes = 0;
            m_selection = selection.ValidFor(FrameCount()) ? selection : AudioFrameSelection{};
            m_saved = false;
            return true;
        }
        [[nodiscard]] bool CommitRange(std::size_t begin, std::size_t end, bool keepRange)
        {
            std::vector<float> candidate;
            const auto first = m_samples.begin() + static_cast<std::ptrdiff_t>(begin * m_channels);
            const auto last = m_samples.begin() + static_cast<std::ptrdiff_t>(end * m_channels);
            if (keepRange) candidate.assign(first, last);
            else {
                candidate.reserve(m_samples.size() - static_cast<std::size_t>(end - begin) * m_channels);
                candidate.insert(candidate.end(), m_samples.begin(), first);
                candidate.insert(candidate.end(), last, m_samples.end());
            }
            if (candidate.empty()) return false;
            return Commit(std::move(candidate), {});
        }
    };
}
