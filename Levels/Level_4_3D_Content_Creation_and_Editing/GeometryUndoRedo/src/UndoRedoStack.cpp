#include "GPlatform/Modeling/Geometry/UndoRedoStack.hpp"

#include <type_traits>
#include <utility>

namespace GPlatform::Modeling
{
    namespace
    {
        // Erasing entries and publishing a prepared command must not fail after
        // the redo suffix has been invalidated.
        static_assert(std::is_nothrow_move_constructible_v<Mesh>);
        static_assert(std::is_nothrow_move_assignable_v<Mesh>);
    }

    void UndoRedoStack::Commit(const Mesh& before, const Mesh& after)
    {
        if (m_capacity == 0)
            return;

        // Prepare every potentially-throwing copy/allocation before changing
        // the current branch. If either step fails, history remains untouched.
        Command pending{before, after};
        m_commands.reserve(m_cursor + 1);

        if (m_cursor < m_commands.size())
            m_commands.erase(m_commands.begin() + static_cast<std::ptrdiff_t>(m_cursor), m_commands.end());

        m_commands.push_back(std::move(pending));

        if (m_commands.size() > m_capacity)
            m_commands.erase(m_commands.begin());

        m_cursor = m_commands.size();
    }

    bool UndoRedoStack::Undo(Mesh& mesh)
    {
        if (!CanUndo())
            return false;

        // Copy into an isolated temporary first. A failed allocation must not
        // mutate the live mesh or move the history cursor.
        Mesh restored = m_commands[m_cursor - 1].before;
        using std::swap;
        swap(mesh, restored);
        --m_cursor;
        return true;
    }

    bool UndoRedoStack::Redo(Mesh& mesh)
    {
        if (!CanRedo())
            return false;

        Mesh restored = m_commands[m_cursor].after;
        using std::swap;
        swap(mesh, restored);
        ++m_cursor;
        return true;
    }

    void UndoRedoStack::Clear() noexcept
    {
        m_commands.clear();
        m_cursor = 0;
    }
}
