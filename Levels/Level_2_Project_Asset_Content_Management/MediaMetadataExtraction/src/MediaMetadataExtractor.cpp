#include "GPlatform/Project/MediaMetadataExtractor.hpp"
#include "GPlatform/Project/MetadataFieldParsers.hpp"
#include <Windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cctype>
#include <cwchar>
#include <system_error>
#include <fstream>
#include <initializer_list>
#include <array>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <type_traits>

namespace GPlatform::Project
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        constexpr std::uint64_t HardMaximumInputBytes = 4ULL * 1024ULL * 1024ULL * 1024ULL;
        constexpr std::uint64_t HardMaximumMetadataBytes = 64ULL * 1024ULL * 1024ULL;
        constexpr std::uint32_t HardMaximumTagCount = 4096;
        constexpr std::uint32_t HardMaximumStreamCount = 4096;
        constexpr std::uint32_t HardMaximumProvenanceFields = 8192;
        constexpr std::uint32_t HardMaximumTagValueBytes = 1024U * 1024U;
        constexpr std::uint32_t HardMaximumIccProfileBytes = 4U * 1024U * 1024U;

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

        // Keep a read-only handle open for the complete provider call. The
        // restrictive share mode prevents concurrent writers/deletion while
        // WIC or Media Foundation reopens the same path for decoding.
        class ReadOnlySourceHandle final
        {
        public:
            explicit ReadOnlySourceHandle(const std::filesystem::path& path)
                : m_handle(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr))
            {
            }
            ~ReadOnlySourceHandle()
            {
                if (m_handle != INVALID_HANDLE_VALUE) CloseHandle(m_handle);
            }
            ReadOnlySourceHandle(const ReadOnlySourceHandle&) = delete;
            ReadOnlySourceHandle& operator=(const ReadOnlySourceHandle&) = delete;

            [[nodiscard]] bool IsOpen() const noexcept
            {
                return m_handle != INVALID_HANDLE_VALUE;
            }
            [[nodiscard]] bool IsReparsePoint() const noexcept
            {
                if (!IsOpen()) return false;
                FILE_ATTRIBUTE_TAG_INFO info{};
                return GetFileInformationByHandleEx(m_handle, FileAttributeTagInfo,
                    &info, sizeof(info)) && (info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
            }
            [[nodiscard]] bool IsRegularFile() const noexcept
            {
                if (!IsOpen() || GetFileType(m_handle) != FILE_TYPE_DISK) return false;
                FILE_ATTRIBUTE_TAG_INFO info{};
                return GetFileInformationByHandleEx(m_handle, FileAttributeTagInfo,
                    &info, sizeof(info)) && (info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0 &&
                    (info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
            }
            [[nodiscard]] bool GetSize(std::uint64_t& size) const noexcept
            {
                LARGE_INTEGER value{};
                if (!IsOpen() || !GetFileSizeEx(m_handle, &value) || value.QuadPart < 0)
                    return false;
                size = static_cast<std::uint64_t>(value.QuadPart);
                return true;
            }

        private:
            HANDLE m_handle = INVALID_HANDLE_VALUE;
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
            const int required = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1, nullptr, 0, nullptr, nullptr);
            if (required <= 1) return {};
            std::string result(static_cast<std::size_t>(required), '\0');
            if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1,
                result.data(), required, nullptr, nullptr) != required)
                return {};
            result.pop_back();
            return result;
        }

        std::string PropVariantTypeName(VARTYPE type)
        {
            switch (type)
            {
            case VT_LPWSTR: return "VT_LPWSTR";
            case VT_LPSTR: return "VT_LPSTR";
            case VT_BSTR: return "VT_BSTR";
            case VT_I1: return "VT_I1";
            case VT_I2: return "VT_I2";
            case VT_I4: return "VT_I4";
            case VT_INT: return "VT_INT";
            case VT_I8: return "VT_I8";
            case VT_UI1: return "VT_UI1";
            case VT_UI2: return "VT_UI2";
            case VT_UI4: return "VT_UI4";
            case VT_UINT: return "VT_UINT";
            case VT_UI8: return "VT_UI8";
            case VT_R4: return "VT_R4";
            case VT_R8: return "VT_R8";
            case VT_BOOL: return "VT_BOOL";
            case (VT_VECTOR | VT_UI1): return "VT_VECTOR|VT_UI1";
            default: return "VARTYPE:" + std::to_string(type);
            }
        }

        bool MakeTypedMetadataValue(const PROPVARIANT& source, MetadataValue& value, const wchar_t* convertedText)
        {
            switch (source.vt)
            {
            case VT_LPWSTR:
                value = WideToUtf8(source.pwszVal);
                return !std::get<std::string>(value).empty();
            case VT_BSTR:
                value = WideToUtf8(source.bstrVal);
                return !std::get<std::string>(value).empty();
            case VT_LPSTR:
                value = WideToUtf8(convertedText);
                return !std::get<std::string>(value).empty();
            case VT_I1: value = static_cast<std::int64_t>(source.cVal); return true;
            case VT_I2: value = static_cast<std::int64_t>(source.iVal); return true;
            case VT_I4: value = static_cast<std::int64_t>(source.lVal); return true;
            case VT_INT: value = static_cast<std::int64_t>(source.intVal); return true;
            case VT_I8: value = static_cast<std::int64_t>(source.hVal.QuadPart); return true;
            case VT_UI1: value = static_cast<std::uint64_t>(source.bVal); return true;
            case VT_UI2: value = static_cast<std::uint64_t>(source.uiVal); return true;
            case VT_UI4: value = static_cast<std::uint64_t>(source.ulVal); return true;
            case VT_UINT: value = static_cast<std::uint64_t>(source.uintVal); return true;
            case VT_UI8: value = static_cast<std::uint64_t>(source.uhVal.QuadPart); return true;
            case VT_R4:
                if (!std::isfinite(source.fltVal)) return false;
                value = static_cast<double>(source.fltVal); return true;
            case VT_R8:
                if (!std::isfinite(source.dblVal)) return false;
                value = source.dblVal; return true;
            case VT_BOOL: value = source.boolVal == VARIANT_TRUE; return true;
            default: return false;
            }
        }

        std::pair<std::string, std::string> SplitMetadataQuery(const std::string& query)
        {
            const auto separator = query.find_last_of('/');
            if (separator == std::string::npos) return {{}, query};
            return {query.substr(0, separator), query.substr(separator + 1)};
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


        void AppendNormalizedImageTag(AssetMetadata& m,const std::string& key,const std::string& raw){
 const auto [ns,name]=SplitMetadataQuery(key);const auto value=MetadataFields::NormalizeTag(ns,name,raw);
 if(!value||*value==raw)return;m.typedMetadataTags.push_back({ns,"normalized/"+name,"GPlatform.FieldNormalizer",*value,raw});
}
bool ParseIccProfileHeader(const std::vector<BYTE>& b,IccProfileDescriptor& out){
 const std::vector<std::uint8_t> bytes(b.begin(),b.end());const auto h=MetadataFields::ParseIccHeader(bytes);if(!h)return false;
 out.declaredProfileBytes=h->declaredBytes;out.deviceClass=h->deviceClass;out.colorSpace=h->colorSpace;out.connectionSpace=h->connectionSpace;out.profileVersion=h->version;out.renderingIntent=h->renderingIntent;out.headerValid=true;return true;
}
        MediaKind HintMediaKindFromExtension(const std::filesystem::path& path)
        {
            auto extension = path.extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(),
                [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
            if (extension == ".png" || extension == ".jpg" || extension == ".jpeg" ||
                extension == ".bmp" || extension == ".tif" || extension == ".tiff" ||
                extension == ".gif" || extension == ".ico" || extension == ".webp")
                return MediaKind::Image;
            if (extension == ".wav" || extension == ".mp3" || extension == ".ogg" ||
                extension == ".flac" || extension == ".aac" || extension == ".m4a" ||
                extension == ".wma" || extension == ".aiff")
                return MediaKind::Audio;
            if (extension == ".mp4" || extension == ".mov" || extension == ".mkv" ||
                extension == ".avi" || extension == ".wmv" || extension == ".webm" ||
                extension == ".m4v")
                return MediaKind::Video;
            return MediaKind::Unknown;
        }

        MediaKind DetectMediaKindFromSignature(const std::filesystem::path& path)
        {
            std::array<unsigned char, 16> bytes{};
            std::ifstream input(path, std::ios::binary);
            if (!input) return MediaKind::Unknown;
            input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            const auto count = static_cast<std::size_t>(input.gcount());
            const auto starts = [&bytes, count](std::initializer_list<unsigned char> signature)
            {
                if (count < signature.size()) return false;
                return std::equal(signature.begin(), signature.end(), bytes.begin());
            };
            if (starts({0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a}) ||
                starts({0xff, 0xd8, 0xff}) || starts({'G','I','F','8','7','a'}) ||
                starts({'G','I','F','8','9','a'}) || starts({'B','M'}) ||
                starts({'I','I',0x2a,0x00}) || starts({'M','M',0x00,0x2a}) ||
                starts({0x00,0x00,0x01,0x00}))
                return MediaKind::Image;
            if (count >= 12 && bytes[0] == 'R' && bytes[1] == 'I' && bytes[2] == 'F' && bytes[3] == 'F')
            {
                if (bytes[8] == 'W' && bytes[9] == 'A' && bytes[10] == 'V' && bytes[11] == 'E')
                    return MediaKind::Audio;
                if (bytes[8] == 'A' && bytes[9] == 'V' && bytes[10] == 'I' && bytes[11] == ' ')
                    return MediaKind::Video;
                if (bytes[8] == 'W' && bytes[9] == 'E' && bytes[10] == 'B' && bytes[11] == 'P')
                    return MediaKind::Image;
            }
            if (starts({'f','L','a','C'}) || starts({'O','g','g','S'}) ||
                starts({'I','D','3'}) ||
                (count >= 2 && bytes[0] == 0xff && (bytes[1] & 0xe0) == 0xe0))
                return MediaKind::Audio;
            if (count >= 12 && bytes[0] == 'F' && bytes[1] == 'O' && bytes[2] == 'R' && bytes[3] == 'M' &&
                bytes[8] == 'A' && bytes[9] == 'I' && bytes[10] == 'F' && bytes[11] == 'F')
                return MediaKind::Audio;
            if (count >= 12 && bytes[4] == 'f' && bytes[5] == 't' && bytes[6] == 'y' && bytes[7] == 'p')
            {
                if ((bytes[8] == 'M' && bytes[9] == '4' &&
                    (bytes[10] == 'A' || bytes[10] == 'B' || bytes[10] == 'P') && bytes[11] == ' ') ||
                    (bytes[8] == 'm' && bytes[9] == '4' && bytes[10] == 'a' && bytes[11] == ' '))
                    return MediaKind::Audio;
                return MediaKind::AudioVideo;
            }
            if (starts({0x1a,0x45,0xdf,0xa3}) ||
                starts({0x30,0x26,0xb2,0x75,0x8e,0x66,0xcf,0x11,0xa6,0xd9,0x00,0xaa,0x00,0x62,0xce,0x6c}))
                return MediaKind::AudioVideo;
            return MediaKind::Unknown;
        }


        void ReadImageMetadata(const std::filesystem::path& path, AssetMetadata& metadata, std::uint32_t maximumTagCount, std::uint32_t maximumTagValueBytes, std::uint32_t maximumIccProfileBytes, std::uint64_t maximumMetadataBytes, bool retainIccProfile, std::stop_token cancellation, bool& truncated, bool& cancelled)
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
            std::uint64_t metadataBytes = 0;
            ComPtr<IWICMetadataQueryReader> queryReader;
            if (SUCCEEDED(frame->GetMetadataQueryReader(&queryReader))) {
                IEnumString* enumerator = nullptr;
                if (SUCCEEDED(queryReader->GetEnumerator(&enumerator)) && enumerator) {
                    for (std::uint32_t count = 0; count < maximumTagCount; ++count) {
                        if (cancellation.stop_requested()) { cancelled = true; break; }
                        LPOLESTR query = nullptr; ULONG fetched = 0;
                        if (enumerator->Next(1, &query, &fetched) != S_OK || fetched != 1) { if (query) CoTaskMemFree(query); break; }
                        const auto queryLength = wcsnlen_s(query, 4097);
                        if (queryLength == 0 || queryLength > 4096)
                        {
                            truncated = true;
                            CoTaskMemFree(query);
                            continue;
                        }
                        PROPVARIANT value; PropVariantInit(&value);
                        if (SUCCEEDED(queryReader->GetMetadataByName(query, &value))) {
                            std::array<wchar_t, 4096> boundedText{};
                            if (SUCCEEDED(PropVariantToString(value, boundedText.data(),
                                static_cast<UINT>(boundedText.size())))) {
                                const auto key = WideToUtf8(query);
                                const auto encoded = WideToUtf8(boundedText.data());
                                const std::uint64_t tagBytes = static_cast<std::uint64_t>(key.size()) * 2ULL +
                                    static_cast<std::uint64_t>(encoded.size()) * 2ULL + 64ULL;
                                const std::uint64_t remaining = maximumMetadataBytes -
                                    std::min(metadataBytes, maximumMetadataBytes);
                                if (key.empty())
                                    truncated = true;
                                else if (!encoded.empty())
                                {
                                    if (encoded.size() <= maximumTagValueBytes && tagBytes <= remaining)
                                    {
                                        metadataBytes += tagBytes;
                                        metadata.metadataTags.emplace_back(key, encoded);
                                        AppendNormalizedImageTag(metadata, key, encoded);
                                        MetadataValue typedValue{};
                                        if (MakeTypedMetadataValue(value, typedValue, boundedText.data()))
                                        {
                                            const auto [nameSpace, tagName] = SplitMetadataQuery(key);
                                            metadata.typedMetadataTags.push_back({nameSpace, tagName,
                                                PropVariantTypeName(value.vt), std::move(typedValue), encoded});
                                        }
                                        else
                                        {
                                            // Unsupported PROPVARIANT kinds retain their safe text view
                                            // without pretending that the original native type was decoded.
                                            metadata.typedMetadataTags.push_back({SplitMetadataQuery(key).first,
                                                SplitMetadataQuery(key).second, PropVariantTypeName(value.vt),
                                                encoded, encoded});
                                        }
                                    }
                                    else
                                        truncated = true;
                                }
                                else if (boundedText[0] != L'\0')
                                    truncated = true; // Non-empty source text that failed strict UTF-8 conversion.
                            }
                            else
                                truncated = true;
                        }
                        PropVariantClear(&value); CoTaskMemFree(query);
                    }
                    LPOLESTR extraQuery = nullptr;
                    ULONG extraFetched = 0;
                    if (enumerator->Next(1, &extraQuery, &extraFetched) == S_OK && extraFetched == 1)
                    {
                        truncated = true;
                        CoTaskMemFree(extraQuery);
                    }
                    enumerator->Release();
                }
            }
            if (cancelled) return;
            if (retainIccProfile)
            {
            ComPtr<IWICColorContext> colorContext;
            if (SUCCEEDED(factory->CreateColorContext(&colorContext))) {
                IWICColorContext* contexts[] = { colorContext.Get() }; UINT actual = 0;
                if (SUCCEEDED(frame->GetColorContexts(1, contexts, &actual)) && actual == 1) {
                    UINT profileBytes = 0;
                    const HRESULT profileSizeResult = colorContext->GetProfileBytes(0, nullptr, &profileBytes);
                    if ((SUCCEEDED(profileSizeResult) || profileSizeResult == WINCODEC_ERR_INSUFFICIENTBUFFER) &&
                        profileBytes > maximumIccProfileBytes)
                        truncated = true;
                    const std::uint64_t encodedProfileBytes = static_cast<std::uint64_t>(profileBytes) * 2ULL;
                    const std::uint64_t profileTagBytes = std::string_view("ICC.ProfileHex").size() +
                        encodedProfileBytes + profileBytes +
                        std::string_view("ICC.ProfileBytes").size() + 80ULL;
                    const std::uint64_t remaining = maximumMetadataBytes -
                        std::min(metadataBytes, maximumMetadataBytes);
                    const auto retainedTagCount = metadata.metadataTags.size();
                    const bool tagSlotsAvailable = retainedTagCount <= maximumTagCount &&
                        static_cast<std::uint64_t>(maximumTagCount) - retainedTagCount >= 2ULL;
                    if ((SUCCEEDED(profileSizeResult) || profileSizeResult == WINCODEC_ERR_INSUFFICIENTBUFFER) &&
                        profileBytes > 0 && profileBytes <= maximumIccProfileBytes &&
                        tagSlotsAvailable && encodedProfileBytes <= remaining && profileTagBytes <= remaining) {
                        std::vector<BYTE> profile(profileBytes);
                        if (SUCCEEDED(colorContext->GetProfileBytes(profileBytes, profile.data(), &profileBytes))) {
                            static constexpr char hex[] = "0123456789abcdef";
                            std::string encodedProfile(static_cast<std::size_t>(profileBytes) * 2, '\0');
                            for (UINT i = 0; i < profileBytes; ++i) { encodedProfile[i * 2] = hex[profile[i] >> 4]; encodedProfile[i * 2 + 1] = hex[profile[i] & 0x0f]; }
                            metadataBytes += profileTagBytes;
                            metadata.metadataTags.emplace_back("ICC.ProfileHex", std::move(encodedProfile));
                            metadata.metadataTags.emplace_back("ICC.ProfileBytes", std::to_string(profileBytes));
                            metadata.typedMetadataTags.push_back({"ICC", "Profile", "VT_VECTOR|VT_UI1",
                                std::vector<std::uint8_t>(profile.begin(), profile.end()), {}});
                            (void)ParseIccProfileHeader(profile, metadata.iccProfile);
                            metadata.imageColorSpace = metadata.iccProfile.colorSpace;
                        }
                    }
                    else if ((SUCCEEDED(profileSizeResult) || profileSizeResult == WINCODEC_ERR_INSUFFICIENTBUFFER) &&
                        profileBytes > 0)
                        truncated = true;
                }
            }
            }
            metadata.imageMetadataAvailable = true;
        }

        void ReadMediaFoundationMetadata(const std::filesystem::path& path, AssetMetadata& metadata, std::uint32_t maximumStreamCount, std::stop_token cancellation, bool& truncated, bool& cancelled)
        {
            if (cancellation.stop_requested()) { cancelled = true; return; }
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
            struct MediaSourceShutdown final
            {
                ComPtr<IMFMediaSource>& source;
                ~MediaSourceShutdown() { if (source) (void)source->Shutdown(); }
            } mediaSourceShutdown{mediaSource};
            ComPtr<IMFPresentationDescriptor> presentation;
            if (SUCCEEDED(MFCreateSourceResolver(&resolver)) &&
                SUCCEEDED(resolver->CreateObjectFromURL(path.c_str(), MF_RESOLUTION_MEDIASOURCE, nullptr,
                    &objectType, &sourceObject)) && objectType == MF_OBJECT_MEDIASOURCE &&
                SUCCEEDED(sourceObject.As(&mediaSource)) &&
                SUCCEEDED(mediaSource->CreatePresentationDescriptor(&presentation)))
                (void)presentation->GetStreamDescriptorCount(&streamCount);

            // Enumerate every stream reported by the source's presentation descriptor.
            if (streamCount > maximumStreamCount) truncated = true;
            const DWORD boundedStreamCount = std::min(streamCount, static_cast<DWORD>(maximumStreamCount));
            for (DWORD descriptorIndex = 0; descriptorIndex < boundedStreamCount; ++descriptorIndex) {
                if (cancellation.stop_requested()) { cancelled = true; return; }
                if (!presentation) continue;
                BOOL selected = FALSE;
                ComPtr<IMFStreamDescriptor> streamDescriptor;
                if (FAILED(presentation->GetStreamDescriptorByIndex(
                    descriptorIndex, &selected, &streamDescriptor)) || !streamDescriptor)
                    continue;
                DWORD streamIndex = 0;
                if (FAILED(streamDescriptor->GetStreamIdentifier(&streamIndex))) continue;
                ComPtr<IMFMediaType> nativeType;
                const HRESULT streamResult = reader->GetNativeMediaType(streamIndex, 0, &nativeType);
                if (streamResult == MF_E_INVALIDSTREAMNUMBER) continue;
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
                if (SUCCEEDED(nativeType->GetUINT32(MF_MT_AVG_BITRATE, &value))) stream.averageBitrate = value;
                if (SUCCEEDED(nativeType->GetUINT32(MF_MT_AUDIO_CHANNEL_MASK, &value))) stream.channelMask = value;
                const auto channelLayout = MetadataFields::DescribeChannelLayout(stream.channelMask, stream.channels);
                if (!channelLayout.empty()) metadata.typedMetadataTags.push_back({"MediaFoundation",
                    "normalized/channelLayout/" + std::to_string(stream.streamIndex),
                    "GPlatform.FieldNormalizer", channelLayout, std::to_string(stream.channelMask)});
                if (SUCCEEDED(nativeType->GetUINT32(MF_MT_VIDEO_PRIMARIES, &value))) stream.colorPrimaries = std::to_string(value);
                if (SUCCEEDED(nativeType->GetUINT32(MF_MT_TRANSFER_FUNCTION, &value))) {
                    stream.transferFunction = MetadataFields::DescribeHdrTransfer(value, value == MFVideoTransFunc_2084, value == MFVideoTransFunc_HLG);
                    stream.hdrTransfer = value == MFVideoTransFunc_2084 || value == MFVideoTransFunc_HLG;
                    metadata.hdrContent = metadata.hdrContent || stream.hdrTransfer;
                }
                if (SUCCEEDED(nativeType->GetUINT32(MF_MT_YUV_MATRIX, &value))) stream.yuvMatrix = std::to_string(value);
                if (SUCCEEDED(nativeType->GetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, &value))) stream.nominalRange = std::to_string(value);

                metadata.averageBitrate = std::max(metadata.averageBitrate, stream.averageBitrate);
                metadata.audioChannelMask |= stream.channelMask;
                if (stream.averageBitrate) {
                    const auto parsedBitrate = MetadataFields::ParseBitrate(std::to_string(stream.averageBitrate));
                    if (parsedBitrate) metadata.typedMetadataTags.push_back({"MediaFoundation", "normalized/averageBitrate/" + std::to_string(stream.streamIndex),
                        "GPlatform.FieldNormalizer", MetadataFields::FormatBitrate(*parsedBitrate), std::to_string(*parsedBitrate)});
                }
                metadata.streams.push_back(std::move(stream));
            }
            if (!metadata.streams.empty()) metadata.mediaMetadataAvailable = true;
            if (cancellation.stop_requested()) { cancelled = true; return; }

            // MF_PD_DURATION is a presentation-descriptor attribute, not a stream
            // descriptor attribute. Measure each stream independently by consuming
            // that stream's samples and taking max(timestamp + sample duration).
            // A duration is published only after EOS, so a bounded partial scan is
            // never mistaken for a complete stream duration.
            constexpr std::uint32_t HardMaximumDurationSamplesPerStream = 1000000;
            for (auto& stream : metadata.streams)
            {
                if (cancellation.stop_requested()) { cancelled = true; return; }
                if (FAILED(reader->SetStreamSelection(stream.streamIndex, TRUE))) continue;
                std::uint64_t measuredEnd = 0;
                bool reachedEndOfStream = false;
                bool everySampleHasDuration = true;
                std::uint32_t sampleCount = 0;
                std::uint32_t readCount = 0;
                while (readCount < HardMaximumDurationSamplesPerStream)
                {
                    ++readCount;
                    if (cancellation.stop_requested()) { cancelled = true; return; }
                    DWORD actualStreamIndex = 0, streamFlags = 0;
                    LONGLONG timestamp = 0;
                    ComPtr<IMFSample> sample;
                    const HRESULT readResult = reader->ReadSample(stream.streamIndex, 0,
                        &actualStreamIndex, &streamFlags, &timestamp, &sample);
                    if (FAILED(readResult) || actualStreamIndex != stream.streamIndex) break;
                    if (sample)
                    {
                        ++sampleCount;
                        LONGLONG sampleDuration = 0;
                        if (timestamp >= 0 && SUCCEEDED(sample->GetSampleDuration(&sampleDuration)) &&
                            sampleDuration >= 0)
                        {
                            const auto start = static_cast<std::uint64_t>(timestamp);
                            const auto length = static_cast<std::uint64_t>(sampleDuration);
                            const auto end = length > (std::numeric_limits<std::uint64_t>::max)() - start
                                ? (std::numeric_limits<std::uint64_t>::max)() : start + length;
                            measuredEnd = std::max(measuredEnd, end);
                        }
                        else
                        {
                            everySampleHasDuration = false;
                        }
                    }
                    if ((streamFlags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
                    {
                        reachedEndOfStream = true;
                        break;
                    }
                }
                if (!reachedEndOfStream && readCount >= HardMaximumDurationSamplesPerStream)
                    truncated = true;
                if (reachedEndOfStream && everySampleHasDuration && sampleCount != 0)
                    stream.duration100ns = measuredEnd;
            }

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
                if (SUCCEEDED(type->GetUINT32(MF_MT_AVG_BITRATE, &value)))
                    metadata.averageBitrate = std::max(metadata.averageBitrate, value);
                if (SUCCEEDED(type->GetUINT32(MF_MT_AUDIO_CHANNEL_MASK, &value)))
                    metadata.audioChannelMask = value;
                metadata.mediaMetadataAvailable = true;
            }
        }

        bool ExtractUsingProviders(const std::filesystem::path& path, MediaKind kind,
            AssetMetadata& metadata, std::uint32_t maximumTagCount, std::uint32_t maximumTagValueBytes,
            std::uint32_t maximumIccProfileBytes, std::uint64_t maximumMetadataBytes, bool retainIccProfile, std::uint32_t maximumStreamCount,
            std::stop_token cancellation, bool& truncated, bool& cancelled)
        {
            metadata = {};
            ComScope com;
            if (!com.IsUsable()) return false;
            if (kind == MediaKind::Image)
                ReadImageMetadata(path, metadata, maximumTagCount, maximumTagValueBytes, maximumIccProfileBytes, maximumMetadataBytes, retainIccProfile, cancellation, truncated, cancelled);
            else if (kind == MediaKind::Audio || kind == MediaKind::Video || kind == MediaKind::AudioVideo)
                ReadMediaFoundationMetadata(path, metadata, maximumStreamCount, cancellation, truncated, cancelled);
            return metadata.imageMetadataAvailable || metadata.mediaMetadataAvailable;
        }
    }

    // Kept in this translation unit so callers cannot accidentally mark guessed
    // metadata as authoritative. Media Foundation/WIC failures leave fields empty.
    bool ExtractAssetMetadata(const std::filesystem::path& path, MediaKind kind, AssetMetadata& metadata)
    {
        MetadataExtractionRequest request{};
        request.sourcePath = path;
        request.declaredKind = kind;
        auto result = ExtractMetadata(request);
        const bool hasUsableMetadata = result.HasUsableMetadata();
        metadata = std::move(result.metadata);
        return hasUsableMetadata;
    }

    MetadataExtractionResult ExtractMetadata(const MetadataExtractionRequest& request)
    {
        using Clock = std::chrono::steady_clock;
        const auto started = Clock::now();
        MetadataExtractionResult result{};
        result.detectedKind = MediaKind::Unknown;

        auto addDiagnostic = [&result](MetadataDiagnosticCode code, std::string message, bool error)
        {
            result.diagnostics.push_back({code, std::move(message), error});
        };
        auto finish = [&result, started]()
        {
            result.elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - started);
            return std::move(result);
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

        if (request.options.maximumInputBytes > HardMaximumInputBytes ||
            request.options.maximumMetadataBytes > HardMaximumMetadataBytes ||
            request.options.maximumTagCount > HardMaximumTagCount ||
            request.options.maximumStreamCount > HardMaximumStreamCount ||
            request.options.maximumProvenanceFields > HardMaximumProvenanceFields ||
            request.options.maximumTagValueBytes > HardMaximumTagValueBytes ||
            request.options.maximumIccProfileBytes > HardMaximumIccProfileBytes)
        {
            result.outcome = MetadataExtractionOutcome::InvalidInput;
            addDiagnostic(MetadataDiagnosticCode::InvalidOptions,
                "One or more requested resource limits exceed the extractor's hard safety ceilings.", true);
            return finish();
        }

        ReadOnlySourceHandle sourceHandle(request.sourcePath);
        if (!sourceHandle.IsOpen())
        {
            result.outcome = MetadataExtractionOutcome::InvalidInput;
            addDiagnostic(MetadataDiagnosticCode::MissingFile,
                "The source could not be opened read-only without concurrent write/delete sharing.", true);
            return finish();
        }
        if (sourceHandle.IsReparsePoint())
        {
            result.outcome = MetadataExtractionOutcome::InvalidInput;
            addDiagnostic(MetadataDiagnosticCode::SymbolicLinkRejected,
                "Reparse-point media sources are rejected.", true);
            return finish();
        }
        if (!sourceHandle.IsRegularFile())
        {
            result.outcome = MetadataExtractionOutcome::InvalidInput;
            addDiagnostic(MetadataDiagnosticCode::NotRegularFile,
                "Directories and non-disk source objects are rejected.", true);
            return finish();
        }
        if (!sourceHandle.GetSize(result.sourceSizeBytes))
        {
            result.outcome = MetadataExtractionOutcome::InvalidInput;
            addDiagnostic(MetadataDiagnosticCode::MissingFile, "The source size could not be established from its open handle.", true);
            return finish();
        }
        if (request.options.maximumInputBytes == 0 ||
            result.sourceSizeBytes > request.options.maximumInputBytes)
        {
            result.outcome = MetadataExtractionOutcome::InvalidInput;
            addDiagnostic(MetadataDiagnosticCode::InputTooLarge, "The source exceeds the configured input-byte limit.", true);
            return finish();
        }

        const MediaKind kind = DetectMediaKindFromSignature(request.sourcePath);
        result.detectedKind = kind;
        const MediaKind hintKind = request.declaredKind != MediaKind::Unknown
            ? request.declaredKind : HintMediaKindFromExtension(request.sourcePath);
        const bool hintCompatible = kind == MediaKind::AudioVideo &&
            (hintKind == MediaKind::Audio || hintKind == MediaKind::Video);
        if (kind != MediaKind::Unknown && hintKind != MediaKind::Unknown &&
            hintKind != kind && !hintCompatible)
        {
            const auto code = request.declaredKind != MediaKind::Unknown
                ? MetadataDiagnosticCode::DeclaredKindMismatch
                : MetadataDiagnosticCode::ExtensionKindMismatch;
            addDiagnostic(code,
                "The source signature disagrees with the declared/extension media-kind hint; the detected kind takes precedence.", false);
        }
        if (kind == MediaKind::Unknown)
        {
            result.outcome = MetadataExtractionOutcome::Unsupported;
            addDiagnostic(MetadataDiagnosticCode::UnsupportedKind, "No image/audio/video provider is registered for this source kind.", false);
            return finish();
        }

        result.providerId = kind == MediaKind::Image ? "windows.wic.image" : "windows.media-foundation.audio-video";
        if (request.options.cancellation.stop_requested())
        {
            result.outcome = MetadataExtractionOutcome::Cancelled;
            addDiagnostic(MetadataDiagnosticCode::Cancelled, "Extraction was cancelled before provider invocation.", true);
            return finish();
        }

        bool truncated = false;
        bool providerCancelled = false;
        if (!ExtractUsingProviders(request.sourcePath, kind, result.metadata,
            request.options.maximumTagCount, request.options.maximumTagValueBytes,
            request.options.maximumIccProfileBytes, request.options.maximumMetadataBytes,
            request.options.retainIccProfile, request.options.maximumStreamCount,
            request.options.cancellation, truncated, providerCancelled))
        {
            if (providerCancelled || request.options.cancellation.stop_requested())
            {
                result.outcome = MetadataExtractionOutcome::Cancelled;
                addDiagnostic(MetadataDiagnosticCode::Cancelled, "Extraction was cancelled during provider enumeration.", true);
                return finish();
            }
            result.outcome = MetadataExtractionOutcome::Failed;
            addDiagnostic(MetadataDiagnosticCode::ProviderFailure, "The selected Windows provider could not obtain usable metadata.", true);
            return finish();
        }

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
            const std::uint64_t tagBytes = static_cast<std::uint64_t>(tag.first.size()) + tag.second.size();
            const bool isIccPayload = tag.first == "ICC.ProfileHex";
            const bool oversizedIcc = isIccPayload &&
                tag.second.size() / 2U > request.options.maximumIccProfileBytes;
            const std::uint64_t valueLimit = isIccPayload
                ? static_cast<std::uint64_t>(request.options.maximumIccProfileBytes) * 2ULL
                : request.options.maximumTagValueBytes;
            if (oversizedIcc || boundedTags.size() >= request.options.maximumTagCount ||
                tag.second.size() > valueLimit ||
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

        std::vector<MetadataTag> boundedTypedTags;
        boundedTypedTags.reserve(std::min<std::size_t>(
            result.metadata.typedMetadataTags.size(), request.options.maximumTagCount));
        for (auto& tag : result.metadata.typedMetadataTags)
        {
            std::uint64_t valueBytes = 0;
            std::visit([&valueBytes](const auto& value)
            {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, std::string>) valueBytes = value.size();
                else if constexpr (std::is_same_v<T, std::vector<std::uint8_t>>) valueBytes = value.size();
                else valueBytes = sizeof(T);
            }, tag.value);
            const std::uint64_t tagBytes = tag.nameSpace.size() + tag.key.size() +
                tag.sourceType.size() + tag.rawText.size() + valueBytes;
            if (boundedTypedTags.size() >= request.options.maximumTagCount ||
                tagBytes > request.options.maximumMetadataBytes -
                    std::min(usedBytes, request.options.maximumMetadataBytes))
            {
                truncated = true;
                continue;
            }
            usedBytes += tagBytes;
            boundedTypedTags.push_back(std::move(tag));
        }
        result.metadata.typedMetadataTags = std::move(boundedTypedTags);
        result.metadataBytes = usedBytes;

        bool hasInvalidFields = false;
        auto appendProvenance = [&](std::string field, std::string sourceNamespace,
            std::string sourceKey, std::string value, std::string unit,
            MetadataFieldStatus status, bool hasStreamIndex = false,
            std::uint32_t streamIndex = 0)
        {
            if (result.metadata.fieldProvenance.size() >= request.options.maximumProvenanceFields)
            {
                truncated = true;
                return;
            }
            if (status == MetadataFieldStatus::Missing) value.clear();
            const std::uint64_t recordBytes = field.size() + sourceNamespace.size() +
                sourceKey.size() + value.size() * 2ULL + unit.size() + result.providerId.size();
            const std::uint64_t remaining = request.options.maximumMetadataBytes -
                std::min(result.metadataBytes, request.options.maximumMetadataBytes);
            if (recordBytes > remaining)
            {
                truncated = true;
                return;
            }
            MetadataFieldProvenance provenance{};
            provenance.fieldName = std::move(field);
            provenance.providerId = result.providerId;
            provenance.sourceNamespace = std::move(sourceNamespace);
            provenance.sourceKey = std::move(sourceKey);
            provenance.rawValue = value;
            provenance.normalizedValue = std::move(value);
            provenance.unit = std::move(unit);
            provenance.status = status;
            provenance.hasSourceStreamIndex = hasStreamIndex;
            provenance.sourceStreamIndex = streamIndex;
            result.metadataBytes += recordBytes;
            result.metadata.fieldProvenance.push_back(std::move(provenance));
        };

        if (result.detectedKind == MediaKind::Image)
        {
            appendProvenance("image.width", "IWICBitmapFrameDecode", "GetSize.width",
                std::to_string(result.metadata.width), "pixels",
                result.metadata.width ? MetadataFieldStatus::Present : MetadataFieldStatus::Missing);
            if (result.metadata.iccProfile.headerValid)
            {
                appendProvenance("image.icc.deviceClass", "ICC.Profile", "header.deviceClass",
                    result.metadata.iccProfile.deviceClass, "", MetadataFieldStatus::Present);
                appendProvenance("image.icc.colorSpace", "ICC.Profile", "header.colorSpace",
                    result.metadata.iccProfile.colorSpace, "", MetadataFieldStatus::Present);
                appendProvenance("image.icc.connectionSpace", "ICC.Profile", "header.connectionSpace",
                    result.metadata.iccProfile.connectionSpace, "", MetadataFieldStatus::Present);
                appendProvenance("image.icc.version", "ICC.Profile", "header.version",
                    result.metadata.iccProfile.profileVersion, "", MetadataFieldStatus::Present);
                appendProvenance("image.icc.renderingIntent", "ICC.Profile", "header.renderingIntent",
                    result.metadata.iccProfile.renderingIntent, "", MetadataFieldStatus::Present);
            }
            appendProvenance("image.height", "IWICBitmapFrameDecode", "GetSize.height",
                std::to_string(result.metadata.height), "pixels",
                result.metadata.height ? MetadataFieldStatus::Present : MetadataFieldStatus::Missing);
            for (const auto& tag : result.metadata.metadataTags)
            {
                if (tag.first == "ICC.ProfileHex") continue;
                appendProvenance("image.tag", "WIC.MetadataQueryReader", tag.first,
                    tag.second, "", MetadataFieldStatus::Present);
            }
        }
        else
        {
            appendProvenance("media.duration", "IMFSourceReader", "MF_PD_DURATION",
                std::to_string(result.metadata.duration100ns), "100ns",
                result.metadata.duration100ns ? MetadataFieldStatus::Present : MetadataFieldStatus::Missing);
            for (const auto& stream : result.metadata.streams)
            {
                const auto index = stream.streamIndex;
                const auto ns = std::string("IMFMediaType");
                appendProvenance("stream.codec", ns, "MF_MT_SUBTYPE", stream.codec, "",
                    stream.codec.empty() ? MetadataFieldStatus::Missing : MetadataFieldStatus::Present, true, index);
                appendProvenance("stream.duration", "IMFSample", "sample timestamp + sample duration",
                    std::to_string(stream.duration100ns), "100ns",
                    stream.duration100ns ? MetadataFieldStatus::Present : MetadataFieldStatus::Missing, true, index);
                appendProvenance("stream.colorPrimaries", ns, "MF_MT_VIDEO_PRIMARIES", stream.colorPrimaries, "MF-video-enum",
                    stream.colorPrimaries.empty() ? MetadataFieldStatus::Missing : MetadataFieldStatus::Present, true, index);
                appendProvenance("stream.yuvMatrix", ns, "MF_MT_YUV_MATRIX", stream.yuvMatrix, "MF-video-enum",
                    stream.yuvMatrix.empty() ? MetadataFieldStatus::Missing : MetadataFieldStatus::Present, true, index);
                appendProvenance("stream.nominalRange", ns, "MF_MT_VIDEO_NOMINAL_RANGE", stream.nominalRange, "MF-video-enum",
                    stream.nominalRange.empty() ? MetadataFieldStatus::Missing : MetadataFieldStatus::Present, true, index);
                appendProvenance("stream.averageBitrate", ns, "MF_MT_AVG_BITRATE",
                    std::to_string(stream.averageBitrate), "bits/s",
                    stream.averageBitrate ? MetadataFieldStatus::Present : MetadataFieldStatus::Missing, true, index);
                const auto channelLayout = MetadataFields::DescribeChannelLayout(stream.channelMask, stream.channels);
                appendProvenance("stream.channelLayout", ns, "MF_MT_AUDIO_CHANNEL_MASK", channelLayout, "speaker-layout",
                    channelLayout.empty() ? MetadataFieldStatus::Missing : MetadataFieldStatus::Present, true, index);
                appendProvenance("stream.hdrTransfer", ns, "MF_MT_TRANSFER_FUNCTION", stream.transferFunction, "transfer-function",
                    stream.transferFunction.empty() ? MetadataFieldStatus::Missing : MetadataFieldStatus::Present, true, index);
                appendProvenance("stream.channelMask", ns, "MF_MT_AUDIO_CHANNEL_MASK",
                    std::to_string(stream.channelMask), "speaker-mask",
                    stream.channelMask ? MetadataFieldStatus::Present : MetadataFieldStatus::Missing, true, index);
                const bool invalidVideoDimensions = stream.majorType == "Video" &&
                    ((stream.width == 0) != (stream.height == 0));
                const bool invalidFrameRate = (stream.frameRateNumerator == 0) !=
                    (stream.frameRateDenominator == 0);
                if (invalidVideoDimensions)
                {
                    hasInvalidFields = true;
                    addDiagnostic(MetadataDiagnosticCode::InvalidMetadataValue,
                        "A video stream reported only one dimension; both width and height must be present together.", false);
                }
                if (invalidFrameRate)
                {
                    hasInvalidFields = true;
                    addDiagnostic(MetadataDiagnosticCode::InvalidMetadataValue,
                        "A stream reported an incomplete frame-rate rational; numerator and denominator must both be zero or both be nonzero.", false);
                }
                appendProvenance("stream.width", ns, "MF_MT_FRAME_SIZE.width", std::to_string(stream.width), "pixels",
                    invalidVideoDimensions ? MetadataFieldStatus::Invalid :
                        (stream.width ? MetadataFieldStatus::Present : MetadataFieldStatus::Missing), true, index);
                appendProvenance("stream.height", ns, "MF_MT_FRAME_SIZE.height", std::to_string(stream.height), "pixels",
                    invalidVideoDimensions ? MetadataFieldStatus::Invalid :
                        (stream.height ? MetadataFieldStatus::Present : MetadataFieldStatus::Missing), true, index);
                appendProvenance("stream.frameRateNumerator", ns, "MF_MT_FRAME_RATE.numerator",
                    std::to_string(stream.frameRateNumerator), "frames/second numerator",
                    invalidFrameRate ? MetadataFieldStatus::Invalid :
                        (stream.frameRateNumerator ? MetadataFieldStatus::Present : MetadataFieldStatus::Missing), true, index);
                appendProvenance("stream.frameRateDenominator", ns, "MF_MT_FRAME_RATE.denominator",
                    std::to_string(stream.frameRateDenominator), "frames/second denominator",
                    invalidFrameRate ? MetadataFieldStatus::Invalid :
                        (stream.frameRateDenominator ? MetadataFieldStatus::Present : MetadataFieldStatus::Missing), true, index);
                appendProvenance("stream.sampleRate", ns, "MF_MT_AUDIO_SAMPLES_PER_SECOND",
                    std::to_string(stream.sampleRate), "Hz",
                    stream.sampleRate ? MetadataFieldStatus::Present : MetadataFieldStatus::Missing, true, index);
                appendProvenance("stream.channels", ns, "MF_MT_AUDIO_NUM_CHANNELS",
                    std::to_string(stream.channels), "channels",
                    stream.channels ? MetadataFieldStatus::Present : MetadataFieldStatus::Missing, true, index);
                appendProvenance("stream.bitsPerSample", ns, "MF_MT_AUDIO_BITS_PER_SAMPLE",
                    std::to_string(stream.bitsPerSample), "bits",
                    stream.bitsPerSample ? MetadataFieldStatus::Present : MetadataFieldStatus::Missing, true, index);
            }
        }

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
            addDiagnostic(MetadataDiagnosticCode::ProviderDurationExceeded,
                "Total extraction elapsed time exceeded the duration budget; this is classified only after synchronous provider calls return and cannot preempt them.", true);
            return finish();
        }
        if (truncated || hasInvalidFields)
        {
            result.outcome = MetadataExtractionOutcome::Partial;
            if (truncated)
                addDiagnostic(MetadataDiagnosticCode::MetadataTruncated, "Metadata was truncated to the configured tag and byte limits.", false);
        }
        else
            result.outcome = MetadataExtractionOutcome::Success;
        return finish();
    }
}
