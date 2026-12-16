#include "GPlatform/Recording/Mp4Validator.hpp"

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <algorithm>
#include <vector>
#include <wrl/client.h>

namespace GPlatform::Creator::Detail
{
    namespace
    {
        struct StreamInfo
        {
            DWORD index = 0;
            GUID majorType{};
            GUID subtype{};
            bool ended = false;
            std::uint64_t samples = 0;
        };

        HRESULT ReadStreamType(IMFSourceReader* reader, DWORD index, StreamInfo& stream)
        {
            Microsoft::WRL::ComPtr<IMFMediaType> type;
            HRESULT hr = reader->GetNativeMediaType(index, 0, &type);
            if (FAILED(hr)) return hr;
            stream.index = index;
            hr = type->GetGUID(MF_MT_MAJOR_TYPE, &stream.majorType);
            if (SUCCEEDED(hr)) hr = type->GetGUID(MF_MT_SUBTYPE, &stream.subtype);
            return hr;
        }

        HRESULT ValidateVideoFormat(IMFMediaType* type, std::uint32_t width,
            std::uint32_t height, std::uint32_t fps)
        {
            GUID subtype{};
            HRESULT hr = type->GetGUID(MF_MT_SUBTYPE, &subtype);
            if (FAILED(hr)) return hr;
            if (subtype != MFVideoFormat_H264) return MF_E_INVALIDMEDIATYPE;
            UINT32 actualWidth = 0, actualHeight = 0, numerator = 0, denominator = 0;
            hr = MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &actualWidth, &actualHeight);
            if (SUCCEEDED(hr)) hr = MFGetAttributeRatio(type, MF_MT_FRAME_RATE, &numerator, &denominator);
            if (FAILED(hr)) return hr;
            if (actualWidth != width || actualHeight != height || denominator == 0 ||
                static_cast<std::uint64_t>(numerator) != static_cast<std::uint64_t>(fps) * denominator)
                return MF_E_INVALIDMEDIATYPE;
            return S_OK;
        }

        HRESULT ValidateAudioFormat(IMFMediaType* type)
        {
            GUID subtype{};
            HRESULT hr = type->GetGUID(MF_MT_SUBTYPE, &subtype);
            if (FAILED(hr)) return hr;
            if (subtype != MFAudioFormat_AAC) return MF_E_INVALIDMEDIATYPE;
            UINT32 channels = 0, sampleRate = 0;
            hr = type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
            if (SUCCEEDED(hr)) hr = type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sampleRate);
            if (FAILED(hr)) return hr;
            return channels == 2 && sampleRate == 48000 ? S_OK : MF_E_INVALIDMEDIATYPE;
        }
    }

    HRESULT ValidateFinalizedMp4(const std::filesystem::path& path,
        std::uint32_t expectedWidth, std::uint32_t expectedHeight,
        std::uint32_t expectedFramesPerSecond, std::uint64_t expectedVideoSamples,
        std::uint32_t expectedAudioStreams, Mp4ValidationReport& report) noexcept
    {
        report = {};
        try
        {
            if (path.empty() || expectedWidth == 0 || expectedHeight == 0 ||
                expectedFramesPerSecond == 0)
            {
                report.error = L"MP4 validation received invalid expected recording metadata.";
                return E_INVALIDARG;
            }

            Microsoft::WRL::ComPtr<IMFSourceReader> reader;
            HRESULT hr = MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader);
            if (FAILED(hr))
            {
                report.error = L"Media Foundation could not reopen the finalized MP4 file.";
                return hr;
            }

            std::vector<StreamInfo> streams;
            std::uint32_t videoStreams = 0, audioStreams = 0;
            for (DWORD index = 0; index < 32; ++index)
            {
                StreamInfo stream{};
                hr = ReadStreamType(reader.Get(), index, stream);
                if (hr == MF_E_INVALIDSTREAMNUMBER) break;
                if (FAILED(hr))
                {
                    report.error = L"Could not enumerate the MP4 native stream formats.";
                    return hr;
                }

                Microsoft::WRL::ComPtr<IMFMediaType> nativeType;
                hr = reader->GetNativeMediaType(index, 0, &nativeType);
                if (FAILED(hr)) return hr;
                if (stream.majorType == MFMediaType_Video)
                {
                    ++videoStreams;
                    hr = ValidateVideoFormat(nativeType.Get(), expectedWidth,
                        expectedHeight, expectedFramesPerSecond);
                }
                else if (stream.majorType == MFMediaType_Audio)
                {
                    ++audioStreams;
                    hr = ValidateAudioFormat(nativeType.Get());
                }
                else
                {
                    report.error = L"The MP4 contains an unsupported media stream.";
                    return MF_E_INVALIDMEDIATYPE;
                }
                if (FAILED(hr))
                {
                    report.error = L"An MP4 stream does not match the requested H.264/AAC recording format.";
                    return hr;
                }
                streams.push_back(stream);
            }

            if (videoStreams != 1 || audioStreams != expectedAudioStreams)
            {
                report.error = L"The finalized MP4 is missing the expected video or audio tracks.";
                return MF_E_INVALIDMEDIATYPE;
            }

            std::size_t endedStreams = 0;
            while (endedStreams < streams.size())
            {
                DWORD actualStream = 0, flags = 0;
                LONGLONG timestamp = 0;
                Microsoft::WRL::ComPtr<IMFSample> sample;
                hr = reader->ReadSample(MF_SOURCE_READER_ANY_STREAM, 0,
                    &actualStream, &flags, &timestamp, &sample);
                if (FAILED(hr))
                {
                    report.error = L"Media Foundation failed while reading MP4 samples.";
                    return hr;
                }

                auto found = std::find_if(streams.begin(), streams.end(),
                    [actualStream](const StreamInfo& item) { return item.index == actualStream; });
                if (found == streams.end())
                {
                    report.error = L"Media Foundation returned a sample for an unknown MP4 stream.";
                    return MF_E_INVALIDSTREAMNUMBER;
                }
                if (sample) ++found->samples;
                if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0 && !found->ended)
                {
                    found->ended = true;
                    ++endedStreams;
                }
            }

            for (const auto& stream : streams)
            {
                if (stream.majorType == MFMediaType_Video)
                    report.videoSamples += stream.samples;
                else if (stream.majorType == MFMediaType_Audio)
                    report.audioSamples += stream.samples;
                if (stream.samples == 0)
                {
                    report.error = L"An MP4 media track contains no readable samples.";
                    return MF_E_INVALID_FILE_FORMAT;
                }
            }
            if (report.videoSamples < expectedVideoSamples)
            {
                report.error = L"The finalized MP4 contains fewer video samples than were submitted to the muxer.";
                return MF_E_INVALID_FILE_FORMAT;
            }

            report.videoStreams = videoStreams;
            report.audioStreams = audioStreams;
            report.valid = true;
            return S_OK;
        }
        catch (...)
        {
            report.error = L"Unexpected failure while validating the finalized MP4 file.";
            return E_FAIL;
        }
    }
}
