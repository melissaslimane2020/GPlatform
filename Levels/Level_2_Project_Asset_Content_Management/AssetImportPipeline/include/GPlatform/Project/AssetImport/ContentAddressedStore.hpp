#pragma once

#include "GPlatform/Project/AssetImport/ImportContracts.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace GPlatform::Project::AssetImport
{
    struct ContentHash
    {
        std::array<std::uint8_t,32> bytes{};
        [[nodiscard]] std::string Hex() const;
        [[nodiscard]] static ImportResult<ContentHash> Compute(std::span<const std::byte> data);
        friend bool operator==(const ContentHash&,const ContentHash&)=default;
    };

    class ContentAddressedStore final
    {
    public:
        explicit ContentAddressedStore(std::filesystem::path root);
        [[nodiscard]] bool IsReady() const noexcept;
        [[nodiscard]] ImportResult<ContentHash> Put(std::span<const std::byte> data);
        [[nodiscard]] ImportResult<std::vector<std::byte>> Get(const ContentHash& hash,
            std::uint64_t maxBytes=512ULL*1024ULL*1024ULL) const;
        [[nodiscard]] bool Contains(const ContentHash& hash) const;
        [[nodiscard]] bool Erase(const ContentHash& hash);
        [[nodiscard]] std::filesystem::path BlobPath(const ContentHash& hash) const;
    private:
        std::filesystem::path m_root;
        bool m_ready=false;
    };
}
