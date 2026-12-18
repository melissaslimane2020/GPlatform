#pragma once
#include "GPlatform/Modeling/Geometry/Mesh.hpp"
namespace GPlatform::Modeling {
enum class PrimitiveType : std::uint8_t { Cube, Plane, Circle, UVSphere, Cylinder, Cone, Torus, Capsule };
struct PrimitiveSettings {
 PrimitiveType type=PrimitiveType::Cube;
 float size=1.0f;
 std::uint32_t segments=32;
 std::uint32_t rings=16;
 float radius=0.5f;
 float height=1.0f;
 float majorRadius=1.0f;
 float minorRadius=0.25f;
 float cylinderHeight=1.0f;
};
}
