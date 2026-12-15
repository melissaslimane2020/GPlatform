#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    // A reversible operation against live scene data. Callbacks must validate
    // their target (including entity generation/world identity) before writing.
    struct SceneChangeCommand
    {
        std::string type;
        std::string targetId;
        std::string property;
        std::string description;
        std::function<bool()> redo;
        std::function<bool()> undo;
    };

    // Builds a reversible property edit. The supplied writer must update
    // the real scene/component property and return false for stale/invalid targets.
    template<class T>
    [[nodiscard]] SceneChangeCommand MakeScenePropertyChange(
        std::string type, std::string targetId, std::string property,
        std::string description, T before, T after,
        std::function<bool(const T&)> write)
    {
        return SceneChangeCommand{
            std::move(type), std::move(targetId), std::move(property), std::move(description),
            [write, after]() { return write && write(after); },
            [write, before]() { return write && write(before); }
        };
    }

    struct SceneChangeRecord
    {
        std::uint64_t id = 0;
        std::string type;
        std::string targetId;
        std::string property;
        std::string description;
        std::size_t operationCount = 0;
    };

    enum class SceneChangeStatus : std::uint8_t
    {
        Applied,
        Undone,
        Redone,
        Empty,
        Invalid,
        Failed
    };

    // Bounded command history for one editing context. A batch is one history
    // entry: partial execution is compensated before failure is reported.
    // The history owns callbacks, not scene objects; callbacks must capture
    // stable handles/IDs and reject stale targets rather than raw short-lived
    // object pointers.
    class SceneChangeHistory final
    {
        struct Entry
        {
            SceneChangeRecord record;
            std::vector<SceneChangeCommand> commands;
            std::uint64_t resultingState = 0;
        };

    public:
        explicit SceneChangeHistory(std::size_t capacity = 256)
            : m_capacity(std::max<std::size_t>(1, capacity))
        {
            m_stateIds.push_back(m_nextStateId);
            m_savedStateId = m_nextStateId;
        }

        [[nodiscard]] SceneChangeStatus Apply(SceneChangeCommand command)
        {
            std::vector<SceneChangeCommand> batch;
            batch.emplace_back(std::move(command));
            return ApplyBatch(std::move(batch));
        }

        [[nodiscard]] SceneChangeStatus ApplyBatch(std::vector<SceneChangeCommand> commands,
            std::string description = {})
        {
            if (commands.empty()) return SceneChangeStatus::Empty;
            for (const auto& command : commands)
                if (!command.redo || !command.undo || command.type.empty() || command.targetId.empty())
                    return SceneChangeStatus::Invalid;

            std::size_t applied = 0;
            for (; applied < commands.size(); ++applied)
            {
                if (!Invoke(commands[applied].redo))
                {
                    while (applied > 0)
                    {
                        --applied;
                        (void)Invoke(commands[applied].undo);
                    }
                    return SceneChangeStatus::Failed;
                }
            }

            // A new edit after Undo creates a new branch and discards redo.
            m_entries.erase(m_entries.begin() + static_cast<std::ptrdiff_t>(m_cursor), m_entries.end());
            m_stateIds.erase(m_stateIds.begin() + static_cast<std::ptrdiff_t>(m_cursor + 1), m_stateIds.end());

            Entry entry;
            entry.record.id = ++m_nextEntryId;
            entry.record.type = commands.size() == 1 ? commands.front().type : "Batch";
            entry.record.targetId = commands.size() == 1 ? commands.front().targetId : "Multiple";
            entry.record.property = commands.size() == 1 ? commands.front().property : std::string{};
            entry.record.description = description.empty()
                ? (commands.size() == 1 ? commands.front().description : "Grouped scene change")
                : std::move(description);
            entry.record.operationCount = commands.size();
            entry.commands = std::move(commands);
            entry.resultingState = ++m_nextStateId;
            m_entries.emplace_back(std::move(entry));
            ++m_cursor;
            m_stateIds.push_back(m_nextStateId);

            if (m_entries.size() > m_capacity)
            {
                m_entries.erase(m_entries.begin());
                m_stateIds.erase(m_stateIds.begin());
                --m_cursor;
            }
            return SceneChangeStatus::Applied;
        }

        [[nodiscard]] SceneChangeStatus Undo()
        {
            if (m_cursor == 0) return SceneChangeStatus::Empty;
            auto& entry = m_entries[m_cursor - 1];
            for (std::size_t i = entry.commands.size(); i > 0; --i)
            {
                if (!Invoke(entry.commands[i - 1].undo))
                {
                    // Restore the already-undone suffix in original order.
                    for (std::size_t j = i; j < entry.commands.size(); ++j)
                        (void)Invoke(entry.commands[j].redo);
                    return SceneChangeStatus::Failed;
                }
            }
            --m_cursor;
            return SceneChangeStatus::Undone;
        }

        [[nodiscard]] SceneChangeStatus Redo()
        {
            if (m_cursor >= m_entries.size()) return SceneChangeStatus::Empty;
            auto& entry = m_entries[m_cursor];
            std::size_t applied = 0;
            for (; applied < entry.commands.size(); ++applied)
            {
                if (!Invoke(entry.commands[applied].redo))
                {
                    while (applied > 0)
                    {
                        --applied;
                        (void)Invoke(entry.commands[applied].undo);
                    }
                    return SceneChangeStatus::Failed;
                }
            }
            ++m_cursor;
            return SceneChangeStatus::Redone;
        }

        void MarkSaved() noexcept { m_savedStateId = m_stateIds[m_cursor]; }
        [[nodiscard]] bool IsModified() const noexcept { return m_stateIds[m_cursor] != m_savedStateId; }
        [[nodiscard]] bool CanUndo() const noexcept { return m_cursor != 0; }
        [[nodiscard]] bool CanRedo() const noexcept { return m_cursor < m_entries.size(); }
        [[nodiscard]] std::size_t UndoCount() const noexcept { return m_cursor; }
        [[nodiscard]] std::size_t RedoCount() const noexcept { return m_entries.size() - m_cursor; }
        [[nodiscard]] std::size_t Capacity() const noexcept { return m_capacity; }
        [[nodiscard]] std::vector<SceneChangeRecord> Records() const
        {
            std::vector<SceneChangeRecord> result;
            result.reserve(m_entries.size());
            for (const auto& entry : m_entries) result.push_back(entry.record);
            return result;
        }

        void Clear(bool markSaved = true)
        {
            m_entries.clear();
            m_cursor = 0;
            m_stateIds.assign(1, ++m_nextStateId);
            if (markSaved) m_savedStateId = m_stateIds.front();
        }

    private:
        static bool Invoke(const std::function<bool()>& operation) noexcept
        {
            try { return operation && operation(); }
            catch (...) { return false; }
        }

        std::vector<Entry> m_entries;
        std::vector<std::uint64_t> m_stateIds;
        std::size_t m_capacity = 256;
        std::size_t m_cursor = 0;
        std::uint64_t m_nextEntryId = 0;
        std::uint64_t m_nextStateId = 1;
        std::uint64_t m_savedStateId = 1;
    };
}
