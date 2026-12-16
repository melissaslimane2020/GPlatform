#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace GPlatform::Modeling
{
    struct Vec3
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        Vec3 operator+(const Vec3& rhs) const noexcept;
        Vec3 operator-(const Vec3& rhs) const noexcept;
        Vec3 operator*(float scalar) const noexcept;
    };

    struct MeshVertex
    {
        Vec3 position{};
        Vec3 normal{0.0f, 1.0f, 0.0f};
    };

    struct MeshEdge
    {
        std::uint32_t a = 0, b = 0;
        friend bool operator==(const MeshEdge&, const MeshEdge&) = default;
    };

    struct MeshFace
    {
        std::vector<std::uint32_t> vertices;
        Vec3 normal{};
    };

    enum class SelectionMode : std::uint8_t { Vertex, Edge, Face };

    class Mesh final
    {
    public:
        std::string name = "Mesh";
        std::vector<MeshVertex> vertices;
        std::vector<MeshEdge> edges;
        std::vector<MeshFace> faces;
        std::vector<std::uint32_t> indices;
        std::vector<std::uint32_t> selectedVertices;
        std::vector<std::uint32_t> selectedEdges;
        std::vector<std::uint32_t> selectedFaces;

        [[nodiscard]] bool Validate(std::string* reason = nullptr) const;
        void RebuildTopology();
        void RecalculateNormals();
        void ClearSelection() noexcept;
        void SelectVertex(std::uint32_t index, bool additive = false);
        void SelectEdge(std::uint32_t index, bool additive = false);
        void SelectFace(std::uint32_t index, bool additive = false);
        void SelectAll(SelectionMode mode);
        void TransformSelected(const Vec3& translation, const Vec3& rotationRadians,
            const Vec3& scale, SelectionMode mode);
        void SetSelectionMode(SelectionMode mode) noexcept { selectionMode = mode; }
        [[nodiscard]] SelectionMode GetSelectionMode() const noexcept { return selectionMode; }

        SelectionMode selectionMode = SelectionMode::Vertex;
    };

    class PrimitiveFactory final
    {
    public:
        [[nodiscard]] static Mesh Cube(float size = 1.0f);
        [[nodiscard]] static Mesh Plane(float size = 1.0f);
        [[nodiscard]] static Mesh Circle(std::uint32_t segments = 32, float radius = 1.0f);
        [[nodiscard]] static Mesh UVSphere(std::uint32_t segments = 32, std::uint32_t rings = 16, float radius = 1.0f);
        [[nodiscard]] static Mesh Cylinder(std::uint32_t segments = 32, float radius = 0.5f, float height = 1.0f);
        [[nodiscard]] static Mesh Cone(std::uint32_t segments = 32, float radius = 0.5f, float height = 1.0f);
        [[nodiscard]] static Mesh Torus(std::uint32_t majorSegments = 32, std::uint32_t minorSegments = 12,
            float majorRadius = 1.0f, float minorRadius = 0.25f);
        [[nodiscard]] static Mesh Capsule(std::uint32_t segments = 24, std::uint32_t hemisphereRings = 8,
            float radius = 0.5f, float cylinderHeight = 1.0f);
    };

    class UndoRedoStack final
    {
    public:
        explicit UndoRedoStack(std::size_t capacity = 128) : m_capacity(capacity) {}
        void Commit(const Mesh& before, const Mesh& after);
        [[nodiscard]] bool Undo(Mesh& mesh);
        [[nodiscard]] bool Redo(Mesh& mesh);
        void Clear() noexcept;
        [[nodiscard]] bool CanUndo() const noexcept { return m_cursor > 0; }
        [[nodiscard]] bool CanRedo() const noexcept { return m_cursor < m_commands.size(); }
        [[nodiscard]] std::size_t Size() const noexcept { return m_commands.size(); }
    private:
        struct Command { Mesh before; Mesh after; };
        std::vector<Command> m_commands;
        std::size_t m_cursor = 0;
        std::size_t m_capacity = 128;
    };
}
