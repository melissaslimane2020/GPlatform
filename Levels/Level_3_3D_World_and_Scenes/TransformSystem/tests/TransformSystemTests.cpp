#include "GPlatform/Transform/TransformSystem.hpp"

#include <cmath>
#include <cstdlib>

namespace { void Require(bool value) { if (!value) std::abort(); } }

int main()
{
    using namespace GPlatform::Scene;
    using namespace GPlatform::Transform;

    World world;
    const EntityId root = world.CreateEntity("Root");
    const EntityId child = world.CreateEntity("Child");
    Require(world.SetParent(child, root));

    TransformSystem transforms(world);
    TransformComponent rootLocal;
    rootLocal.position[0] = 10.0f;
    rootLocal.scale[0] = 2.0f;
    Require(transforms.SetLocal(root, rootLocal));

    TransformComponent childLocal;
    childLocal.position[1] = 3.0f;
    Require(transforms.SetLocal(child, childLocal));

    TransformComponent readBack;
    Require(transforms.GetLocal(root, readBack));
    Require(readBack.position[0] == 10.0f);
    Require(readBack.scale[0] == 2.0f);

    WorldTransform worldTransform;
    Require(transforms.GetWorld(child, worldTransform));
    Require(std::fabs(worldTransform.matrix[3] - 10.0f) < 0.0001f);
    Require(std::fabs(worldTransform.matrix[7] - 3.0f) < 0.0001f);
    Require(!transforms.GetWorld(999999, worldTransform));

    const EntityId missing = world.CreateEntity("NoTransform");
    Require(transforms.Ensure(missing));
    Require(transforms.GetLocal(missing, readBack));
    Require(readBack.position[0] == 0.0f);
    Require(readBack.scale[0] == 1.0f);
    return 0;
}
