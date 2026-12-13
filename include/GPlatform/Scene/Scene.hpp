#pragma once
#include "GPlatform/Scene/World.hpp"
#include <string>

namespace GPlatform::Scene
{
    struct Scene
    {
        std::string id;
        std::wstring name = L"Untitled Scene";
        World world;
        bool dirty = false;
    };
}
