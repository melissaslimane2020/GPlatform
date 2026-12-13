#include "GPlatform/Creator/ScreenRecorder.hpp"
#include "Mp4Validator.hpp"
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mftransform.h>
#include <mfobjects.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <iterator>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <thread>
#include <vector>
#include <wrl/implements.h>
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
        std::wstring ReadAttributeString(IMFAttributes* attributes, REFGUID key)
        {
            if (!attributes) return {};
            UINT32 length = 0;
            if (FAILED(attributes->GetStringLength(key, &length))) return {};
            std::vector<wchar_t> value(static_cast<std::size_t>(length) + 1u, L'\\0');
            if (FAILED(attributes->GetString(key, value.data(), static_cast<UINT32>(value.size()), nullptr))) return {};
            return value.data();
        }
        HRESULT InspectSelectedH264Encoder(IMFSinkWriter* writer, DWORD streamIndex,
            VideoEncoderKind& encoderKind, std::wstring& encoderName)
        {
            encoderKind = VideoEncoderKind::Unknown;
            encoderName.clear();
            if (!writer) return E_POINTER;
            ComPtr<IMFSinkWriterEx> extended;
            HRESULT hr = writer->QueryInterface(IID_PPV_ARGS(&extended));
            if (FAILED(hr)) return hr;
            for (DWORD transformIndex = 0; transformIndex < 16; ++transformIndex)
            {
                GUID category{};
                ComPtr<IMFTransform> transform;
                hr = extended->GetTransformForStream(streamIndex, transformIndex, &category, &transform);
                if (hr == MF_E_INVALIDINDEX || hr == MF_E_TRANSFORM_TYPE_NOT_SET ||
                    hr == MF_E_TOPO_CODEC_NOT_FOUND) break;
                if (FAILED(hr)) return hr;
                if (category != MFT_CATEGORY_VIDEO_ENCODER) continue;
                ComPtr<IMFAttributes> attributes;
                hr = transform->GetAttributes(&attributes);
                if (FAILED(hr)) return hr;
                const std::wstring hardwareUrl =
                    ReadAttributeString(attributes.Get(), MFT_ENUM_HARDWARE_URL_Attribute);
                encoderName = ReadAttributeString(attributes.Get(), MFT_FRIENDLY_NAME_Attribute);
                if (encoderName.empty()) encoderName = L"H.264 video encoder";
                encoderKind = hardwareUrl.empty() ? VideoEncoderKind::Software : VideoEncoderKind::Hardware;
                return S_OK;
            }
            return MF_E_TOPO_CODEC_NOT_FOUND;
        }
    }

    namespace
    {
        // DXGI Desktop Duplication with a D3D11 staging-texture readback.
        class DesktopDuplicationCapture final
        {
        public:
            HRESULT Initialize(UINT adapterIndex, UINT outputIndex, UINT expectedWidth, UINT expectedHeight)
            {
                m_adapterIndex = adapterIndex; m_outputIndex = outputIndex;
                m_expectedWidth = expectedWidth; m_expectedHeight = expectedHeight;
                duplication.Reset(); staging.Reset(); context.Reset(); device.Reset();
                ComPtr<IDXGIFactory1> factory; HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
                if (FAILED(hr)) return hr; ComPtr<IDXGIAdapter1> adapter; hr = factory->EnumAdapters1(adapterIndex, &adapter);
                if (FAILED(hr)) return hr; ComPtr<IDXGIOutput> output; hr = adapter->EnumOutputs(outputIndex, &output);
                if (FAILED(hr)) return hr; DXGI_OUTPUT_DESC outputDesc{}; hr = output->GetDesc(&outputDesc);
                if (FAILED(hr)) return hr; if (!outputDesc.AttachedToDesktop) return DXGI_ERROR_NOT_CURRENTLY_AVAILABLE;
                width = static_cast<UINT>(outputDesc.DesktopCoordinates.right - outputDesc.DesktopCoordinates.left);
                height = static_cast<UINT>(outputDesc.DesktopCoordinates.bottom - outputDesc.DesktopCoordinates.top);
                if (!width || !height || (expectedWidth && expectedWidth != width) || (expectedHeight && expectedHeight != height)) return DXGI_ERROR_INVALID_CALL;
                D3D_FEATURE_LEVEL obtained{}; constexpr D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
                hr = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT, levels, static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, &device, &obtained, &context);
                if (hr == E_INVALIDARG)
                    hr = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT, levels + 1, static_cast<UINT>(std::size(levels) - 1), D3D11_SDK_VERSION, &device, &obtained, &context);
                if (FAILED(hr)) return hr; ComPtr<IDXGIOutput1> output1; hr = output.As(&output1); if (FAILED(hr)) return hr;
                hr = output1->DuplicateOutput(device.Get(), &duplication); if (FAILED(hr)) return hr;
                D3D11_TEXTURE2D_DESC desc{}; desc.Width = width; desc.Height = height; desc.MipLevels = 1; desc.ArraySize = 1;
                desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM; desc.SampleDesc.Count = 1; desc.Usage = D3D11_USAGE_STAGING; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                return device->CreateTexture2D(&desc, nullptr, &staging);
            }
            HRESULT CopyLatestFrame(std::vector<BYTE>& pixels, IMFDXGIDeviceManager* deviceManager, UINT resetToken)
            {
                if (!duplication || !context || !staging) return E_UNEXPECTED;
                DXGI_OUTDUPL_FRAME_INFO info{}; ComPtr<IDXGIResource> resource; HRESULT hr = duplication->AcquireNextFrame(100, &info, &resource);
                if (hr == DXGI_ERROR_WAIT_TIMEOUT) return S_FALSE;
                if (hr == DXGI_ERROR_ACCESS_LOST)
                {
                    const HRESULT recovery = Initialize(m_adapterIndex, m_outputIndex, m_expectedWidth, m_expectedHeight);
                    if (FAILED(recovery)) return recovery;
                    const HRESULT managerResult = deviceManager ? deviceManager->ResetDevice(device.Get(), resetToken) : E_POINTER;
                    return FAILED(managerResult) ? managerResult : S_FALSE;
                }
                if (FAILED(hr)) return hr;
                ComPtr<ID3D11Texture2D> frame; hr = resource.As(&frame);
                if (SUCCEEDED(hr)) { context->CopyResource(staging.Get(), frame.Get()); D3D11_MAPPED_SUBRESOURCE mapped{}; hr = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
                    if (SUCCEEDED(hr)) { const std::size_t rowBytes = static_cast<std::size_t>(width) * 4u; pixels.resize(rowBytes * height);
                        for (UINT y = 0; y < height; ++y) std::memcpy(pixels.data() + static_cast<std::size_t>(y) * rowBytes, static_cast<const BYTE*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch, rowBytes);
                        context->Unmap(staging.Get(), 0); } }
                const HRESULT releaseResult = duplication->ReleaseFrame(); return FAILED(hr) ? hr : releaseResult;
            }
            UINT width = 0, height = 0;
            ID3D11Device* GetDevice() const noexcept { return device.Get(); }
        private:
            UINT m_adapterIndex = 0, m_outputIndex = 0, m_expectedWidth = 0, m_expectedHeight = 0;
            ComPtr<ID3D11Device> device; ComPtr<ID3D11DeviceContext> context; ComPtr<IDXGIOutputDuplication> duplication; ComPtr<ID3D11Texture2D> staging;
        };
        constexpr UINT32 AudioSampleRate = 48000;
        constexpr UINT32 AudioChannels = 2;
        constexpr UINT32 AudioBlockAlign = AudioChannels * sizeof(float);
        struct WasapiTrack
        {
            ComPtr<IAudioClient> client;
            ComPtr<IAudioCaptureClient> capture;
            DWORD streamIndex = 0;
            bool active = false;
            LONGLONG lastEnd = 0;
        };

        HRESULT ConfigureWasapiTrack(IMMDevice* device, DWORD flags, IMFSinkWriter* writer,
            WasapiTrack& track)
        {
            if (!device || !writer) return E_POINTER;
            HRESULT hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                reinterpret_cast<void**>(track.client.GetAddressOf()));
            if (FAILED(hr)) return hr;

            WAVEFORMATEX format{};
            format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
            format.nChannels = static_cast<WORD>(AudioChannels);
            format.nSamplesPerSec = AudioSampleRate;
            format.wBitsPerSample = 32;
            format.nBlockAlign = static_cast<WORD>(AudioBlockAlign);
            format.nAvgBytesPerSec = AudioSampleRate * AudioBlockAlign;
            format.cbSize = 0;

            const DWORD streamFlags = flags | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
            hr = track.client->Initialize(AUDCLNT_SHAREMODE_SHARED, streamFlags,
                1'000'000, 0, &format, nullptr);
            if (FAILED(hr)) return hr;
            hr = track.client->GetService(IID_PPV_ARGS(&track.capture));
            if (FAILED(hr)) return hr;

            ComPtr<IMFMediaType> outputType;
            hr = MFCreateMediaType(&outputType);
            if (SUCCEEDED(hr)) hr = outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            if (SUCCEEDED(hr)) hr = outputType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
            if (SUCCEEDED(hr)) hr = outputType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, AudioChannels);
            if (SUCCEEDED(hr)) hr = outputType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, AudioSampleRate);
            if (SUCCEEDED(hr)) hr = outputType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            if (SUCCEEDED(hr)) hr = outputType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
            if (SUCCEEDED(hr)) hr = outputType->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE, 0);
            if (SUCCEEDED(hr)) hr = outputType->SetUINT32(MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29);
            if (SUCCEEDED(hr)) hr = writer->AddStream(outputType.Get(), &track.streamIndex);
            if (FAILED(hr)) return hr;

            ComPtr<IMFMediaType> inputType;
            hr = MFCreateMediaType(&inputType);
            if (SUCCEEDED(hr)) hr = inputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            if (SUCCEEDED(hr)) hr = inputType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
            if (SUCCEEDED(hr)) hr = inputType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, AudioChannels);
            if (SUCCEEDED(hr)) hr = inputType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, AudioSampleRate);
            if (SUCCEEDED(hr)) hr = inputType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 32);
            if (SUCCEEDED(hr)) hr = inputType->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, AudioBlockAlign);
            if (SUCCEEDED(hr)) hr = inputType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,
                AudioSampleRate * AudioBlockAlign);
            if (SUCCEEDED(hr)) hr = inputType->SetUINT32(MF_MT_AUDIO_CHANNEL_MASK,
                SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
            if (SUCCEEDED(hr)) hr = writer->SetInputMediaType(track.streamIndex, inputType.Get(), nullptr);
            return hr;
        }

        HRESULT WriteWasapiPackets(WasapiTrack& track, IMFSinkWriter* writer,
            LONGLONG sessionQpc100ns)
        {
            if (!track.active || !track.capture) return S_OK;
            UINT32 packetFrames = 0;
            HRESULT hr = track.capture->GetNextPacketSize(&packetFrames);
            while (SUCCEEDED(hr) && packetFrames != 0)
            {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD bufferFlags = 0;
                UINT64 devicePosition = 0, qpcPosition = 0;
                hr = track.capture->GetBuffer(&data, &frames, &bufferFlags, &devicePosition, &qpcPosition);
                if (FAILED(hr)) break;
                const std::size_t byteCount = static_cast<std::size_t>(frames) * AudioBlockAlign;
                ComPtr<IMFMediaBuffer> buffer;
                hr = MFCreateMemoryBuffer(static_cast<DWORD>(byteCount), &buffer);
                BYTE* destination = nullptr;
                DWORD maxLength = 0, currentLength = 0;
                if (SUCCEEDED(hr)) hr = buffer->Lock(&destination, &maxLength, &currentLength);
                if (SUCCEEDED(hr))
                {
                    if (maxLength < byteCount) hr = E_OUTOFMEMORY;
                    else if ((bufferFlags & AUDCLNT_BUFFERFLAGS_SILENT) != 0)
                        std::memset(destination, 0, byteCount);
                    else
                        std::memcpy(destination, data, byteCount);
                    (void)buffer->Unlock();
                }
                if (SUCCEEDED(hr)) hr = buffer->SetCurrentLength(static_cast<DWORD>(byteCount));
                const LONGLONG duration = static_cast<LONGLONG>(
                    (static_cast<std::uint64_t>(frames) * 10'000'000ULL) / AudioSampleRate);
                LONGLONG sampleTime = qpcPosition > static_cast<UINT64>(sessionQpc100ns)
                    ? static_cast<LONGLONG>(qpcPosition - static_cast<UINT64>(sessionQpc100ns)) : 0;
                if (sampleTime < track.lastEnd) sampleTime = track.lastEnd;
                ComPtr<IMFSample> sample;
                if (SUCCEEDED(hr)) hr = MFCreateSample(&sample);
                if (SUCCEEDED(hr)) hr = sample->AddBuffer(buffer.Get());
                if (SUCCEEDED(hr)) hr = sample->SetSampleTime(sampleTime);
                if (SUCCEEDED(hr)) hr = sample->SetSampleDuration(duration);
                if (SUCCEEDED(hr)) hr = writer->WriteSample(track.streamIndex, sample.Get());
                track.lastEnd = sampleTime + duration;
                const HRESULT releaseResult = track.capture->ReleaseBuffer(frames);
                if (FAILED(hr)) return hr;
                if (FAILED(releaseResult)) return releaseResult;
                hr = track.capture->GetNextPacketSize(&packetFrames);
            }
            return hr;
        }

        LONGLONG QueryQpc100ns()
        {
            LARGE_INTEGER counter{}, frequency{};
            QueryPerformanceCounter(&counter);
            QueryPerformanceFrequency(&frequency);
            return frequency.QuadPart > 0
                ? static_cast<LONGLONG>((counter.QuadPart * 10'000'000LL) / frequency.QuadPart) : 0;
        }
    }

    std::vector<DisplayCaptureDevice> EnumerateDisplayCaptureDevices()
    {
        std::vector<DisplayCaptureDevice> displays;
        ComPtr<IDXGIFactory1> factory;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return displays;
        for (UINT adapterIndex = 0;; ++adapterIndex)
        {
            ComPtr<IDXGIAdapter1> adapter;
            const HRESULT adapterResult = factory->EnumAdapters1(adapterIndex, &adapter);
            if (adapterResult == DXGI_ERROR_NOT_FOUND || FAILED(adapterResult)) break;
            for (UINT outputIndex = 0;; ++outputIndex)
            {
                ComPtr<IDXGIOutput> output;
                const HRESULT enumResult = adapter->EnumOutputs(outputIndex, &output);
                if (enumResult == DXGI_ERROR_NOT_FOUND || FAILED(enumResult)) break;
                DXGI_OUTPUT_DESC desc{};
                if (FAILED(output->GetDesc(&desc)) || !desc.AttachedToDesktop) continue;
                DisplayCaptureDevice item;
                item.adapterIndex = adapterIndex;
                item.outputIndex = outputIndex;
                item.deviceName = desc.DeviceName;
                item.name = L"GPU " + std::to_wstring(adapterIndex) + L" — " + desc.DeviceName;
                item.width = static_cast<std::uint32_t>(desc.DesktopCoordinates.right - desc.DesktopCoordinates.left);
                item.height = static_cast<std::uint32_t>(desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top);
                if (item.width && item.height) displays.push_back(std::move(item));
            }
        }
        return displays;
    }

    std::vector<AudioCaptureDevice> EnumerateMicrophoneDevices()
    {
        std::vector<AudioCaptureDevice> devices;
        ComPtr<IMMDeviceEnumerator> enumerator;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
            IID_PPV_ARGS(&enumerator)))) return devices;
        ComPtr<IMMDeviceCollection> collection;
        if (FAILED(enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &collection))) return devices;
        UINT count = 0;
        if (FAILED(collection->GetCount(&count))) return devices;
        for (UINT index = 0; index < count; ++index)
        {
            ComPtr<IMMDevice> device;
            if (FAILED(collection->Item(index, &device))) continue;
            LPWSTR id = nullptr;
            if (FAILED(device->GetId(&id)) || !id) continue;
            AudioCaptureDevice entry;
            entry.id = id;
            CoTaskMemFree(id);
            ComPtr<IPropertyStore> properties;
            if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &properties)))
            {
                PROPVARIANT value;
                PropVariantInit(&value);
                if (SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &value)) &&
                    value.vt == VT_LPWSTR && value.pwszVal)
                    entry.name = value.pwszVal;
                PropVariantClear(&value);
            }
            if (entry.name.empty()) entry.name = L"Microphone";
            devices.push_back(std::move(entry));
        }
        return devices;
    }

    std::vector<AudioCaptureDevice> EnumerateAudioOutputDevices()
    {
        std::vector<AudioCaptureDevice> devices;
        ComPtr<IMMDeviceEnumerator> enumerator;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
            IID_PPV_ARGS(&enumerator)))) return devices;
        ComPtr<IMMDeviceCollection> collection;
        if (FAILED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection))) return devices;
        UINT count = 0;
        if (FAILED(collection->GetCount(&count))) return devices;
        for (UINT index = 0; index < count; ++index)
        {
            ComPtr<IMMDevice> device;
            if (FAILED(collection->Item(index, &device))) continue;
            LPWSTR id = nullptr;
            if (FAILED(device->GetId(&id)) || !id) continue;
            AudioCaptureDevice entry;
            entry.id = id;
            CoTaskMemFree(id);
            ComPtr<IPropertyStore> properties;
            if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &properties)))
            {
                PROPVARIANT value;
                PropVariantInit(&value);
                if (SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &value)) &&
                    value.vt == VT_LPWSTR && value.pwszVal)
                    entry.name = value.pwszVal;
                PropVariantClear(&value);
            }
            if (entry.name.empty()) entry.name = L"Audio output";
            devices.push_back(std::move(entry));
        }
        return devices;
    }

    ScreenRecorder::~ScreenRecorder() { Stop(); }
    bool ScreenRecorder::Start(const ScreenRecordingConfig& requested)
    {
        Stop();
        ScreenRecordingConfig config = requested;
        if (config.outputPath.empty()) { SetError(L"Choose an MP4 output file before recording."); return false; }
        if (!config.sourceWidth) config.sourceWidth = static_cast<std::uint32_t>(GetSystemMetrics(SM_CXSCREEN));
        if (!config.sourceHeight) config.sourceHeight = static_cast<std::uint32_t>(GetSystemMetrics(SM_CYSCREEN));
        if (config.regionWidth == 0 && config.regionHeight == 0)
        {
            config.regionX = 0;
            config.regionY = 0;
            config.regionWidth = config.sourceWidth;
            config.regionHeight = config.sourceHeight;
        }
        if (!IsCaptureRegionWithinDisplay(config.sourceWidth, config.sourceHeight,
            config.regionX, config.regionY, config.regionWidth, config.regionHeight))
        { SetError(L"The selected capture region is outside the selected display or has invalid dimensions."); return false; }
        config.width = config.regionWidth & ~1u;
        config.height = config.regionHeight & ~1u;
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
        WasapiTrack systemAudioTrack, microphoneTrack;
        ComPtr<IMMDeviceEnumerator> audioEnumerator;
        DesktopDuplicationCapture desktopCapture;
        ComPtr<IMFDXGIDeviceManager> dxgiDeviceManager;
        UINT dxgiResetToken = 0;
        std::vector<BYTE> capturedPixels;
        bool started = false;
        std::uint64_t framesSubmitted = 0;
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
            result = desktopCapture.Initialize(config.adapterIndex, config.outputIndex, config.sourceWidth, config.sourceHeight);
            if (SUCCEEDED(result)) capturedPixels.resize(static_cast<std::size_t>(desktopCapture.width) * desktopCapture.height * 4u);
        }
        if (SUCCEEDED(result)) result = MFCreateDXGIDeviceManager(&dxgiResetToken, &dxgiDeviceManager);
        if (SUCCEEDED(result)) result = dxgiDeviceManager->ResetDevice(desktopCapture.GetDevice(), dxgiResetToken);
        if (SUCCEEDED(result))
        {
            const std::wstring outputPath = config.outputPath.wstring();
            ComPtr<IMFAttributes> writerAttributes;
            result = MFCreateAttributes(&writerAttributes, 2);
            if (SUCCEEDED(result)) result = writerAttributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS,
                config.videoEncoderPreference == VideoEncoderPreference::SoftwareOnly ? FALSE : TRUE);
            if (SUCCEEDED(result)) result = writerAttributes->SetUnknown(MF_SINK_WRITER_D3D_MANAGER, dxgiDeviceManager.Get());
            if (SUCCEEDED(result)) result = MFCreateSinkWriterFromURL(outputPath.c_str(), nullptr, writerAttributes.Get(), &writer);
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

        if (SUCCEEDED(result) && (config.captureSystemAudio || config.captureMicrophone))
            result = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&audioEnumerator));
        if (SUCCEEDED(result) && config.captureSystemAudio)
        {
            ComPtr<IMMDevice> renderDevice;
            if (config.systemAudioDeviceId.empty())
                result = E_INVALIDARG;
            else
                result = audioEnumerator->GetDevice(config.systemAudioDeviceId.c_str(), &renderDevice);
            if (SUCCEEDED(result))
                result = ConfigureWasapiTrack(renderDevice.Get(), AUDCLNT_STREAMFLAGS_LOOPBACK, writer.Get(), systemAudioTrack);
        }
        if (SUCCEEDED(result) && config.captureMicrophone)
        {
            ComPtr<IMMDevice> microphoneDevice;
            if (config.microphoneDeviceId.empty())
                result = E_INVALIDARG;
            else
                result = audioEnumerator->GetDevice(config.microphoneDeviceId.c_str(), &microphoneDevice);
            if (SUCCEEDED(result))
                result = ConfigureWasapiTrack(microphoneDevice.Get(), 0, writer.Get(), microphoneTrack);
        }
        if (SUCCEEDED(result)) result = writer->BeginWriting();
        VideoEncoderKind selectedEncoderKind = VideoEncoderKind::Unknown;
        std::wstring selectedVideoEncoder;
        if (SUCCEEDED(result))
            result = InspectSelectedH264Encoder(writer.Get(), streamIndex, selectedEncoderKind, selectedVideoEncoder);
        if (SUCCEEDED(result) && config.videoEncoderPreference == VideoEncoderPreference::HardwareOnly &&
            selectedEncoderKind != VideoEncoderKind::Hardware)
            result = MF_E_TOPO_CODEC_NOT_FOUND;
        if (SUCCEEDED(result) && config.videoEncoderPreference == VideoEncoderPreference::SoftwareOnly &&
            selectedEncoderKind != VideoEncoderKind::Software)
            result = MF_E_TOPO_CODEC_NOT_FOUND;
        if (SUCCEEDED(result))
        {
            std::lock_guard lock(m_mutex);
            m_stats.videoEncoderName = selectedVideoEncoder;
            m_stats.videoEncoderKind = selectedEncoderKind;
            m_stats.hardwareVideoEncoder = selectedEncoderKind == VideoEncoderKind::Hardware;
        }
        if (SUCCEEDED(result) && config.captureSystemAudio)
        {
            result = systemAudioTrack.client->Start();
            systemAudioTrack.active = SUCCEEDED(result);
        }
        if (SUCCEEDED(result) && config.captureMicrophone)
        {
            result = microphoneTrack.client->Start();
            microphoneTrack.active = SUCCEEDED(result);
        }
        if (SUCCEEDED(result))
        {
            std::lock_guard lock(m_mutex);
            m_stats.systemAudioCaptured = systemAudioTrack.active;
            m_stats.microphoneCaptured = microphoneTrack.active;
        }
        if (FAILED(result))
        {
            if (result == MF_E_TOPO_CODEC_NOT_FOUND)
            {
                const wchar_t* policyError = config.videoEncoderPreference == VideoEncoderPreference::HardwareOnly
                    ? L"The selected encoder is not a verified hardware H.264 encoder; Hardware Only policy rejected it."
                    : (config.videoEncoderPreference == VideoEncoderPreference::SoftwareOnly
                        ? L"Media Foundation did not select a software H.264 encoder as requested."
                        : L"Media Foundation did not expose a verifiable H.264 encoder transform for the selected stream.");
                SetError(policyError);
            }
            else
                SetError(HResultMessage(L"Media Foundation screen recorder initialization", result));
            signalStartup(false);
        }
        else
        {
            started = true;
            signalStartup(true);
            const LONGLONG sessionQpc100ns = QueryQpc100ns();
            const auto framePeriod = std::chrono::nanoseconds(1'000'000'000LL / config.framesPerSecond);
            auto nextFrame = std::chrono::steady_clock::now();
            const std::size_t bufferBytes = static_cast<std::size_t>(config.width) * config.height * 4u;
            std::uint64_t frameIndex = 0;
            LONGLONG lastVideoSampleEnd = 0;
            while (!m_stopRequested.load(std::memory_order_acquire))
            {
                std::this_thread::sleep_until(nextFrame);
                if (m_stopRequested.load(std::memory_order_acquire)) break;
                HRESULT audioResult = WriteWasapiPackets(systemAudioTrack, writer.Get(), sessionQpc100ns);
                if (SUCCEEDED(audioResult)) audioResult = WriteWasapiPackets(microphoneTrack, writer.Get(), sessionQpc100ns);
                if (FAILED(audioResult)) { SetError(HResultMessage(L"Capturing or synchronizing audio", audioResult)); break; }
                const HRESULT captureResult = desktopCapture.CopyLatestFrame(capturedPixels, dxgiDeviceManager.Get(), dxgiResetToken);
                if (captureResult == S_FALSE) { nextFrame += framePeriod; continue; }
                if (FAILED(captureResult)) { SetError(HResultMessage(L"DXGI Desktop Duplication frame acquisition", captureResult)); break; }
                const std::size_t capturedBufferBytes = static_cast<std::size_t>(desktopCapture.width) * desktopCapture.height * 4u;
                if (capturedPixels.size() != capturedBufferBytes || config.width > desktopCapture.width || config.height > desktopCapture.height)
                { SetError(L"DXGI display dimensions do not cover the requested recording frame."); break; }
                ComPtr<IMFMediaBuffer> mediaBuffer;
                result = MFCreateMemoryBuffer(static_cast<DWORD>(bufferBytes), &mediaBuffer);
                BYTE* destination = nullptr;
                DWORD maximumLength = 0, currentLength = 0;
                if (SUCCEEDED(result)) result = mediaBuffer->Lock(&destination, &maximumLength, &currentLength);
                if (SUCCEEDED(result))
                {
                    if (maximumLength < bufferBytes) result = E_OUTOFMEMORY;
                    else
                    {
                        const std::size_t sourcePitch = static_cast<std::size_t>(desktopCapture.width) * 4u;
                        const std::size_t destinationPitch = static_cast<std::size_t>(config.width) * 4u;
                        const std::size_t sourceOffset =
                            static_cast<std::size_t>(config.regionY) * sourcePitch +
                            static_cast<std::size_t>(config.regionX) * 4u;
                        for (UINT y = 0; y < config.height; ++y)
                            std::memcpy(destination + static_cast<std::size_t>(y) * destinationPitch,
                                capturedPixels.data() + sourceOffset + static_cast<std::size_t>(y) * sourcePitch,
                                destinationPitch);
                    }
                    (void)mediaBuffer->Unlock();
                }
                if (SUCCEEDED(result)) result = mediaBuffer->SetCurrentLength(static_cast<DWORD>(bufferBytes));
                ComPtr<IMFSample> sample;
                if (SUCCEEDED(result)) result = MFCreateSample(&sample);
                if (SUCCEEDED(result)) result = sample->AddBuffer(mediaBuffer.Get());
                // Use the same QPC-derived 100-ns timeline as WASAPI instead of
                // synthesizing video time solely from the number of successfully written frames.
                const LONGLONG qpcNow = QueryQpc100ns();
                VideoFrameTiming timing{};
                if (qpcNow < 0 || sessionQpc100ns < 0 ||
                    !TryCalculateVideoFrameTiming(static_cast<std::uint64_t>(qpcNow),
                        static_cast<std::uint64_t>(sessionQpc100ns), config.framesPerSecond,
                        static_cast<std::uint64_t>(lastVideoSampleEnd), frameIndex + 1, timing))
                {
                    SetError(L"Could not calculate a valid monotonic video timestamp.");
                    break;
                }
                if (SUCCEEDED(result)) result = sample->SetSampleTime(static_cast<LONGLONG>(timing.sampleTime100ns));
                if (SUCCEEDED(result)) result = sample->SetSampleDuration(static_cast<LONGLONG>(timing.sampleDuration100ns));
                if (SUCCEEDED(result)) result = writer->WriteSample(streamIndex, sample.Get());
                if (FAILED(result)) { SetError(HResultMessage(L"Writing an encoded video frame", result)); break; }
                lastVideoSampleEnd = static_cast<LONGLONG>(timing.sampleTime100ns + timing.sampleDuration100ns);
                ++frameIndex;
                framesSubmitted = frameIndex;
                {
                    std::lock_guard lock(m_mutex);
                    m_stats.framesWritten = frameIndex;
                    m_stats.droppedFrames = (std::max)(m_stats.droppedFrames, timing.missedFrameIntervals);
                }
                nextFrame += framePeriod;
                const auto now = std::chrono::steady_clock::now();
                if (now > nextFrame + framePeriod * 2) nextFrame = now;
            }
        }
        if (systemAudioTrack.active) (void)systemAudioTrack.client->Stop();
        if (microphoneTrack.active) (void)microphoneTrack.client->Stop();
        HRESULT finalizeResult = S_OK;
        if (writer)
        {
            finalizeResult = writer->Finalize();
            if (FAILED(finalizeResult) && started)
                SetError(HResultMessage(L"Finalizing the MP4 recording", finalizeResult));
        }
        // Release the sink writer before reopening the completed file for validation.
        writer.Reset();
        if (started && SUCCEEDED(finalizeResult))
        {
            Detail::Mp4ValidationReport validation{};
            const std::uint32_t expectedAudioStreams =
                static_cast<std::uint32_t>(config.captureSystemAudio) +
                static_cast<std::uint32_t>(config.captureMicrophone);
            const HRESULT validationResult = Detail::ValidateFinalizedMp4(
                config.outputPath, config.width, config.height, config.framesPerSecond,
                framesSubmitted, expectedAudioStreams, validation);
            if (FAILED(validationResult))
            {
                SetError(validation.error.empty()
                    ? HResultMessage(L"Validating the finalized MP4 recording", validationResult)
                    : validation.error);
            }
            else
            {
                std::lock_guard validationLock(m_mutex);
                m_stats.mp4Validated = true;
                m_stats.mp4ValidationSummary =
                    L"MP4 validated: 1 H.264 video stream, " +
                    std::to_wstring(validation.audioStreams) + L" AAC audio stream(s), " +
                    std::to_wstring(validation.videoSamples) + L" video samples and " +
                    std::to_wstring(validation.audioSamples) + L" audio samples.";
            }
        }
        if (mediaFoundationStarted) MFShutdown();
        if (uninitializeCom) CoUninitialize();
        std::lock_guard lock(m_mutex);
        if (m_stats.state != RecordingState::Failed) m_stats.state = RecordingState::Idle;
    }
}
