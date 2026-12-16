#include "GPlatform/Modeling/Geometry/UndoRedoStack.hpp"
namespace GPlatform::Modeling
{
    void UndoRedoStack::Commit(const Mesh& before, const Mesh& after)
    {
        if (m_capacity == 0) return;
        if (m_cursor < m_commands.size())
            m_commands.erase(m_commands.begin() + static_cast<std::ptrdiff_t>(m_cursor), m_commands.end());
        m_commands.push_back({before, after});
        if (m_commands.size() > m_capacity) m_commands.erase(m_commands.begin());
        m_cursor = m_commands.size();
    }
    bool UndoRedoStack::Undo(Mesh& mesh)
    {
        if (!CanUndo()) return false;
        mesh = m_commands[--m_cursor].before;
        return true;
    }
    bool UndoRedoStack::Redo(Mesh& mesh)
    {
        if (!CanRedo()) return false;
        mesh = m_commands[m_cursor++].after;
        return true;
    }
    void UndoRedoStack::Clear() noexcept
    {
        m_commands.clear();
        m_cursor = 0;
    }
}
