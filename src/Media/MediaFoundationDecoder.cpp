#include "GPlatform/Media/MediaFoundationDecoder.hpp"

#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wrl/client.h>

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <deque>
#include <limits>
#include <mutex>
#include <thread>
#include <utility>

namespace GPlatform::Media
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        struct WorkerComScope final
        {
            HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            bool uninitialize = SUCCEEDED(result);
            ~WorkerComScope() { if (uninitialize) CoUninitialize(); }
            [[nodiscard]] bool Usable() const noexcept { return SUCCEEDED(result) || result == RPC_E_CHANGED_MODE; }
        };

        [[nodiscard]] bool ConfigureOutput(IMFSourceReader* reader, DWORD stream,
            const DecoderConfig& config, DecodedSample& format, std::string& error)
        {
            ComPtr<IMFMediaType> nativeType;
            HRESULT hr = reader->GetNativeMediaType(stream, 0, &nativeType);
            if (FAILED(hr)) { error = "Media Foundation could not read the selected stream format."; return false; }

            GUID majorType{};
            if (FAILED(nativeType->GetGUID(MF_MT_MAJOR_TYPE, &majorType)) ||
                (config.kind == DecoderStreamKind::Video && majorType != MFMediaType_Video) ||
                (config.kind == DecoderStreamKind::Audio && majorType != MFMediaType_Audio))
            {
                error = "The selected Media Foundation stream does not match the requested decoder kind.";
                return false;
            }

            ComPtr<IMFMediaType> outputType;
            hr = MFCreateMediaType(&outputType);
            if (FAILED(hr) || FAILED(outputType->SetGUID(MF_MT_MAJOR_TYPE, majorType)))
            {
                error = "Could not create the Media Foundation output media type.";
                return false;
            }

            if (config.kind == DecoderStreamKind::Video)
            {
                UINT32 width = 0, height = 0;
                if (FAILED(MFGetAttributeSize(nativeType.Get(), MF_MT_FRAME_SIZE, &width, &height)) ||
                    width == 0 || height == 0 || width > 16384 || height > 16384)
                {
                    error = "The selected video stream has invalid dimensions.";
                    return false;
                }
                if (FAILED(outputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32)) ||
                    FAILED(outputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive)) ||
                    FAILED(MFSetAttributeSize(outputType.Get(), MF_MT_FRAME_SIZE, width, height)) ||
                    FAILED(outputType->SetUINT32(MF_MT_DEFAULT_STRIDE, width * 4U)))
                {
                    error = "Could not configure RGB32 video output.";
                    return false;
                }
                UINT32 numerator = 0, denominator = 0;
                if (SUCCEEDED(MFGetAttributeRatio(nativeType.Get(), MF_MT_FRAME_RATE, &numerator, &denominator)) &&
                    numerator && denominator)
                    (void)MFSetAttributeRatio(outputType.Get(), MF_MT_FRAME_RATE, numerator, denominator);
                format.width = width;
                format.height = height;
                format.strideBytes = static_cast<std::int32_t>(width * 4U);
                format.bytesPerSample = 4;
            }
            else
            {
                UINT32 nativeRate = 0, nativeChannels = 0;
                if (FAILED(nativeType->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &nativeRate)) ||
                    FAILED(nativeType->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &nativeChannels)) ||
                    nativeRate == 0 || nativeChannels == 0)
                {
                    error = "The selected audio stream has invalid sample-rate or channel metadata.";
                    return false;
                }
                const UINT32 rate = config.audioOutputSampleRate ? config.audioOutputSampleRate : nativeRate;
                const UINT32 channels = config.audioOutputChannels ? config.audioOutputChannels : nativeChannels;
                if (rate < 8000 || rate > 384000 || channels == 0 || channels > 8)
                {
                    error = "The requested float PCM output format is outside supported limits.";
                    return false;
                }
                const UINT32 blockAlign = channels * static_cast<UINT32>(sizeof(float));
                if (FAILED(outputType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float)) ||
                    FAILED(outputType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate)) ||
                    FAILED(outputType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, channels)) ||
                    FAILED(outputType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 32)) ||
                    FAILED(outputType->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, blockAlign)) ||
                    FAILED(outputType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate * blockAlign)) ||
                    FAILED(outputType->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE)))
                {
                    error = "Could not configure interleaved float32 PCM output.";
                    return false;
                }
                format.sampleRate = rate;
                format.channels = channels;
                format.bytesPerSample = sizeof(float);
            }

            hr = reader->SetCurrentMediaType(stream, nullptr, outputType.Get());
            if (FAILED(hr))
            {
                error = "Media Foundation rejected the requested decoded output format.";
                return false;
            }
            return true;
        }

        [[nodiscard]] bool CopySample(IMFSample* sample, const DecodedSample& format,
            DecodedSample& output, std::string& error)
        {
            LONGLONG pts = 0;
            if (FAILED(sample->GetSampleTime(&pts)) || pts < 0)
            {
                error = "Decoded sample did not contain a valid presentation timestamp.";
                return false;
            }
            LONGLONG duration = 0;
            if (FAILED(sample->GetSampleDuration(&duration)) || duration < 0) duration = 0;

            ComPtr<IMFMediaBuffer> buffer;
            HRESULT hr = sample->ConvertToContiguousBuffer(&buffer);
            if (FAILED(hr) || !buffer) { error = "Could not obtain the decoded sample buffer."; return false; }

            BYTE* bytes = nullptr;
            DWORD maxLength = 0, currentLength = 0;
            hr = buffer->Lock(&bytes, &maxLength, &currentLength);
            (void)maxLength;
            if (FAILED(hr) || !bytes) { error = "Could not lock the decoded sample buffer."; return false; }

            bool valid = currentLength > 0 && currentLength <= 512U * 1024U * 1024U;
            if (valid && format.kind == DecoderStreamKind::Video)
            {
                const std::uint64_t rowBytes = static_cast<std::uint64_t>(format.width) * 4U;
                const std::uint64_t expected = rowBytes * format.height;
                valid = expected <= std::numeric_limits<DWORD>::max() && currentLength >= expected &&
                    format.strideBytes != 0 && static_cast<std::uint64_t>(std::abs(format.strideBytes)) >= rowBytes;
            }
            if (valid && format.kind == DecoderStreamKind::Audio)
                valid = currentLength % (format.channels * sizeof(float)) == 0;

            if (valid)
            {
                try
                {
                    output = format;
                    output.presentationTime = static_cast<Timeline::Tick>(pts);
                    output.duration = static_cast<Timeline::Tick>(duration);
                    output.data.resize(currentLength);
                    std::memcpy(output.data.data(), bytes, currentLength);
                }
                catch (...) { valid = false; }
            }
            (void)buffer->Unlock();
            if (!valid) error = "Decoded sample buffer has an invalid size or could not be allocated.";
            return valid;
        }
    }

    struct MediaFoundationDecoder::Impl
    {
        mutable std::mutex mutex;
        std::condition_variable changed;
        std::deque<DecodedSample> queue;
        std::optional<DecodedSample> pendingFutureSample;
        std::thread worker;
        std::filesystem::path path;
        DecoderConfig config{};
        DecoderState state = DecoderState::Closed;
        std::string error;
        std::optional<Timeline::Tick> requestedSeek;
        std::uint64_t decoded = 0;
        std::uint64_t dropped = 0;
        bool stopRequested = false;
        bool openCompleted = false;
        bool openSucceeded = false;

        void Run()
        {
            WorkerComScope com;
            HRESULT mfResult = com.Usable() ? MFStartup(MF_VERSION, MFSTARTUP_FULL) : E_FAIL;
            const bool mfStarted = SUCCEEDED(mfResult);
            ComPtr<IMFSourceReader> reader;
            DWORD stream = config.streamIndex;
            DecodedSample format{};
            format.kind = config.kind;
            std::string failure;

            if (SUCCEEDED(mfResult))
            {
                mfResult = MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader);
                if (SUCCEEDED(mfResult))
                {
                    if (stream == UINT32_MAX)
                        stream = config.kind == DecoderStreamKind::Video ?
                            MF_SOURCE_READER_FIRST_VIDEO_STREAM : MF_SOURCE_READER_FIRST_AUDIO_STREAM;
                    (void)reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
                    mfResult = reader->SetStreamSelection(stream, TRUE);
                    if (SUCCEEDED(mfResult) && !ConfigureOutput(reader.Get(), stream, config, format, failure))
                        mfResult = MF_E_INVALIDMEDIATYPE;
                }
            }

            {
                std::lock_guard lock(mutex);
                openCompleted = true;
                openSucceeded = SUCCEEDED(mfResult);
                if (openSucceeded) state = DecoderState::Ready;
                else { state = DecoderState::Failed; error = failure.empty() ?
                    "Media Foundation failed to open or initialize the selected stream." : failure; }
            }
            changed.notify_all();
            if (FAILED(mfResult))
            {
                reader.Reset();
                if (mfStarted) (void)MFShutdown();
                return;
            }

            bool endOfStream = false;
            for (;;)
            {
                std::optional<Timeline::Tick> seek;
                {
                    std::unique_lock lock(mutex);
                    changed.wait(lock, [&] {
                        return stopRequested || requestedSeek.has_value() ||
                            (!endOfStream && queue.size() < config.queueCapacity);
                    });
                    if (stopRequested) break;
                    seek = requestedSeek;
                    requestedSeek.reset();
                    if (seek) { queue.clear(); pendingFutureSample.reset(); state = DecoderState::Ready; endOfStream = false; }
                }

                if (seek)
                {
                    PROPVARIANT position;
                    PropVariantInit(&position);
                    position.vt = VT_I8;
                    position.hVal.QuadPart = *seek;
                    const HRESULT seekResult = reader->SetCurrentPosition(GUID_NULL, position);
                    PropVariantClear(&position);
                    (void)reader->Flush(stream);
                    if (FAILED(seekResult))
                    {
                        std::lock_guard lock(mutex);
                        state = DecoderState::Failed;
                        error = "Media Foundation could not seek to the requested source timestamp.";
                        changed.notify_all();
                        break;
                    }
                    continue;
                }

                DWORD actualStream = 0, flags = 0;
                LONGLONG timestamp = 0;
                ComPtr<IMFSample> sample;
                const HRESULT readResult = reader->ReadSample(stream, 0, &actualStream, &flags, &timestamp, &sample);
                (void)actualStream;
                (void)timestamp;
                if (FAILED(readResult))
                {
                    std::lock_guard lock(mutex);
                    state = DecoderState::Failed;
                    error = "Media Foundation ReadSample failed for the selected stream.";
                    changed.notify_all();
                    break;
                }
                if (flags & MF_SOURCE_READERF_ERROR)
                {
                    std::lock_guard lock(mutex);
                    state = DecoderState::Failed;
                    error = "Media Foundation reported a source-reader stream error.";
                    changed.notify_all();
                    break;
                }
                if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
                {
                    std::lock_guard lock(mutex);
                    state = DecoderState::EndOfStream;
                    endOfStream = true;
                    changed.notify_all();
                    continue;
                }
                if (sample)
                {
                    DecodedSample decodedSample;
                    if (!CopySample(sample.Get(), format, decodedSample, failure))
                    {
                        std::lock_guard lock(mutex);
                        state = DecoderState::Failed;
                        error = std::move(failure);
                        changed.notify_all();
                        break;
                    }
                    bool interrupted = false;
                    {
                        std::unique_lock lock(mutex);
                        // Preserve the decoded sample under backpressure. Never discard
                        // media merely because the bounded queue is temporarily full.
                        changed.wait(lock, [&] {
                            return stopRequested || queue.size() < config.queueCapacity;
                        });
                        if (stopRequested) interrupted = true;
                        else
                        {
                            queue.push_back(std::move(decodedSample));
                            ++decoded;
                        }
                    }
                    changed.notify_all();
                    if (interrupted) break;
                }
                else if (flags & MF_SOURCE_READERF_STREAMTICK)
                {
                    // Stream ticks have no media payload; the next decoded sample retains its own PTS.
                    continue;
                }
            }

            reader.Reset();
            MFShutdown();
            {
                std::lock_guard lock(mutex);
                if (state != DecoderState::Failed) state = DecoderState::Closed;
            }
            changed.notify_all();
        }
    };

    MediaFoundationDecoder::MediaFoundationDecoder() : m_impl(std::make_unique<Impl>()) {}
    MediaFoundationDecoder::~MediaFoundationDecoder() { Close(); }

    bool MediaFoundationDecoder::Open(const std::filesystem::path& path, const DecoderConfig& config)
    {
        if (!m_impl || path.empty() || config.queueCapacity == 0 || config.queueCapacity > 256)
            return false;
        Close();
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path, ec) || ec) return false;
        {
            std::lock_guard lock(m_impl->mutex);
            m_impl->path = path;
            m_impl->config = config;
            m_impl->queue.clear();
            m_impl->pendingFutureSample.reset();
            m_impl->error.clear();
            m_impl->requestedSeek.reset();
            m_impl->decoded = m_impl->dropped = 0;
            m_impl->stopRequested = false;
            m_impl->openCompleted = false;
            m_impl->openSucceeded = false;
            m_impl->state = DecoderState::Opening;
        }
        try { m_impl->worker = std::thread([impl = m_impl.get()] { impl->Run(); }); }
        catch (...) { std::lock_guard lock(m_impl->mutex); m_impl->state = DecoderState::Failed; m_impl->error = "Could not start decoder worker thread."; return false; }

        std::unique_lock lock(m_impl->mutex);
        m_impl->changed.wait(lock, [&] { return m_impl->openCompleted; });
        const bool success = m_impl->openSucceeded;
        lock.unlock();
        if (!success) Close();
        return success;
    }

    void MediaFoundationDecoder::Close() noexcept
    {
        if (!m_impl) return;
        {
            std::lock_guard lock(m_impl->mutex);
            m_impl->stopRequested = true;
            if (m_impl->state != DecoderState::Closed) m_impl->state = DecoderState::Stopping;
        }
        m_impl->changed.notify_all();
        if (m_impl->worker.joinable()) m_impl->worker.join();
        std::lock_guard lock(m_impl->mutex);
        m_impl->queue.clear();
        m_impl->pendingFutureSample.reset();
        m_impl->requestedSeek.reset();
        m_impl->state = DecoderState::Closed;
        m_impl->openCompleted = false;
        m_impl->openSucceeded = false;
    }

    bool MediaFoundationDecoder::Seek(const Timeline::Tick sourcePosition)
    {
        if (!m_impl || sourcePosition < 0) return false;
        std::lock_guard lock(m_impl->mutex);
        if (m_impl->state != DecoderState::Ready && m_impl->state != DecoderState::EndOfStream) return false;
        m_impl->requestedSeek = sourcePosition;
        m_impl->queue.clear();
        m_impl->pendingFutureSample.reset();
        m_impl->changed.notify_all();
        return true;
    }

    bool MediaFoundationDecoder::TryPopSample(DecodedSample& sample)
    {
        if (!m_impl) return false;
        std::lock_guard lock(m_impl->mutex);
        if (m_impl->pendingFutureSample)
        {
            sample = std::move(*m_impl->pendingFutureSample);
            m_impl->pendingFutureSample.reset();
            m_impl->changed.notify_all();
            return true;
        }
        if (m_impl->queue.empty()) return false;
        sample = std::move(m_impl->queue.front());
        m_impl->queue.pop_front();
        m_impl->changed.notify_all();
        return true;
    }

    bool MediaFoundationDecoder::WaitPopSample(
        DecodedSample& sample, std::chrono::milliseconds timeout)
    {
        if (!m_impl || timeout.count() < 0) return false;
        std::unique_lock lock(m_impl->mutex);
        const bool ready = m_impl->changed.wait_for(lock, timeout, [&] {
            return !m_impl->queue.empty() || m_impl->stopRequested ||
                m_impl->state == DecoderState::Failed ||
                m_impl->state == DecoderState::EndOfStream ||
                m_impl->state == DecoderState::Closed;
        });
        if (!ready || m_impl->queue.empty()) return false;
        sample = std::move(m_impl->queue.front());
        m_impl->queue.pop_front();
        lock.unlock();
        m_impl->changed.notify_all();
        return true;
    }

    bool MediaFoundationDecoder::TryGetSampleForTime(const Timeline::Tick sourcePosition, DecodedSample& sample)
    {
        if (!m_impl || sourcePosition < 0) return false;
        std::lock_guard lock(m_impl->mutex);
        if (m_impl->config.kind != DecoderStreamKind::Video) return false;
        bool foundDueSample = false;
        DecodedSample newestDue;
        if (m_impl->pendingFutureSample)
        {
            if (m_impl->pendingFutureSample->presentationTime > sourcePosition)
                return false;
            newestDue = std::move(*m_impl->pendingFutureSample);
            m_impl->pendingFutureSample.reset();
            foundDueSample = true;
        }
        while (!m_impl->queue.empty())
        {
            if (m_impl->queue.front().presentationTime > sourcePosition)
            {
                m_impl->pendingFutureSample = std::move(m_impl->queue.front());
                m_impl->queue.pop_front();
                break;
            }
            newestDue = std::move(m_impl->queue.front());
            m_impl->queue.pop_front();
            foundDueSample = true;
            if (!m_impl->queue.empty()) ++m_impl->dropped; // Superseded frame/sample was late for this clock tick.
        }
        if (foundDueSample) sample = std::move(newestDue);
        m_impl->changed.notify_all();
        return foundDueSample;
    }

    bool MediaFoundationDecoder::TryGetVideoFrameForClip(
        const Timeline::ActiveClip& activeClip, DecodedSample& sample)
    {
        if (activeClip.track.type != Timeline::TrackType::Video) return false;
        return TryGetSampleForTime(activeClip.sourcePosition, sample);
    }

    bool MediaFoundationDecoder::TryPopAudioBlockForClip(
        const Timeline::ActiveClip& activeClip, DecodedSample& sample)
    {
        if (!m_impl || activeClip.track.type != Timeline::TrackType::Audio) return false;
        {
            std::lock_guard lock(m_impl->mutex);
            if (m_impl->config.kind != DecoderStreamKind::Audio) return false;
        }
        // Preserve every PCM block and its PTS; the downstream mixer aligns it
        // to the master/device clock rather than discarding blocks as video does.
        return TryPopSample(sample);
    }

    DecoderStatus MediaFoundationDecoder::GetStatus() const
    {
        DecoderStatus result;
        if (!m_impl) return result;
        std::lock_guard lock(m_impl->mutex);
        result.state = m_impl->state;
        result.queuedSamples = m_impl->queue.size();
        result.samplesDecoded = m_impl->decoded;
        result.samplesDropped = m_impl->dropped;
        result.error = m_impl->error;
        return result;
    }

    bool MediaFoundationDecoder::IsOpen() const noexcept
    {
        if (!m_impl) return false;
        std::lock_guard lock(m_impl->mutex);
        return m_impl->state == DecoderState::Ready || m_impl->state == DecoderState::EndOfStream;
    }
}
