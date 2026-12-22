#include "GPlatform/Audio/AudioCapture.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>
#include <wrl/client.h>
#endif

namespace GPlatform::Audio {
namespace {

void SetError(AudioCaptureError* error, std::int32_t nativeCode, const wchar_t* message) noexcept {
    if (!error) return;
    error->nativeCode = nativeCode;
    try {
        error->message = message ? message : L"Audio capture operation failed.";
    } catch (...) {
        error->message.clear();
    }
}

#if defined(_WIN32)
using Microsoft::WRL::ComPtr;
constexpr UINT32 MaxCapturePacketFrames = 65536;

void SetHResultError(AudioCaptureError* error, const wchar_t* operation, HRESULT result) noexcept {
    if (!error) return;
    error->nativeCode = result;
    try {
        error->message = std::wstring(operation) + L" failed (HRESULT " +
            std::to_wstring(static_cast<unsigned long>(result)) + L").";
    } catch (...) {
        error->message.clear();
    }
}

struct ComApartment final {
    bool initialized = false;
    HRESULT result = E_FAIL;

    ComApartment() noexcept {
        result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        initialized = SUCCEEDED(result);
    }
    ~ComApartment() {
        if (initialized) CoUninitialize();
    }
    [[nodiscard]] bool IsUsable() const noexcept {
        return SUCCEEDED(result) || result == RPC_E_CHANGED_MODE;
    }
};

std::vector<AudioCaptureDeviceInfo> EnumerateDevices(EDataFlow flow) {
    std::vector<AudioCaptureDeviceInfo> devices;
    ComApartment apartment;
    if (!apartment.IsUsable()) return devices;

    ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
        IID_PPV_ARGS(&enumerator)))) return devices;

    ComPtr<IMMDeviceCollection> collection;
    if (FAILED(enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &collection))) return devices;

    UINT count = 0;
    if (FAILED(collection->GetCount(&count))) return devices;
    for (UINT index = 0; index < count; ++index) {
        ComPtr<IMMDevice> device;
        if (FAILED(collection->Item(index, &device))) continue;

        LPWSTR rawId = nullptr;
        if (FAILED(device->GetId(&rawId)) || !rawId) continue;

        AudioCaptureDeviceInfo item;
        item.id = rawId;
        CoTaskMemFree(rawId);

        ComPtr<IPropertyStore> properties;
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &properties))) {
            PROPVARIANT value;
            PropVariantInit(&value);
            if (SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &value)) &&
                value.vt == VT_LPWSTR && value.pwszVal) {
                item.name = value.pwszVal;
            }
            PropVariantClear(&value);
        }
        if (item.name.empty()) item.name = flow == eCapture ? L"Microphone" : L"Audio output";
        devices.push_back(std::move(item));
    }
    return devices;
}
#endif

} // namespace

std::vector<AudioCaptureDeviceInfo> EnumerateMicrophoneDevices() {
#if defined(_WIN32)
    return EnumerateDevices(eCapture);
#else
    return {};
#endif
}

std::vector<AudioCaptureDeviceInfo> EnumerateAudioOutputDevices() {
#if defined(_WIN32)
    return EnumerateDevices(eRender);
#else
    return {};
#endif
}

struct AudioCaptureStream::Impl {
#if defined(_WIN32)
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    bool comInitialized = false;
    bool started = false;
    DWORD ownerThreadId = 0;
#endif
    AudioCaptureSource source = AudioCaptureSource::Microphone;
    AudioCaptureFormat format{};
    bool running = false;
};

AudioCaptureStream::AudioCaptureStream() : m_impl(std::make_unique<Impl>()) {}

AudioCaptureStream::~AudioCaptureStream() {
    Stop();
}

bool AudioCaptureStream::Start(
    AudioCaptureSource source,
    const std::wstring& deviceId,
    AudioCaptureFormat format,
    AudioCaptureError* error) noexcept {
    Stop();
    if (!format.IsValid()) {
        SetError(error, 0, L"Audio capture format is invalid. Supported sample rates are 8-192 kHz and channel counts are 1-8.");
        return false;
    }

#if defined(_WIN32)
    try {
        const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(comResult) && comResult != RPC_E_CHANGED_MODE) {
            SetHResultError(error, L"COM initialization for audio capture", comResult);
            return false;
        }
        m_impl->comInitialized = SUCCEEDED(comResult);
        m_impl->ownerThreadId = GetCurrentThreadId();

        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
            IID_PPV_ARGS(&m_impl->enumerator));
        if (FAILED(hr)) {
            SetHResultError(error, L"Creating the audio device enumerator", hr);
            Stop();
            return false;
        }

        if (deviceId.empty()) {
            const EDataFlow flow = source == AudioCaptureSource::Microphone ? eCapture : eRender;
            hr = m_impl->enumerator->GetDefaultAudioEndpoint(flow, eConsole, &m_impl->device);
        } else {
            hr = m_impl->enumerator->GetDevice(deviceId.c_str(), &m_impl->device);
        }
        if (FAILED(hr)) {
            SetHResultError(error, L"Resolving the selected audio capture device", hr);
            Stop();
            return false;
        }

        hr = m_impl->device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
            reinterpret_cast<void**>(m_impl->client.GetAddressOf()));
        if (FAILED(hr)) {
            SetHResultError(error, L"Activating the audio capture client", hr);
            Stop();
            return false;
        }

        WAVEFORMATEX waveFormat{};
        waveFormat.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        waveFormat.nChannels = static_cast<WORD>(format.channels);
        waveFormat.nSamplesPerSec = format.sampleRate;
        waveFormat.wBitsPerSample = 32;
        waveFormat.nBlockAlign = static_cast<WORD>(format.channels * sizeof(float));
        waveFormat.nAvgBytesPerSec = format.sampleRate * waveFormat.nBlockAlign;
        waveFormat.cbSize = 0;

        DWORD streamFlags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if (source == AudioCaptureSource::OutputLoopback)
            streamFlags |= AUDCLNT_STREAMFLAGS_LOOPBACK;

        hr = m_impl->client->Initialize(AUDCLNT_SHAREMODE_SHARED, streamFlags,
            1'000'000, 0, &waveFormat, nullptr);
        if (FAILED(hr)) {
            SetHResultError(error, L"Initializing the audio capture stream", hr);
            Stop();
            return false;
        }

        hr = m_impl->client->GetService(IID_PPV_ARGS(&m_impl->capture));
        if (FAILED(hr)) {
            SetHResultError(error, L"Acquiring the audio capture packet interface", hr);
            Stop();
            return false;
        }

        m_impl->source = source;
        m_impl->format = format;
        hr = m_impl->client->Start();
        if (FAILED(hr)) {
            SetHResultError(error, L"Starting the audio capture stream", hr);
            Stop();
            return false;
        }
        m_impl->started = true;
        m_impl->running = true;
        return true;
    } catch (...) {
        SetError(error, E_OUTOFMEMORY, L"An exception occurred while initializing the audio capture stream.");
        Stop();
        return false;
    }
#else
    (void)source;
    (void)deviceId;
    SetError(error, 0, L"No audio capture backend is available on this platform.");
    return false;
#endif
}

AudioCaptureReadResult AudioCaptureStream::Read(
    AudioCapturePacket& packet,
    AudioCaptureError* error) noexcept {
    packet = {};
    if (!m_impl || !m_impl->running) {
        SetError(error, 0, L"Audio capture stream is not running.");
        return AudioCaptureReadResult::Error;
    }

#if defined(_WIN32)
    if (m_impl->ownerThreadId != GetCurrentThreadId()) {
        SetError(error, RPC_E_WRONG_THREAD, L"Audio capture Start, Read and Stop must run on the same thread.");
        return AudioCaptureReadResult::Error;
    }

    UINT32 nextPacketFrames = 0;
    HRESULT hr = m_impl->capture->GetNextPacketSize(&nextPacketFrames);
    if (FAILED(hr)) {
        SetHResultError(error, L"Querying the next audio capture packet", hr);
        return AudioCaptureReadResult::Error;
    }
    if (nextPacketFrames == 0) return AudioCaptureReadResult::NoData;

    BYTE* data = nullptr;
    UINT32 frames = 0;
    DWORD flags = 0;
    UINT64 devicePosition = 0;
    UINT64 qpcPosition = 0;
    hr = m_impl->capture->GetBuffer(&data, &frames, &flags, &devicePosition, &qpcPosition);
    if (FAILED(hr)) {
        SetHResultError(error, L"Reading an audio capture packet", hr);
        return AudioCaptureReadResult::Error;
    }
    if (frames > MaxCapturePacketFrames) {
        (void)m_impl->capture->ReleaseBuffer(frames);
        SetError(error, E_OUTOFMEMORY, L"Audio capture packet exceeds the configured frame bound.");
        return AudioCaptureReadResult::Error;
    }

    HRESULT copyResult = S_OK;
    try {
        const std::size_t sampleCount = static_cast<std::size_t>(frames) * m_impl->format.channels;
        if (frames != 0 && sampleCount / frames != m_impl->format.channels)
            copyResult = E_OUTOFMEMORY;
        else {
            packet.samples.resize(sampleCount);
            if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0) {
                std::fill(packet.samples.begin(), packet.samples.end(), 0.0f);
                packet.silent = true;
            } else if (data) {
                std::memcpy(packet.samples.data(), data, sampleCount * sizeof(float));
            } else {
                copyResult = E_POINTER;
            }
        }
    } catch (...) {
        copyResult = E_OUTOFMEMORY;
    }

    const HRESULT releaseResult = m_impl->capture->ReleaseBuffer(frames);
    if (FAILED(copyResult)) {
        SetHResultError(error, L"Copying an audio capture packet", copyResult);
        return AudioCaptureReadResult::Error;
    }
    if (FAILED(releaseResult)) {
        SetHResultError(error, L"Releasing an audio capture packet", releaseResult);
        return AudioCaptureReadResult::Error;
    }

    packet.frameCount = frames;
    packet.sampleRate = m_impl->format.sampleRate;
    packet.channels = m_impl->format.channels;
    packet.channelLayout = m_impl->format.channelLayout;
    packet.devicePositionFrames = devicePosition;
    packet.qpcPosition100ns = qpcPosition;
    packet.discontinuity = (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) != 0;
    packet.timestampValid = (flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) == 0;
    return AudioCaptureReadResult::Data;
#else
    SetError(error, 0, L"No audio capture backend is available on this platform.");
    return AudioCaptureReadResult::Error;
#endif
}

void AudioCaptureStream::Stop() noexcept {
    if (!m_impl) return;
#if defined(_WIN32)
    if (m_impl->ownerThreadId != 0 && m_impl->ownerThreadId != GetCurrentThreadId()) {
        // COM capture interfaces are apartment/thread-affine. The owning thread must stop
        // and destroy the stream; never release them from an unrelated UI/worker thread.
        return;
    }
    if (m_impl->started && m_impl->client) (void)m_impl->client->Stop();
    m_impl->capture.Reset();
    m_impl->client.Reset();
    m_impl->device.Reset();
    m_impl->enumerator.Reset();
    if (m_impl->comInitialized) CoUninitialize();
    m_impl->comInitialized = false;
    m_impl->started = false;
    m_impl->ownerThreadId = 0;
#endif
    m_impl->running = false;
}

bool AudioCaptureStream::IsRunning() const noexcept {
    return m_impl && m_impl->running;
}

} // namespace GPlatform::Audio
