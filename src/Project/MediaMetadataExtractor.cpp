#include "GPlatform/Project/MediaMetadataExtractor.hpp"
#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <string>

namespace GPlatform::Project
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        class ComScope final
        {
        public:
            ComScope() : m_result(CoInitializeEx(nullptr, COINIT_MULTITHREADED)),
                m_uninitialize(SUCCEEDED(m_result)) {}
            ~ComScope() { if (m_uninitialize) CoUninitialize(); }
            bool IsUsable() const noexcept
            {
                return SUCCEEDED(m_result) || m_result == RPC_E_CHANGED_MODE;
            }
        private:
            HRESULT m_result;
            bool m_uninitialize;
        };

        std::string CodecName(REFGUID subtype)
        {
            if (subtype == MFVideoFormat_H264) return "H.264";
            if (subtype == MFVideoFormat_HEVC) return "HEVC";
            if (subtype == MFVideoFormat_MPEG2) return "MPEG-2";
            if (subtype == MFVideoFormat_WMV3) return "WMV3";
            if (subtype == MFAudioFormat_AAC) return "AAC";
            if (subtype == MFAudioFormat_MP3) return "MP3";
            if (subtype == MFAudioFormat_PCM) return "PCM";
            if (subtype == MFAudioFormat_Float) return "IEEE Float";
            if (subtype == MFAudioFormat_WMAudioV9) return "WMA";
            return "Unknown";
        }

        void ReadImageMetadata(const std::filesystem::path& path, AssetMetadata& metadata)
        {
            ComPtr<IWICImagingFactory> factory;
            if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(&factory)))) return;
            ComPtr<IWICBitmapDecoder> decoder;
            if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                WICDecodeMetadataCacheOnDemand, &decoder))) return;
            ComPtr<IWICBitmapFrameDecode> frame;
            if (FAILED(decoder->GetFrame(0, &frame))) return;
            UINT width = 0, height = 0;
            if (FAILED(frame->GetSize(&width, &height)) || width == 0 || height == 0) return;
            metadata.width = width;
            metadata.height = height;
            metadata.imageMetadataAvailable = true;
        }

        void ReadMediaFoundationMetadata(const std::filesystem::path& path, AssetMetadata& metadata)
        {
            if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_FULL))) return;
            struct Shutdown final { ~Shutdown() { MFShutdown(); } } shutdown;
            ComPtr<IMFSourceReader> reader;
            if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader))) return;

            PROPVARIANT duration;
            PropVariantInit(&duration);
            if (SUCCEEDED(reader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE,
                MF_PD_DURATION, &duration)) && duration.vt == VT_UI8)
                metadata.duration100ns = duration.uhVal.QuadPart;
            PropVariantClear(&duration);

            ComPtr<IMFMediaType> type;
            if (SUCCEEDED(reader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &type)))
            {
                UINT32 width = 0, height = 0, numerator = 0, denominator = 0;
                GUID subtype{};
                if (SUCCEEDED(type->GetGUID(MF_MT_SUBTYPE, &subtype)))
                    metadata.videoCodec = CodecName(subtype);
                if (SUCCEEDED(MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height)))
                {
                    metadata.width = width;
                    metadata.height = height;
                }
                if (SUCCEEDED(MFGetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, &numerator, &denominator)))
                {
                    metadata.frameRateNumerator = numerator;
                    metadata.frameRateDenominator = denominator;
                }
                metadata.mediaMetadataAvailable = true;
            }

            type.Reset();
            if (SUCCEEDED(reader->GetNativeMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &type)))
            {
                GUID subtype{};
                UINT32 value = 0;
                if (SUCCEEDED(type->GetGUID(MF_MT_SUBTYPE, &subtype)))
                    metadata.audioCodec = CodecName(subtype);
                if (SUCCEEDED(type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &value)))
                    metadata.audioSampleRate = value;
                if (SUCCEEDED(type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &value)))
                    metadata.audioChannels = value;
                if (SUCCEEDED(type->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &value)))
                    metadata.audioBitsPerSample = value;
                metadata.mediaMetadataAvailable = true;
            }
        }
    }

    // Kept in this translation unit so callers cannot accidentally mark guessed
    // metadata as authoritative. Media Foundation/WIC failures leave fields empty.
    bool ExtractAssetMetadata(const std::filesystem::path& path, AssetType type, AssetMetadata& metadata)
    {
        metadata = {};
        ComScope com;
        if (!com.IsUsable()) return false;
        if (type == AssetType::Texture) ReadImageMetadata(path, metadata);
        else if (type == AssetType::Audio || type == AssetType::Video)
            ReadMediaFoundationMetadata(path, metadata);
        return metadata.imageMetadataAvailable || metadata.mediaMetadataAvailable;
    }
}
