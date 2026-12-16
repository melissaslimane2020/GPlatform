#pragma once
#include "GPlatform/Modeling/Geometry/Mesh.hpp"
#include <filesystem>
#include <string>

namespace GPlatform::Modeling
{
    class MeshSerializer final
    {
    public:
        [[nodiscard]] static bool Save(const Mesh& mesh,const std::filesystem::path& path,std::string* error=nullptr);
        [[nodiscard]] static bool Load(Mesh& mesh,const std::filesystem::path& path,std::string* error=nullptr);
    };
}
