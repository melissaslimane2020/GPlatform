#pragma once
#include "GPlatform/Modeling/Geometry/Mesh.hpp"

namespace GPlatform::Modeling
{
    class MeshOperations final
    {
    public:
        [[nodiscard]] static bool ExtrudeFaces(Mesh& mesh, float distance);
        [[nodiscard]] static bool InsetFaces(Mesh& mesh, float amount);
        [[nodiscard]] static bool BevelSelectedEdges(Mesh& mesh, float amount);
        [[nodiscard]] static bool LoopCut(Mesh& mesh, float factor = 0.5f);
    };
}
