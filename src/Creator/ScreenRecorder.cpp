#include "GPlatform/Creator/ScreenRecorder.hpp"
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <thread>
namespace GPlatform::Creator
{
    using Microsoft::WRL::ComPtr;
    namespace
    {
        constexpr std::int64_t TicksPerSecond = 10'000'000;
        std::wstring HResultMessage(const wchar_t* operation, HRESULT result)
        {
            wchar_t buffer[256]{};
            swprintf_s(buffer, L"%s failed (HRESULT 0x%08X).", operation, static_cast<unsigned int>(result));
            return buffer;
        }
    }
    ScreenRecorder::~ScreenRecorder() { Stop(); }
    bool ScreenRecorder::Start(const ScreenRecordingConfig& requested)
    {
        Stop();
        ScreenRecordingConfig config = requested;
        if (config.outputPath.empty()) { SetError(L"Choose an MP4 output file before recording."); return false; }
        if (!config.sourceWidth) config.sourceWidth = static_cast<std::uint32_t>(GetSystemMetrics(SM_CXSCREEN));
        if (!config.sourceHeight) config.sourceHeight = static_cast<std::uint32_t>(GetSystemMetrics(SM_CYSCREEN));
        if (!config.width) config.width = config.sourceWidth;
        if (!config.height) config.height = config.sourceHeight;
        config.width &= ~1u;
        config.height &= ~1u;
        config.framesPerSecond = (std::clamp)(config.framesPerSecond, 1u, 60u);
        config.bitrateBitsPerSecond = (std::clamp)(config.bitrateBitsPerSecond, 2'000'000u, 100'000'000u);
        if (!config.sourceWidth || !config.sourceHeight || config.width < 2 || config.height < 2 ||
            config.width > 16384 || config.height > 16384 ||
            static_cast<std::uint64_t>(config.width) * config.height > (std::numeric_limits<std::size_t>::max)() / 4u)
        { SetError(L"The selected capture dimensions are not valid."); return false; }
        {
            std::lock_guard lock(m_mutex);
            m_stats = {};
            m_stats.state = RecordingState::Starting;
            m_stats.outputPath = config.outputPath;
            m_stats.width = config.width;
            m_stats.height = config.height;
            m_stats.framesPerSecond = config.framesPerSecond;
            m_startupComplete = false;
            m_startupSucceeded = false;
            m_stopRequested.store(false, std::memory_order_release);
        }
        try { m_worker = std::thread(&ScreenRecorder::WorkerMain, this, std::move(config)); }
        catch (...) { SetError(L"The recording worker thread could not be started."); return false; }
        std::unique_lock lock(m_mutex);
        m_startCondition.wait(lock, [this] { return m_startupComplete; });
        return m_startupSucceeded;
    }
    void ScreenRecorder::Stop() noexcept
    {
        {
            std::lock_guard lock(m_mutex);
            if (m_stats.state == RecordingState::Recording || m_stats.state == RecordingState::Starting)
                m_stats.state = RecordingState::Stopping;
            m_stopRequested.store(true, std::memory_order_release);
        }
        if (m_worker.joinable())
        {
            try { m_worker.join(); }
            catch (...) { SetError(L"The recording worker could not be joined cleanly."); }
        }
        std::lock_guard lock(m_mutex);
        if (m_stats.state == RecordingState::Stopping) m_stats.state = RecordingState::Idle;
    }
    RecordingStats ScreenRecorder::GetStats() const { std::lock_guard lock(m_mutex); return m_stats; }
    bool ScreenRecorder::IsRecording() const noexcept
    {
        std::lock_guard lock(m_mutex);
        return m_stats.state == RecordingState::Recording || m_stats.state == RecordingState::Starting ||
            m_stats.state == RecordingState::Stopping;
    }
    void ScreenRecorder::SetError(const std::wstring& message) noexcept
    {
        std::lock_guard lock(m_mutex);
        m_stats.lastError = message;
        m_stats.state = RecordingState::Failed;
    }
    void ScreenRecorder::WorkerMain(ScreenRecordingConfig config) noexcept
    {
        const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool uninitializeCom = SUCCEEDED(comResult);
        if (FAILED(comResult) && comResult != RPC_E_CHANGED_MODE)
        {
            SetError(HResultMessage(L"COM initialization", comResult));
            std::lock_guard lock(m_mutex);
            m_startupComplete = true;
            m_startCondition.notify_all();
            return;
        }
        HRESULT result = MFStartup(MF_VERSION, MFSTARTUP_FULL);
        const bool mediaFoundationStarted = SUCCEEDED(result);
        ComPtr<IMFSinkWriter> writer;
        DWORD streamIndex = 0;
        HDC screenDc = nullptr, memoryDc = nullptr;
        HBITMAP bitmap = nullptr;
        HGDIOBJ previousBitmap = nullptr;
        void* pixelBits = nullptr;
        bool started = false;
        auto signalStartup = [this](bool succeeded)
        {
            std::lock_guard lock(m_mutex);
            m_startupSucceeded = succeeded;
            m_startupComplete = true;
            if (succeeded) m_stats.state = RecordingState::Recording;
            m_startCondition.notify_all();
        };
        if (SUCCEEDED(result))
        {
            const std::wstring outputPath = config.outputPath.wstring();
            result = MFCreateSinkWriterFromURL(outputPath.c_str(), nullptr, nullptr, &writer);
        }
        ComPtr<IMFMediaType> outputType;
        if (SUCCEEDED(result)) result = MFCreateMediaType(&outputType);
        if (SUCCEEDED(result)) result = outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        if (SUCCEEDED(result)) result = outputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        if (SUCCEEDED(result)) result = outputType->SetUINT32(MF_MT_AVG_BITRATE, config.bitrateBitsPerSecond);
        if (SUCCEEDED(result)) result = MFSetAttributeSize(outputType.Get(), MF_MT_FRAME_SIZE, config.width, config.height);
        if (SUCCEEDED(result)) result = MFSetAttributeRatio(outputType.Get(), MF_MT_FRAME_RATE, config.framesPerSecond, 1);
        if (SUCCEEDED(result)) result = MFSetAttributeRatio(outputType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        if (SUCCEEDED(result)) result = outputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        if (SUCCEEDED(result)) result = writer->AddStream(outputType.Get(), &streamIndex);
        ComPtr<IMFMediaType> inputType;
        if (SUCCEEDED(result)) result = MFCreateMediaType(&inputType);
        if (SUCCEEDED(result)) result = inputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        if (SUCCEEDED(result)) result = inputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        if (SUCCEEDED(result)) result = MFSetAttributeSize(inputType.Get(), MF_MT_FRAME_SIZE, config.width, config.height);
        if (SUCCEEDED(result)) result = MFSetAttributeRatio(inputType.Get(), MF_MT_FRAME_RATE, config.framesPerSecond, 1);
        if (SUCCEEDED(result)) result = MFSetAttributeRatio(inputType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        if (SUCCEEDED(result)) result = inputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        if (SUCCEEDED(result)) result = writer->SetInputMediaType(streamIndex, inputType.Get(), nullptr);
        if (SUCCEEDED(result)) result = writer->BeginWriting();
        if (SUCCEEDED(result))
        {
            screenDc = GetDC(nullptr);
            memoryDc = screenDc ? CreateCompatibleDC(screenDc) : nullptr;
            BITMAPINFO bitmapInfo{};
            bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bitmapInfo.bmiHeader.biWidth = static_cast<LONG>(config.width);
            bitmapInfo.bmiHeader.biHeight = -static_cast<LONG>(config.height);
            bitmapInfo.bmiHeader.biPlanes = 1;
            bitmapInfo.bmiHeader.biBitCount = 32;
            bitmapInfo.bmiHeader.biCompression = BI_RGB;
            if (screenDc && memoryDc)
                bitmap = CreateDIBSection(screenDc, &bitmapInfo, DIB_RGB_COLORS, &pixelBits, nullptr, 0);
            if (memoryDc && bitmap && pixelBits) previousBitmap = SelectObject(memoryDc, bitmap);
            if (!screenDc || !memoryDc || !bitmap || !pixelBits || !previousBitmap)
                result = HRESULT_FROM_WIN32(GetLastError() == ERROR_SUCCESS ? ERROR_NOT_ENOUGH_MEMORY : GetLastError());
        }
        if (FAILED(result))
        {
            SetError(HResultMessage(L"Media Foundation screen recorder initialization", result));
            signalStartup(false);
        }
        else
        {
            started = true;
            signalStartup(true);
            const auto framePeriod = std::chrono::nanoseconds(1'000'000'000LL / config.framesPerSecond);
            auto nextFrame = std::chrono::steady_clock::now();
            const std::size_t bufferBytes = static_cast<std::size_t>(config.width) * config.height * 4u;
            std::uint64_t frameIndex = 0;
            SetStretchBltMode(memoryDc, HALFTONE);
            while (!m_stopRequested.load(std::memory_order_acquire))
            {
                std::this_thread::sleep_until(nextFrame);
                if (m_stopRequested.load(std::memory_order_acquire)) break;
                if (!StretchBlt(memoryDc, 0, 0, static_cast<int>(config.width), static_cast<int>(config.height),
                    screenDc, config.sourceX, config.sourceY, static_cast<int>(config.sourceWidth),
                    static_cast<int>(config.sourceHeight), SRCCOPY | CAPTUREBLT))
                { SetError(L"Capturing the desktop pixels failed."); break; }
                ComPtr<IMFMediaBuffer> mediaBuffer;
                result = MFCreateMemoryBuffer(static_cast<DWORD>(bufferBytes), &mediaBuffer);
                BYTE* destination = nullptr;
                DWORD maximumLength = 0, currentLength = 0;
                if (SUCCEEDED(result)) result = mediaBuffer->Lock(&destination, &maximumLength, &currentLength);
                if (SUCCEEDED(result))
                {
                    if (maximumLength < bufferBytes) result = E_OUTOFMEMORY;
                    else std::memcpy(destination, pixelBits, bufferBytes);
                    (void)mediaBuffer->Unlock();
                }
                if (SUCCEEDED(result)) result = mediaBuffer->SetCurrentLength(static_cast<DWORD>(bufferBytes));
                ComPtr<IMFSample> sample;
                if (SUCCEEDED(result)) result = MFCreateSample(&sample);
                if (SUCCEEDED(result)) result = sample->AddBuffer(mediaBuffer.Get());
                const LONGLONG sampleTime = static_cast<LONGLONG>(
                    (frameIndex * static_cast<std::uint64_t>(TicksPerSecond)) / config.framesPerSecond);
                const LONGLONG sampleDuration = TicksPerSecond / config.framesPerSecond;
                if (SUCCEEDED(result)) result = sample->SetSampleTime(sampleTime);
                if (SUCCEEDED(result)) result = sample->SetSampleDuration(sampleDuration);
                if (SUCCEEDED(result)) result = writer->WriteSample(streamIndex, sample.Get());
                if (FAILED(result)) { SetError(HResultMessage(L"Writing an encoded video frame", result)); break; }
                ++frameIndex;
                { std::lock_guard lock(m_mutex); m_stats.framesWritten = frameIndex; }
                nextFrame += framePeriod;
                const auto now = std::chrono::steady_clock::now();
                if (now > nextFrame + framePeriod * 2) nextFrame = now;
            }
        }
        if (writer)
        {
            const HRESULT finalizeResult = writer->Finalize();
            if (FAILED(finalizeResult) && started)
                SetError(HResultMessage(L"Finalizing the MP4 recording", finalizeResult));
        }
        if (previousBitmap && memoryDc) SelectObject(memoryDc, previousBitmap);
        if (bitmap) DeleteObject(bitmap);
        if (memoryDc) DeleteDC(memoryDc);
        if (screenDc) ReleaseDC(nullptr, screenDc);
        writer.Reset();
        if (mediaFoundationStarted) MFShutdown();
        if (uninitializeCom) CoUninitialize();
        std::lock_guard lock(m_mutex);
        if (m_stats.state != RecordingState::Failed) m_stats.state = RecordingState::Idle;
    }
}
