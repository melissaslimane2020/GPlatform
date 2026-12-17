#pragma once

#include "GPlatform/Project/AssetImport/ImportContracts.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <shared_mutex>
#include <span>
#include <string>
#include <vector>

namespace GPlatform::Project::AssetImport
{
    struct ImageDecodeLimits
    {
        std::uint64_t maxEncodedBytes=512ULL*1024ULL*1024ULL;
        std::uint64_t maxDecodedBytes=256ULL*1024ULL*1024ULL;
        std::uint32_t maxDimension=16384;
    };
    struct DecodedImage
    {
        std::uint32_t width=0,height=0;
        std::vector<std::uint8_t> rgba8;
    };
    struct ImageDecoderCapability
    {
        std::string id;
        std::vector<std::string> formats;
        bool portable=false;
    };

    class IImageDecoder
    {
    public:
        virtual ~IImageDecoder()=default;
        [[nodiscard]] virtual ImageDecoderCapability Capability() const=0;
        [[nodiscard]] virtual bool Probe(std::span<const std::byte> encoded) const noexcept=0;
        [[nodiscard]] virtual ImportResult<DecodedImage> Decode(
            std::span<const std::byte> encoded,const ImageDecodeLimits& limits) const=0;
    };

    class ImageDecoderRegistry final
    {
    public:
        ImageDecoderRegistry();
        [[nodiscard]] bool Register(std::shared_ptr<IImageDecoder> decoder);
        [[nodiscard]] ImportResult<DecodedImage> Decode(
            std::span<const std::byte> encoded,const ImageDecodeLimits& limits={}) const;
        [[nodiscard]] std::vector<ImageDecoderCapability> DiscoverCapabilities() const;
    private:
        mutable std::shared_mutex m_mutex;
        std::vector<std::shared_ptr<IImageDecoder>> m_decoders;
    };

    [[nodiscard]] std::shared_ptr<IImageDecoder> CreateStbImageDecoder();
}
