#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

namespace GPlatform::Project
{
    struct ProjectId
    {
        std::string value;

        [[nodiscard]] bool IsValid() const noexcept
        {
            if (value.size() != 36) return false;
            for (std::size_t i = 0; i < value.size(); ++i)
            {
                if (i == 8 || i == 13 || i == 18 || i == 23)
                {
                    if (value[i] != '-') return false;
                }
                else
                {
                    const auto ch = static_cast<unsigned char>(value[i]);
                    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ||
                        (ch >= 'A' && ch <= 'F'))) return false;
                }
            }
            return true;
        }

        friend bool operator==(const ProjectId&, const ProjectId&) = default;
    };

    struct RegistryNamespace
    {
        ProjectId projectId;

        [[nodiscard]] bool IsValid() const noexcept { return projectId.IsValid(); }
        friend bool operator==(const RegistryNamespace&, const RegistryNamespace&) = default;
    };

    enum class AssetType : std::uint8_t
    {
        Unknown, Model, Material, Texture, Audio, Shader, NativeMesh, Video
    };

    // The canonical durable identity carried by scene components and timeline clips.
    // Empty assetGuid denotes a legacy GUID-only reference without recovery metadata.
    struct AssetReference
    {
        std::string assetGuid;
        AssetType expectedType = AssetType::Unknown;
        std::filesystem::path lastKnownRelativePath;
        std::string contentSha256;
        RegistryNamespace registryNamespace;

        friend bool operator==(const AssetReference&, const AssetReference&) = default;
    };
}
