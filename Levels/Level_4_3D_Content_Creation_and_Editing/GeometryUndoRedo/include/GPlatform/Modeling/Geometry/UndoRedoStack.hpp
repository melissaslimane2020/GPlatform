#pragma once
#include "GPlatform/Modeling/Geometry/Mesh.hpp"
#include <cstddef>
#include <vector>
namespace GPlatform::Modeling
{
    // Stores complete before/after mesh snapshots, including topology and selection.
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
        [[nodiscard]] std::size_t Capacity() const noexcept { return m_capacity; }
    private:
        struct Command { Mesh before; Mesh after; };
        std::vector<Command> m_commands;
        std::size_t m_cursor = 0;
        std::size_t m_capacity = 128;
    };
}
