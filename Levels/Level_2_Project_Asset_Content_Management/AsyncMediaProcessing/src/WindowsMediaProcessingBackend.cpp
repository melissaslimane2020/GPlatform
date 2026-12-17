#include "GPlatform/Project/IMediaProcessingBackend.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <bcrypt.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <fstream>
#include <system_error>
#include <vector>

namespace GPlatform::Project
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        struct ComScope final
        {
            HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            bool uninitialize = SUCCEEDED(result);
            ~ComScope() { if (uninitialize) CoUninitialize(); }
            bool Usable() const noexcept { return SUCCEEDED(result) || result == RPC_E_CHANGED_MODE; }
        };

        struct MediaFoundationScope final
        {
            HRESULT result = MFStartup(MF_VERSION, MFSTARTUP_FULL);
            ~MediaFoundationScope() { if (SUCCEEDED(result)) (void)MFShutdown(); }
            bool Usable() const noexcept { return SUCCEEDED(result); }
        };

        bool WritePng(const std::filesystem::path& destination, UINT width, UINT height,
            const std::vector<BYTE>& pixels)
        {
            if (!width || !height || pixels.empty() ||
                pixels.size() != static_cast<std::uint64_t>(width) * height * 4ULL)
                return false;
            ComPtr<IWICImagingFactory> factory;
            ComPtr<IWICBitmap> bitmap;
            ComPtr<IWICBitmapScaler> scaler;
            ComPtr<IWICBitmapSource> source;
            ComPtr<IWICStream> stream;
            ComPtr<IWICBitmapEncoder> encoder;
            ComPtr<IWICBitmapFrameEncode> frame;
            ComPtr<IPropertyBag2> properties;
            if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(&factory))) ||
                FAILED(factory->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppBGRA,
                    width * 4U, static_cast<UINT>(pixels.size()), const_cast<BYTE*>(pixels.data()), &bitmap)))
                return false;

            const UINT maxDimension = 512;
            const double scale = std::min(1.0, static_cast<double>(maxDimension) /
                static_cast<double>((std::max)(width, height)));
            const UINT targetWidth = (std::max)(1U, static_cast<UINT>(std::lround(width * scale)));
            const UINT targetHeight = (std::max)(1U, static_cast<UINT>(std::lround(height * scale)));
            if (targetWidth != width || targetHeight != height)
            {
                if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
                    FAILED(scaler->Initialize(bitmap.Get(), targetWidth, targetHeight,
                        WICBitmapInterpolationModeFant))) return false;
                source = scaler;
            }
            else source = bitmap;

            if (FAILED(factory->CreateStream(&stream)) ||
                FAILED(stream->InitializeFromFilename(destination.c_str(), GENERIC_WRITE)) ||
                FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
                FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
                FAILED(encoder->CreateNewFrame(&frame, &properties)) ||
                FAILED(frame->Initialize(properties.Get())) ||
                FAILED(frame->SetSize(targetWidth, targetHeight)) ||
                FAILED(frame->SetPixelFormat(&GUID_WICPixelFormat32bppBGRA)) ||
                FAILED(frame->WriteSource(source.Get(), nullptr)) ||
                FAILED(frame->Commit()) || FAILED(encoder->Commit())) return false;
            return true;
        }

        class WindowsMediaProcessingBackend final : public IMediaProcessingBackend
        {
        public:
            bool ComputeSha256(const std::filesystem::path& path, const std::atomic_bool& cancelled,
                std::string& output, const std::function<void(unsigned)>& progress) override
            {
                BCRYPT_ALG_HANDLE algorithm = nullptr;
                BCRYPT_HASH_HANDLE hash = nullptr;
                DWORD objectLength = 0, resultLength = 0;
                std::vector<UCHAR> object;
                std::array<UCHAR, 32> digest{};
                if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
                    return false;
                const auto close = [&]
                {
                    if (hash) BCryptDestroyHash(hash);
                    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
                };
                if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
                    reinterpret_cast<PUCHAR>(&objectLength), sizeof(objectLength), &resultLength, 0) < 0 ||
                    objectLength == 0) { close(); return false; }
                object.resize(objectLength);
                if (BCryptCreateHash(algorithm, &hash, object.data(), objectLength, nullptr, 0, 0) < 0)
                { close(); return false; }

                std::error_code sizeError;
                const auto totalBytes = std::filesystem::file_size(path, sizeError);
                std::ifstream input(path, std::ios::binary);
                if (!input) { close(); return false; }
                std::array<char, 1024 * 1024> buffer{};
                std::uint64_t processed = 0;
                while (input)
                {
                    if (cancelled.load(std::memory_order_relaxed)) { close(); return false; }
                    input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
                    const auto count = input.gcount();
                    if (count > 0)
                    {
                        if (BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.data()),
                            static_cast<ULONG>(count), 0) < 0) { close(); return false; }
                        processed += static_cast<std::uint64_t>(count);
                        if (!sizeError && totalBytes)
                            progress(static_cast<unsigned>((std::min<std::uint64_t>)(35, processed * 35 / totalBytes)));
                    }
                }
                if (!input.eof() || cancelled.load(std::memory_order_relaxed) ||
                    BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0)
                { close(); return false; }
                close();
                static constexpr char digits[] = "0123456789abcdef";
                output.resize(digest.size() * 2);
                for (std::size_t i = 0; i < digest.size(); ++i)
                {
                    output[i * 2] = digits[digest[i] >> 4];
                    output[i * 2 + 1] = digits[digest[i] & 0x0f];
                }
                progress(35);
                return true;
            }

            bool WriteImageThumbnail(const std::filesystem::path& source,
                const std::filesystem::path& destination, const std::atomic_bool& cancelled) override
            {
                if (cancelled.load(std::memory_order_relaxed)) return false;
                ComScope com;
                if (!com.Usable()) return false;
                ComPtr<IWICImagingFactory> factory;
                ComPtr<IWICBitmapDecoder> decoder;
                ComPtr<IWICBitmapFrameDecode> frame;
                ComPtr<IWICBitmapScaler> scaler;
                ComPtr<IWICFormatConverter> converter;
                ComPtr<IWICStream> stream;
                ComPtr<IWICBitmapEncoder> encoder;
                ComPtr<IWICBitmapFrameEncode> frameEncoder;
                ComPtr<IPropertyBag2> properties;
                if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                    IID_PPV_ARGS(&factory))) ||
                    FAILED(factory->CreateDecoderFromFilename(source.c_str(), nullptr, GENERIC_READ,
                        WICDecodeMetadataCacheOnLoad, &decoder)) ||
                    FAILED(decoder->GetFrame(0, &frame))) return false;
                UINT width = 0, height = 0;
                if (FAILED(frame->GetSize(&width, &height)) || !width || !height ||
                    width > 32768 || height > 32768) return false;
                const double scale = std::min(1.0, 512.0 /
                    static_cast<double>((std::max)(width, height)));
                const UINT outWidth = (std::max)(1U, static_cast<UINT>(std::lround(width * scale)));
                const UINT outHeight = (std::max)(1U, static_cast<UINT>(std::lround(height * scale)));
                if (static_cast<std::uint64_t>(outWidth) * outHeight * 4ULL > 4ULL * 1024ULL * 1024ULL ||
                    cancelled.load(std::memory_order_relaxed)) return false;
                if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
                    FAILED(scaler->Initialize(frame.Get(), outWidth, outHeight, WICBitmapInterpolationModeFant)) ||
                    FAILED(factory->CreateFormatConverter(&converter)) ||
                    FAILED(converter->Initialize(scaler.Get(), GUID_WICPixelFormat32bppBGRA,
                        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)) ||
                    FAILED(factory->CreateStream(&stream)) ||
                    FAILED(stream->InitializeFromFilename(destination.c_str(), GENERIC_WRITE)) ||
                    FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
                    FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
                    FAILED(encoder->CreateNewFrame(&frameEncoder, &properties)) ||
                    FAILED(frameEncoder->Initialize(properties.Get())) ||
                    FAILED(frameEncoder->SetSize(outWidth, outHeight)) ||
                    FAILED(frameEncoder->SetPixelFormat(&GUID_WICPixelFormat32bppBGRA)) ||
                    FAILED(frameEncoder->WriteSource(converter.Get(), nullptr)) ||
                    FAILED(frameEncoder->Commit()) || FAILED(encoder->Commit())) return false;
                return !cancelled.load(std::memory_order_relaxed);
            }

            bool WriteVideoThumbnail(const std::filesystem::path& source,
                const std::filesystem::path& destination, const std::atomic_bool& cancelled) override
            {
                if (cancelled.load(std::memory_order_relaxed)) return false;
                ComScope com;
                if (!com.Usable()) return false;
                MediaFoundationScope mf;
                if (!mf.Usable()) return false;

                ComPtr<IMFSourceReader> reader;
                if (FAILED(MFCreateSourceReaderFromURL(source.c_str(), nullptr, &reader))) return false;
                (void)reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
                if (FAILED(reader->SetStreamSelection(MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE))) return false;

                ComPtr<IMFMediaType> nativeType;
                ComPtr<IMFMediaType> outputType;
                if (FAILED(reader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &nativeType)) ||
                    FAILED(MFCreateMediaType(&outputType)) ||
                    FAILED(outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) ||
                    FAILED(outputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32)))
                    return false;
                UINT32 width = 0, height = 0;
                if (FAILED(MFGetAttributeSize(nativeType.Get(), MF_MT_FRAME_SIZE, &width, &height)) ||
                    !width || !height || width > 16384 || height > 16384 ||
                    FAILED(MFSetAttributeSize(outputType.Get(), MF_MT_FRAME_SIZE, width, height)) ||
                    FAILED(outputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive)) ||
                    FAILED(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, outputType.Get())))
                    return false;

                ComPtr<IMFMediaType> currentType;
                UINT32 currentWidth = 0, currentHeight = 0;
                if (FAILED(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &currentType)) ||
                    FAILED(MFGetAttributeSize(currentType.Get(), MF_MT_FRAME_SIZE, &currentWidth, &currentHeight)) ||
                    currentWidth != width || currentHeight != height) return false;
                const std::uint64_t rowBytes = static_cast<std::uint64_t>(width) * 4ULL;
                const std::uint64_t frameBytes = rowBytes * height;
                if (frameBytes > 256ULL * 1024ULL * 1024ULL ||
                    rowBytes > static_cast<std::uint64_t>((std::numeric_limits<LONG>::max)())) return false;

                ComPtr<IMFSample> sample;
                DWORD streamIndex = 0, flags = 0;
                LONGLONG timestamp = 0;
                for (unsigned attempts = 0; attempts < 10000 && !sample; ++attempts)
                {
                    if (cancelled.load(std::memory_order_relaxed)) return false;
                    if (FAILED(reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0,
                        &streamIndex, &flags, &timestamp, &sample))) return false;
                    if (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM)) return false;
                }
                if (!sample || cancelled.load(std::memory_order_relaxed)) return false;

                ComPtr<IMFMediaBuffer> buffer;
                if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) return false;
                BYTE* bytes = nullptr;
                DWORD maximum = 0, current = 0;
                if (FAILED(buffer->Lock(&bytes, &maximum, &current)) || !bytes) return false;
                const bool valid = current >= frameBytes && frameBytes <=
                    static_cast<std::uint64_t>((std::numeric_limits<UINT>::max)());
                std::vector<BYTE> bgra;
                if (valid)
                {
                    try
                    {
                        bgra.resize(static_cast<std::size_t>(frameBytes));
                        for (UINT y = 0; y < height; ++y)
                        {
                            const BYTE* input = bytes + static_cast<std::size_t>(y * rowBytes);
                            BYTE* output = bgra.data() + static_cast<std::size_t>(y * rowBytes);
                            for (UINT x = 0; x < width; ++x)
                            {
                                output[x * 4U] = input[x * 4U];
                                output[x * 4U + 1U] = input[x * 4U + 1U];
                                output[x * 4U + 2U] = input[x * 4U + 2U];
                                output[x * 4U + 3U] = 255;
                            }
                        }
                    }
                    catch (...) { bgra.clear(); }
                }
                (void)buffer->Unlock();
                if (bgra.empty() || cancelled.load(std::memory_order_relaxed)) return false;
                return WritePng(destination, width, height, bgra);
            }

            bool PublishAtomically(const std::filesystem::path& temporary,
                const std::filesystem::path& destination) override
            {
                if (MoveFileExW(temporary.c_str(), destination.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
                std::error_code ignored;
                std::filesystem::remove(temporary, ignored);
                return false;
            }
        };
    }

    std::unique_ptr<IMediaProcessingBackend> CreateDefaultMediaProcessingBackend()
    {
        return std::make_unique<WindowsMediaProcessingBackend>();
    }
}
