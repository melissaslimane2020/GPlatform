#include "GPlatform/Project/AssetImport/ImageDecoder.hpp"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_FAILURE_USERMSG
#include <stb_image.h>

#include <algorithm>
#include <limits>
#include <mutex>
#include <memory>

namespace GPlatform::Project::AssetImport
{
namespace
{
    class StbImageDecoder final : public IImageDecoder
    {
    public:
        ImageDecoderCapability Capability() const override
        {
            return {"gplatform.stb-image",{"png","jpg","jpeg","bmp","tga","gif","psd","hdr","pic","pnm"},true};
        }
        bool Probe(std::span<const std::byte> encoded) const noexcept override
        {
            if(encoded.empty()||encoded.size()>static_cast<std::size_t>((std::numeric_limits<int>::max)())) return false;
            int width=0,height=0,channels=0;
            return stbi_info_from_memory(reinterpret_cast<const stbi_uc*>(encoded.data()),
                static_cast<int>(encoded.size()),&width,&height,&channels)!=0;
        }
        ImportResult<DecodedImage> Decode(std::span<const std::byte> encoded,const ImageDecodeLimits& limits) const override
        {
            ImportResult<DecodedImage> result;
            const auto fail=[&](ImportError code,const char* message) {
                result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Decode,code,{},message,0,0});
            };
            if(encoded.empty()||encoded.size()>limits.maxEncodedBytes||
               encoded.size()>static_cast<std::size_t>((std::numeric_limits<int>::max)())) {
                fail(ImportError::ResourceLimitExceeded,"Encoded image is empty or exceeds the configured byte limit."); return result;
            }
            int width=0,height=0,channels=0;
            const auto* bytes=reinterpret_cast<const stbi_uc*>(encoded.data());
            if(!stbi_info_from_memory(bytes,static_cast<int>(encoded.size()),&width,&height,&channels)||
               width<=0||height<=0) {
                fail(ImportError::InvalidSourceData,stbi_failure_reason()?stbi_failure_reason():"Image header is invalid."); return result;
            }
            if(static_cast<std::uint32_t>(width)>limits.maxDimension||
               static_cast<std::uint32_t>(height)>limits.maxDimension) {
                fail(ImportError::ResourceLimitExceeded,"Image dimensions exceed the configured maximum."); return result;
            }
            const std::uint64_t pixelCount=static_cast<std::uint64_t>(width)*static_cast<std::uint64_t>(height);
            if(pixelCount>limits.maxDecodedBytes/4||
               pixelCount>(std::numeric_limits<std::size_t>::max)()/4) {
                fail(ImportError::ResourceLimitExceeded,"Decoded RGBA image exceeds the configured memory budget."); return result;
            }
            std::unique_ptr<stbi_uc,decltype(&stbi_image_free)> decoded(
                stbi_load_from_memory(bytes,static_cast<int>(encoded.size()),&width,&height,&channels,4),&stbi_image_free);
            if(!decoded) {
                fail(ImportError::InvalidSourceData,stbi_failure_reason()?stbi_failure_reason():"Image decode failed."); return result;
            }
            const std::uint64_t decodedPixels=static_cast<std::uint64_t>(width)*static_cast<std::uint64_t>(height);
            if(width<=0||height<=0||static_cast<std::uint32_t>(width)>limits.maxDimension||
               static_cast<std::uint32_t>(height)>limits.maxDimension||decodedPixels>limits.maxDecodedBytes/4||
               decodedPixels>(std::numeric_limits<std::size_t>::max)()/4) {
                fail(ImportError::ResourceLimitExceeded,"Decoded image dimensions changed or exceed the configured budget."); return result;
            }
            DecodedImage image;
            image.width=static_cast<std::uint32_t>(width); image.height=static_cast<std::uint32_t>(height);
            const auto byteCount=static_cast<std::size_t>(decodedPixels)*4;
            image.rgba8.assign(decoded.get(),decoded.get()+byteCount);
            result.value=std::move(image); return result;
        }
    };
}

ImageDecoderRegistry::ImageDecoderRegistry()
{
    (void)Register(CreateStbImageDecoder());
}

bool ImageDecoderRegistry::Register(std::shared_ptr<IImageDecoder> decoder)
{
    if(!decoder||decoder->Capability().id.empty()) return false;
    std::unique_lock lock(m_mutex);
    const auto id=decoder->Capability().id;
    if(std::any_of(m_decoders.begin(),m_decoders.end(),[&](const auto& item){return item->Capability().id==id;})) return false;
    m_decoders.push_back(std::move(decoder)); return true;
}

ImportResult<DecodedImage> ImageDecoderRegistry::Decode(
    std::span<const std::byte> encoded,const ImageDecodeLimits& limits) const
{
    std::vector<std::shared_ptr<IImageDecoder>> snapshot;
    {std::shared_lock lock(m_mutex);snapshot=m_decoders;}
    for(const auto& decoder:snapshot) if(decoder->Probe(encoded)) return decoder->Decode(encoded,limits);
    ImportResult<DecodedImage> result;
    result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Probe,ImportError::UnsupportedFormat,{},
        "No registered image decoder recognizes the encoded image.",0,0});
    return result;
}

std::vector<ImageDecoderCapability> ImageDecoderRegistry::DiscoverCapabilities() const
{
    std::shared_lock lock(m_mutex);
    std::vector<ImageDecoderCapability> capabilities;capabilities.reserve(m_decoders.size());
    for(const auto& decoder:m_decoders) capabilities.push_back(decoder->Capability());
    return capabilities;
}

std::shared_ptr<IImageDecoder> CreateStbImageDecoder()
{
    return std::make_shared<StbImageDecoder>();
}
}
