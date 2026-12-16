#pragma once

namespace GPlatform::Transform
{
    // Local transform: translation and scale are expressed in parent space;
    // Euler rotation is in radians and composed X, then Y, then Z.
    struct TransformComponent
    {
        float position[3]{0.0f, 0.0f, 0.0f};
        float rotation[3]{0.0f, 0.0f, 0.0f};
        float scale[3]{1.0f, 1.0f, 1.0f};
    };

    // Row-major 4x4 matrix; points are treated as column vectors.
    struct WorldTransform
    {
        float matrix[16]{
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
    };
}
