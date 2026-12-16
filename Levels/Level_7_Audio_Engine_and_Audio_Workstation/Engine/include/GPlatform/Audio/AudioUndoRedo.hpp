#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Audio
{
    // Control-thread, session-scoped command history shared by audio editing subsystems.
    // Project data is serialized by the owning editor; executable lambdas are not persisted
    // across process restarts and the history is cleared when the project/editor is closed.
    // Commands must never be invoked from the realtime audio callback.
    class AudioUndoRedoManager final
    {
    public:
        struct Command
        {
            std::uint64_t id = 0;
            std::string type;
            std::string target;
            std::size_t memoryBytes = 0;
            std::function<bool()> undo;
            std::function<bool()> redo;
            std::function<bool()> isValid;
        };

        struct HistoryInfo
        {
            std::size_t undoCount = 0;
            std::size_t redoCount = 0;
            std::size_t memoryBytes = 0;
            std::size_t memoryLimitBytes = 0;
            std::string undoLabel;
            std::string redoLabel;
        };

        explicit AudioUndoRedoManager(std::size_t maxEntries = 256,
            std::size_t maxMemoryBytes = 64u * 1024u * 1024u) noexcept
            : m_maxEntries((std::max)(std::size_t{1}, maxEntries)),
              m_maxMemoryBytes((std::max)(std::size_t{1}, maxMemoryBytes)) {}

        [[nodiscard]] bool Execute(Command command)
        {
            if (!Valid(command) || !command.redo()) return false;
            return RecordApplied(std::move(command));
        }

        // Use after a caller has already applied the change successfully.
        [[nodiscard]] bool RecordApplied(Command command)
        {
            if (!Valid(command)) return false;
            command.id = NextId();
            m_redo.clear();
            m_redoBytes = 0;
            if (command.memoryBytes > m_maxMemoryBytes) {
                m_undo.clear();
                m_undoBytes = 0;
                return true; // edit remains valid; history is intentionally reset
            }
            while (!m_undo.empty() &&
                (m_undo.size() >= m_maxEntries ||
                 m_undoBytes > m_maxMemoryBytes - command.memoryBytes)) {
                m_undoBytes -= m_undo.front().memoryBytes;
                m_undo.erase(m_undo.begin());
            }
            m_undoBytes += command.memoryBytes;
            m_undo.push_back(std::move(command));
            return true;
        }

        [[nodiscard]] bool Undo()
        {
            if (m_undo.empty()) return false;
            Command& command = m_undo.back();
            if (command.isValid && !command.isValid()) {
                m_undoBytes -= command.memoryBytes; m_undo.pop_back(); return false;
            }
            if (!command.undo()) return false;
            m_undoBytes -= command.memoryBytes;
            m_redoBytes += command.memoryBytes;
            m_redo.push_back(std::move(command));
            m_undo.pop_back();
            return true;
        }

        [[nodiscard]] bool Redo()
        {
            if (m_redo.empty()) return false;
            Command& command = m_redo.back();
            if (command.isValid && !command.isValid()) {
                m_redoBytes -= command.memoryBytes; m_redo.pop_back(); return false;
            }
            if (!command.redo()) return false;
            m_redoBytes -= command.memoryBytes;
            m_undoBytes += command.memoryBytes;
            m_undo.push_back(std::move(command));
            m_redo.pop_back();
            TrimUndo();
            return true;
        }

        [[nodiscard]] bool CanUndo() const noexcept { return !m_undo.empty(); }
        [[nodiscard]] bool CanRedo() const noexcept { return !m_redo.empty(); }
        [[nodiscard]] const std::string& UndoLabel() const noexcept
        { static const std::string empty; return m_undo.empty() ? empty : m_undo.back().type; }
        [[nodiscard]] const std::string& RedoLabel() const noexcept
        { static const std::string empty; return m_redo.empty() ? empty : m_redo.back().type; }
        [[nodiscard]] HistoryInfo GetHistoryInfo() const
        {
            return {m_undo.size(), m_redo.size(), m_undoBytes + m_redoBytes,
                m_maxMemoryBytes, UndoLabel(), RedoLabel()};
        }
        void Clear() noexcept
        { m_undo.clear(); m_redo.clear(); m_undoBytes = m_redoBytes = 0; }

        [[nodiscard]] bool BeginTransaction(std::string label)
        {
            if (m_transactionOpen) return false;
            m_transactionOpen = true;
            m_transactionLabel = std::move(label);
            m_transactionCommands.clear();
            m_transactionBytes = 0;
            return true;
        }

        [[nodiscard]] bool AddToTransaction(Command command)
        {
            if (!m_transactionOpen || !Valid(command) || !command.redo()) return false;
            command.id = NextId();
            m_transactionBytes += command.memoryBytes;
            m_transactionCommands.push_back(std::move(command));
            return true;
        }

        [[nodiscard]] bool CommitTransaction()
        {
            if (!m_transactionOpen) return false;
            m_transactionOpen = false;
            if (m_transactionCommands.empty()) { ResetTransaction(); return false; }
            auto commands = std::make_shared<std::vector<Command>>(std::move(m_transactionCommands));
            Command composite;
            composite.type = m_transactionLabel.empty() ? "Audio transaction" : m_transactionLabel;
            composite.target = "transaction";
            composite.memoryBytes = m_transactionBytes;
            composite.undo = [commands]() {
                std::size_t undone = 0;
                for (auto it = commands->rbegin(); it != commands->rend(); ++it) {
                    if (!it->undo()) {
                        const std::size_t firstUndone = commands->size() - undone;
                        for (std::size_t restore = firstUndone; restore < commands->size(); ++restore)
                            (void)(*commands)[restore].redo();
                        return false;
                    }
                    ++undone;
                }
                return true;
            };
            composite.isValid = [commands]() {
                for (const auto& item : *commands)
                    if (item.isValid && !item.isValid()) return false;
                return true;
            };
            composite.redo = [commands]() {
                std::size_t applied = 0;
                for (auto& item : *commands) {
                    if (!item.redo()) {
                        while (applied) (void)(*commands)[--applied].undo();
                        return false;
                    }
                    ++applied;
                }
                return true;
            };
            ResetTransaction();
            return RecordApplied(std::move(composite));
        }

        [[nodiscard]] bool CancelTransaction()
        {
            if (!m_transactionOpen) return false;
            bool ok = true;
            for (auto it = m_transactionCommands.rbegin(); it != m_transactionCommands.rend(); ++it)
                if (!it->undo()) ok = false;
            m_transactionOpen = false;
            ResetTransaction();
            return ok;
        }

    private:
        std::vector<Command> m_undo, m_redo, m_transactionCommands;
        std::size_t m_undoBytes = 0, m_redoBytes = 0;
        std::size_t m_maxEntries, m_maxMemoryBytes, m_transactionBytes = 0;
        bool m_transactionOpen = false;
        std::string m_transactionLabel;
        inline static std::atomic<std::uint64_t> s_nextId{1};

        static std::uint64_t NextId() noexcept
        { return s_nextId.fetch_add(1, std::memory_order_relaxed); }
        static bool Valid(const Command& command) noexcept
        { return !command.type.empty() && static_cast<bool>(command.undo) && static_cast<bool>(command.redo); }
        void ResetTransaction() noexcept
        { m_transactionCommands.clear(); m_transactionLabel.clear(); m_transactionBytes = 0; }
        void TrimUndo() noexcept
        {
            while (!m_undo.empty() && (m_undo.size() > m_maxEntries ||
                m_undoBytes > m_maxMemoryBytes)) {
                m_undoBytes -= m_undo.front().memoryBytes;
                m_undo.erase(m_undo.begin());
            }
        }
    };
}
