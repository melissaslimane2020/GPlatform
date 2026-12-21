#pragma once

#include "GPlatform/Audio/AudioEngine.hpp"
#include "GPlatform/Runtime/Internal/GameRuntime.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <utility>

namespace GPlatform::Editor
{
    // Owns the editor preview voice and makes its lifetime explicit. The voice
    // is still created and rendered by the project's single Runtime AudioEngine.
    class AudioPreviewController final
    {
    public:
        AudioPreviewController() = default;
        AudioPreviewController(const AudioPreviewController&) = delete;
        AudioPreviewController& operator=(const AudioPreviewController&) = delete;

        [[nodiscard]] bool Start(Runtime::GameRuntime& runtime, const std::string& assetGuid,
            const Audio::AudioPlaybackOptions& options = {})
        {
            (void)Stop();
            if (runtime.IsPlaying() || !runtime.InitializeAudio()) return false;
            m_voice = runtime.PlayAudioAsset(assetGuid, options);
            return static_cast<bool>(m_voice);
        }
        [[nodiscard]] bool StartFile(Runtime::GameRuntime& runtime, const std::filesystem::path& path,
            const Audio::AudioPlaybackOptions& options = {})
        {
            (void)Stop();
            if (runtime.IsPlaying() || !runtime.InitializeAudio()) return false;
            m_voice = runtime.Audio().PlayFile(path, options);
            return static_cast<bool>(m_voice);
        }
        [[nodiscard]] bool Play() noexcept { return m_voice.Play(); }
        [[nodiscard]] bool StartSource(Runtime::GameRuntime& runtime, const std::string& key,
            const std::string& assetGuid, const Audio::AudioPlaybackOptions& options = {})
        {
            if (key.empty() || runtime.IsPlaying() || !runtime.InitializeAudio()) return false;
            auto found = m_sourceVoices.find(key);
            if (found != m_sourceVoices.end())
            {
                (void)found->second.Stop();
                m_sourceVoices.erase(found);
            }
            auto voice = runtime.PlayAudioAsset(assetGuid, options);
            if (!voice) return false;
            try { m_sourceVoices.emplace(key, std::move(voice)); }
            catch (...) { return false; }
            return true;
        }
        [[nodiscard]] bool ControlSource(const std::string& key, Runtime::RuntimeAudioTransportCommand command) noexcept
        {
            const auto found = m_sourceVoices.find(key);
            if (found == m_sourceVoices.end()) return false;
            auto& voice = found->second;
            switch (command)
            {
            case Runtime::RuntimeAudioTransportCommand::Play:
            {
                std::uint64_t cursor = 0, length = 0;
                if (voice.GetCursorInPcmFrames(cursor) && voice.GetLengthInPcmFrames(length) &&
                    length != 0 && cursor >= length && !voice.IsPaused())
                    (void)voice.Stop();
                return voice.Play();
            }
            case Runtime::RuntimeAudioTransportCommand::Pause: return voice.Pause();
            case Runtime::RuntimeAudioTransportCommand::Resume: return voice.IsPaused() && voice.Play();
            case Runtime::RuntimeAudioTransportCommand::Stop: return voice.Stop();
            case Runtime::RuntimeAudioTransportCommand::Restart: return voice.Stop() && voice.Play();
            }
            return false;
        }
        [[nodiscard]] bool SeekSource(const std::string& key, std::uint64_t frame) noexcept
        {
            const auto found = m_sourceVoices.find(key);
            return found != m_sourceVoices.end() && found->second.SeekToPcmFrame(frame);
        }

        // Parameter setters address the source by its stable editor key/GUID.
        // These are the control-thread entry points used by Audio Source automation.
        [[nodiscard]] bool SetSourceVolume(const std::string& key, float volume) noexcept
        {
            const auto found = m_sourceVoices.find(key);
            return found != m_sourceVoices.end() && found->second.SetVolume(volume);
        }
        [[nodiscard]] bool SetSourcePitch(const std::string& key, float pitch) noexcept
        {
            const auto found = m_sourceVoices.find(key);
            return found != m_sourceVoices.end() && found->second.SetPitch(pitch);
        }
        [[nodiscard]] bool SetSourceSpatialBlend(const std::string& key, float blend) noexcept
        {
            const auto found = m_sourceVoices.find(key);
            return found != m_sourceVoices.end() && found->second.SetSpatialBlend(blend);
        }
        [[nodiscard]] bool SetSourcePriority(const std::string& key, float priority) noexcept
        {
            const auto found = m_sourceVoices.find(key);
            return found != m_sourceVoices.end() && found->second.SetPriority(priority);
        }
        [[nodiscard]] bool SetSourceDopplerFactor(const std::string& key, float factor) noexcept
        {
            const auto found = m_sourceVoices.find(key);
            return found != m_sourceVoices.end() && found->second.SetDopplerFactor(factor);
        }
        [[nodiscard]] bool SetSourceSpatial(const std::string& key,
            const std::array<float, 3>& position, const std::array<float, 3>& direction,
            const std::array<float, 3>& velocity) noexcept
        {
            const auto found = m_sourceVoices.find(key);
            if (found == m_sourceVoices.end()) return false;
            auto& voice = found->second;
            const bool positioned = voice.SetPosition(position);
            const bool directed = voice.SetDirection(direction);
            const bool moving = voice.SetVelocity(velocity);
            return positioned && directed && moving;
        }
        [[nodiscard]] bool RemoveSource(const std::string& key) noexcept
        {
            const auto found = m_sourceVoices.find(key);
            if (found == m_sourceVoices.end()) return false;
            const bool stopped = found->second ? found->second.Stop() : true;
            m_sourceVoices.erase(found);
            return stopped;
        }
        [[nodiscard]] bool GetSourcePlaybackState(const std::string& key, Runtime::RuntimeAudioPlaybackState& result) const noexcept
        {
            result = {};
            const auto found = m_sourceVoices.find(key);
            if (found == m_sourceVoices.end()) return false;
            const auto& voice = found->second;
            result.valid = static_cast<bool>(voice);
            if (!result.valid) return true;
            result.playing = voice.IsPlaying();
            result.paused = voice.IsPaused();
            (void)voice.GetCursorInPcmFrames(result.cursorFrames);
            (void)voice.GetLengthInPcmFrames(result.lengthFrames);
            return true;
        }
        [[nodiscard]] bool Pause() noexcept { return m_voice.Pause(); }
        [[nodiscard]] bool Resume() noexcept { return m_voice.Play(); }
        [[nodiscard]] bool Stop() noexcept
        {
            bool stopped = true;
            if (m_voice) stopped = m_voice.Stop();
            m_voice = {};
            for (auto& [key, voice] : m_sourceVoices) { (void)key; if (voice) stopped = voice.Stop() && stopped; }
            m_sourceVoices.clear();
            return stopped;
        }
        [[nodiscard]] bool Seek(std::uint64_t frame) noexcept { return m_voice.SeekToPcmFrame(frame); }
        [[nodiscard]] bool SetVolume(float volume) noexcept { return m_voice.SetVolume(volume); }
        [[nodiscard]] bool SetPitch(float pitch) noexcept { return m_voice.SetPitch(pitch); }
        [[nodiscard]] bool SetLooping(bool looping) noexcept { return m_voice.SetLooping(looping); }
        [[nodiscard]] bool IsValid() const noexcept { return static_cast<bool>(m_voice); }
        [[nodiscard]] bool IsPlaying() const noexcept { return m_voice.IsPlaying(); }
        [[nodiscard]] bool IsPaused() const noexcept { return m_voice.IsPaused(); }
        [[nodiscard]] bool GetPosition(std::uint64_t& frame) const noexcept { return m_voice.GetCursorInPcmFrames(frame); }
        [[nodiscard]] bool GetDuration(std::uint64_t& frames) const noexcept { return m_voice.GetLengthInPcmFrames(frames); }

    private:
        Audio::AudioVoice m_voice;
        std::unordered_map<std::string, Audio::AudioVoice> m_sourceVoices;
    };
}
