#pragma once
#include "GPlatform/Scene/World.hpp"
#include <string>
#include <vector>

namespace GPlatform::Scene
{
    struct Scene
    {
        std::string id;
        std::wstring name = L"Untitled Scene";
        World world;
        bool dirty = false;
        // Opaque serialized component records retained verbatim when this build does not know their type.
        std::vector<std::string> unknownComponentRecords;
    };
}
