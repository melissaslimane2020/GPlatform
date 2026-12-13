#pragma once

#include "GPlatform/Timeline/TimelineEngine.hpp"

#include <Windows.h>
#include <cstddef>
#include <cstdint>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace GPlatform::Media
{
    enum class DecoderStreamKind : std::uint8_t { Video, Audio };
    enum class DecoderState : std::uint8_t { Closed, Opening, Ready, EndOfStream, Failed, Stopping };

    struct DecodedSample
    {
        DecoderStreamKind kind = DecoderStreamKind::Video;
        Timeline::Tick presentationTime = 0; // Media Foundation 100-ns units.
        Timeline::Tick duration = 0;          // Media Foundation 100-ns units.
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::int32_t strideBytes = 0; // Signed RGB32 row stride; zero for audio.
        std::uint32_t sampleRate = 0;
        std::uint32_t channels = 0;
        std::uint32_t bytesPerSample = 0;
        std::vector<std::byte> data;          // RGB32 video or interleaved float32 PCM.
    };

    struct DecoderStatus
    {
        DecoderState state = DecoderState::Closed;
        std::size_t queuedSamples = 0;
        std::uint64_t samplesDecoded = 0;
        std::uint64_t samplesDropped = 0;
        std::string error;
    };

    struct DecoderConfig
    {
        DecoderStreamKind kind = DecoderStreamKind::Video;
        std::uint32_t streamIndex = UINT32_MAX; // UINT32_MAX selects the first stream of the requested media kind.
        std::size_t queueCapacity = 8;
        std::uint32_t audioOutputSampleRate = 48000;
        std::uint32_t audioOutputChannels = 2;
    };

    // One instance owns one Media Foundation source reader and one dedicated
    // MTA worker. Use separate instances for concurrent video/audio streams.
    // All timestamps remain in the MF 100-ns presentation-time domain.
    class MediaFoundationDecoder final
    {
    public:
        MediaFoundationDecoder();
        ~MediaFoundationDecoder();
        MediaFoundationDecoder(const MediaFoundationDecoder&) = delete;
        MediaFoundationDecoder& operator=(const MediaFoundationDecoder&) = delete;

        [[nodiscard]] bool Open(const std::filesystem::path& path, const DecoderConfig& config);
        void Close() noexcept;
        [[nodiscard]] bool Seek(Timeline::Tick sourcePosition);
        [[nodiscard]] bool TryPopSample(DecodedSample& sample);
        // Blocking, lossless dequeue for offline consumers. Returns false only on timeout,
        // terminal decoder state with an empty queue, or shutdown.
        [[nodiscard]] bool WaitPopSample(DecodedSample& sample, std::chrono::milliseconds timeout);
        // Clock-driven dequeue: returns the newest sample with PTS <= sourcePosition.
        // The first future sample is retained for the next clock tick.
        [[nodiscard]] bool TryGetSampleForTime(Timeline::Tick sourcePosition, DecodedSample& sample);
        [[nodiscard]] bool TryGetVideoFrameForClip(const Timeline::ActiveClip& activeClip, DecodedSample& sample);
        [[nodiscard]] bool TryPopAudioBlockForClip(const Timeline::ActiveClip& activeClip, DecodedSample& sample);
        [[nodiscard]] DecoderStatus GetStatus() const;
        [[nodiscard]] bool IsOpen() const noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}
