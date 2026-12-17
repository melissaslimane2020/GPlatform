#include "GPlatform/Project/MediaMetadataExtractor.hpp"
#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cctype>
#include <system_error>
#include <array>
#include <iterator>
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

        std::string GuidName(REFGUID value)
        {
            wchar_t text[64]{};
            if (!StringFromGUID2(value, text, static_cast<int>(std::size(text)))) return {};
            const int required = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
            if (required <= 1) return {};
            std::string result(static_cast<std::size_t>(required), '\0');
            WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), required, nullptr, nullptr);
            result.pop_back();
            return result;
        }

        std::string WideToUtf8(const wchar_t* value)
        {
            if (!value) return {};
            const int required = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
            if (required <= 1) return {};
            std::string result(static_cast<std::size_t>(required), '\0');
            WideCharToMultiByte(CP_UTF8, 0, value, -1, result.data(), required, nullptr, nullptr);
            result.pop_back();
            return result;
        }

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
            return GuidName(subtype);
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
            ComPtr<IWICMetadataQueryReader> queryReader;
            if (SUCCEEDED(frame->GetMetadataQueryReader(&queryReader))) {
                IEnumString* enumerator = nullptr;
                if (SUCCEEDED(queryReader->GetEnumerator(&enumerator)) && enumerator) {
                    for (unsigned count = 0; count < 4096; ++count) {
                        LPOLESTR query = nullptr; ULONG fetched = 0;
                        if (enumerator->Next(1, &query, &fetched) != S_OK || fetched != 1) { if (query) CoTaskMemFree(query); break; }
                        PROPVARIANT value; PropVariantInit(&value);
                        if (SUCCEEDED(queryReader->GetMetadataByName(query, &value))) {
                            PWSTR text = nullptr;
                            if (SUCCEEDED(PropVariantToStringAlloc(value, &text)) && text) {
                                const auto key = WideToUtf8(query);
                                const auto encoded = WideToUtf8(text);
                                if (!key.empty() && !encoded.empty() && encoded.size() <= 16384)
                                    metadata.metadataTags.emplace_back(key, encoded);
                                CoTaskMemFree(text);
                            }
                        }
                        PropVariantClear(&value); CoTaskMemFree(query);
                    }
                    enumerator->Release();
                }
            }
            ComPtr<IWICColorContext> colorContext;
            if (SUCCEEDED(factory->CreateColorContext(&colorContext))) {
                IWICColorContext* contexts[] = { colorContext.Get() }; UINT actual = 0;
                if (SUCCEEDED(frame->GetColorContexts(1, contexts, &actual)) && actual == 1) {
                    UINT profileBytes = 0;
                    const HRESULT profileSizeResult = colorContext->GetProfileBytes(&profileBytes, nullptr);
                    if ((SUCCEEDED(profileSizeResult) || profileSizeResult == WINCODEC_ERR_INSUFFICIENTBUFFER) &&
                        profileBytes > 0 && profileBytes <= 4U * 1024U * 1024U) {
                        std::vector<BYTE> profile(profileBytes);
                        if (SUCCEEDED(colorContext->GetProfileBytes(&profileBytes, profile.data()))) {
                            static constexpr char hex[] = "0123456789abcdef";
                            std::string encodedProfile(static_cast<std::size_t>(profileBytes) * 2, '\0');
                            for (UINT i = 0; i < profileBytes; ++i) { encodedProfile[i * 2] = hex[profile[i] >> 4]; encodedProfile[i * 2 + 1] = hex[profile[i] & 0x0f]; }
                            metadata.metadataTags.emplace_back("ICC.ProfileHex", std::move(encodedProfile));
                            metadata.metadataTags.emplace_back("ICC.ProfileBytes", std::to_string(profileBytes));
                        }
                    }
                }
            }
            metadata.imageMetadataAvailable = true;
        }

        void ReadMediaFoundationMetadata(const std::filesystem::path& path, AssetMetadata& metadata)
        {
            if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_FULL))) return;
            struct Shutdown final { ~Shutdown() { MFShutdown(); } } shutdown;
            ComPtr<IMFSourceReader> reader;
            if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader))) return;

            // Ask Media Foundation for the presentation descriptor's actual stream count.
            DWORD streamCount = 0;
            ComPtr<IMFSourceResolver> resolver;
            ComPtr<IUnknown> sourceObject;
            MF_OBJECT_TYPE objectType = MF_OBJECT_INVALID;
            ComPtr<IMFMediaSource> mediaSource;
            ComPtr<IMFPresentationDescriptor> presentation;
            if (SUCCEEDED(MFCreateSourceResolver(&resolver)) &&
                SUCCEEDED(resolver->CreateObjectFromURL(path.c_str(), MF_RESOLUTION_MEDIASOURCE, nullptr,
                    &objectType, &sourceObject)) && objectType == MF_OBJECT_MEDIASOURCE &&
                SUCCEEDED(sourceObject.As(&mediaSource)) &&
                SUCCEEDED(mediaSource->CreatePresentationDescriptor(&presentation)))
                (void)presentation->GetStreamDescriptorCount(&streamCount);

            // Enumerate every stream reported by the source's presentation descriptor.
            for (DWORD streamIndex = 0; streamIndex < streamCount; ++streamIndex) {
                ComPtr<IMFMediaType> nativeType;
                const HRESULT streamResult = reader->GetNativeMediaType(streamIndex, 0, &nativeType);
                if (streamResult == MF_E_INVALIDSTREAMNUMBER) break;
                if (FAILED(streamResult)) continue;
                MediaStreamMetadata stream{}; stream.streamIndex = streamIndex;
                GUID major{}, subtype{};
                if (SUCCEEDED(nativeType->GetGUID(MF_MT_MAJOR_TYPE, &major)))
                    stream.majorType = major == MFMediaType_Video ? "Video" : major == MFMediaType_Audio ? "Audio" : GuidName(major);
                if (SUCCEEDED(nativeType->GetGUID(MF_MT_SUBTYPE, &subtype))) stream.codec = CodecName(subtype);
                (void)MFGetAttributeSize(nativeType.Get(), MF_MT_FRAME_SIZE, &stream.width, &stream.height);
                (void)MFGetAttributeRatio(nativeType.Get(), MF_MT_FRAME_RATE, &stream.frameRateNumerator, &stream.frameRateDenominator);
                UINT32 value = 0;
                if (SUCCEEDED(nativeType->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &value))) stream.sampleRate = value;
                if (SUCCEEDED(nativeType->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &value))) stream.channels = value;
                if (SUCCEEDED(nativeType->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &value))) stream.bitsPerSample = value;
                metadata.streams.push_back(std::move(stream));
            }
            if (!metadata.streams.empty()) metadata.mediaMetadataAvailable = true;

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
    bool ExtractAssetMetadata(const std::filesystem::path& path, MediaKind kind, AssetMetadata& metadata)
    {
        metadata = {};
        ComScope com;
        if (!com.IsUsable()) return false;
        if (kind == MediaKind::Image) ReadImageMetadata(path, metadata);
        else if (kind == MediaKind::Audio || kind == MediaKind::Video)
            ReadMediaFoundationMetadata(path, metadata);
        return metadata.imageMetadataAvailable || metadata.mediaMetadataAvailable;
    }

    MetadataExtractionResult ExtractMetadata(const MetadataExtractionRequest& request)
    {
        using Clock = std::chrono::steady_clock;
        const auto started = Clock::now();
        MetadataExtractionResult result{};
        result.detectedKind = request.declaredKind;

        auto addDiagnostic = [&result](MetadataDiagnosticCode code, std::string message, bool error)
        {
            result.diagnostics.push_back({code, std::move(message), error});
        };
        auto finish = [&result, started]()
        {
            result.elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - started);
            return result;
        };

        if (request.options.cancellation.stop_requested())
        {
            result.outcome = MetadataExtractionOutcome::Cancelled;
            addDiagnostic(MetadataDiagnosticCode::Cancelled, "Extraction was cancelled before opening the source.", true);
            return finish();
        }
        if (request.sourcePath.empty())
        {
            result.outcome = MetadataExtractionOutcome::InvalidInput;
            addDiagnostic(MetadataDiagnosticCode::EmptyPath, "The source path is empty.", true);
            return finish();
        }

        std::error_code error;
        const auto linkStatus = std::filesystem::symlink_status(request.sourcePath, error);
        if (error || !std::filesystem::exists(linkStatus))
        {
            result.outcome = MetadataExtractionOutcome::InvalidInput;
            addDiagnostic(MetadataDiagnosticCode::MissingFile, "The source does not exist or cannot be inspected.", true);
            return finish();
        }
        if (std::filesystem::is_symlink(linkStatus))
        {
            result.outcome = MetadataExtractionOutcome::InvalidInput;
            addDiagnostic(MetadataDiagnosticCode::SymbolicLinkRejected, "Symbolic-link media sources are rejected by the extraction boundary.", true);
            return finish();
        }
        if (!std::filesystem::is_regular_file(linkStatus))
        {
            result.outcome = MetadataExtractionOutcome::InvalidInput;
            addDiagnostic(MetadataDiagnosticCode::NotRegularFile, "The source is not a regular file.", true);
            return finish();
        }

        result.sourceSizeBytes = std::filesystem::file_size(request.sourcePath, error);
        if (error)
        {
            result.outcome = MetadataExtractionOutcome::InvalidInput;
            addDiagnostic(MetadataDiagnosticCode::MissingFile, "The source size could not be established.", true);
            return finish();
        }
        if (request.options.maximumInputBytes == 0 ||
            result.sourceSizeBytes > request.options.maximumInputBytes)
        {
            result.outcome = MetadataExtractionOutcome::InvalidInput;
            addDiagnostic(MetadataDiagnosticCode::InputTooLarge, "The source exceeds the configured input-byte limit.", true);
            return finish();
        }

        MediaKind kind = request.declaredKind;
        if (kind == MediaKind::Unknown)
        {
            auto extension = request.sourcePath.extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(),
                [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
            if (extension == ".png" || extension == ".jpg" || extension == ".jpeg" ||
                extension == ".bmp" || extension == ".tif" || extension == ".tiff" ||
                extension == ".gif" || extension == ".ico" || extension == ".webp")
                kind = MediaKind::Image;
            else if (extension == ".wav" || extension == ".mp3" || extension == ".ogg" ||
                extension == ".flac" || extension == ".aac" || extension == ".m4a" ||
                extension == ".wma" || extension == ".aiff")
                kind = MediaKind::Audio;
            else if (extension == ".mp4" || extension == ".mov" || extension == ".mkv" ||
                extension == ".avi" || extension == ".wmv" || extension == ".webm" ||
                extension == ".m4v")
                kind = MediaKind::Video;
        }
        result.detectedKind = kind;
        if (kind == MediaKind::Unknown)
        {
            result.outcome = MetadataExtractionOutcome::Unsupported;
            addDiagnostic(MetadataDiagnosticCode::UnsupportedKind, "No image/audio/video provider is registered for this source kind.", false);
            return finish();
        }

        result.providerId = kind == MediaKind::Image ? "windows.wic.image" : "windows.media-foundation.audio-video";
        result.providerVersion = "windows-sdk";
        if (request.options.cancellation.stop_requested())
        {
            result.outcome = MetadataExtractionOutcome::Cancelled;
            addDiagnostic(MetadataDiagnosticCode::Cancelled, "Extraction was cancelled before provider invocation.", true);
            return finish();
        }

        if (!ExtractAssetMetadata(request.sourcePath, kind, result.metadata))
        {
            result.outcome = MetadataExtractionOutcome::Failed;
            addDiagnostic(MetadataDiagnosticCode::ProviderFailure, "The selected Windows provider could not obtain usable metadata.", true);
            return finish();
        }

        bool truncated = false;
        std::uint64_t usedBytes = 0;
        std::vector<std::pair<std::string, std::string>> boundedTags;
        boundedTags.reserve(std::min<std::size_t>(result.metadata.metadataTags.size(), request.options.maximumTagCount));
        for (auto& tag : result.metadata.metadataTags)
        {
            if (request.options.cancellation.stop_requested())
            {
                result.outcome = MetadataExtractionOutcome::Cancelled;
                result.metadata.metadataTags = std::move(boundedTags);
                addDiagnostic(MetadataDiagnosticCode::Cancelled, "Extraction was cancelled while applying metadata limits.", true);
                return finish();
            }
            if (!request.options.retainIccProfile &&
                (tag.first == "ICC.ProfileHex" || tag.first == "ICC.ProfileBytes"))
            {
                truncated = true;
                continue;
            }
            const std::uint64_t tagBytes = static_cast<std::uint64_t>(tag.first.size()) + tag.second.size();
            if (boundedTags.size() >= request.options.maximumTagCount ||
                tag.second.size() > request.options.maximumTagValueBytes ||
                tagBytes > request.options.maximumMetadataBytes -
                    std::min(usedBytes, request.options.maximumMetadataBytes))
            {
                truncated = true;
                continue;
            }
            usedBytes += tagBytes;
            boundedTags.push_back(std::move(tag));
        }
        result.metadata.metadataTags = std::move(boundedTags);
        result.metadataBytes = usedBytes;

        if (request.options.cancellation.stop_requested())
        {
            result.outcome = MetadataExtractionOutcome::Cancelled;
            addDiagnostic(MetadataDiagnosticCode::Cancelled, "Extraction was cancelled before result publication.", true);
            return finish();
        }
        if (request.options.maximumDuration.count() > 0 &&
            Clock::now() - started > request.options.maximumDuration)
        {
            result.outcome = MetadataExtractionOutcome::TimedOut;
            addDiagnostic(MetadataDiagnosticCode::ProviderFailure,
                "Provider execution exceeded the requested duration; the synchronous Windows API call could not be preempted.", true);
            return finish();
        }
        if (truncated)
        {
            result.outcome = MetadataExtractionOutcome::Partial;
            addDiagnostic(MetadataDiagnosticCode::MetadataTruncated, "Metadata was truncated to the configured tag and byte limits.", false);
        }
        else
            result.outcome = MetadataExtractionOutcome::Success;
        return finish();
    }
}
