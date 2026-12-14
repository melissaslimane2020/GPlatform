#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    // Deterministic, validated state transitions for runtime lifecycle owners.
    // A rejected transition never mutates the current state or history.
    template<class State>
    class StateMachine final
    {
    public:
        struct TransitionRecord
        {
            State previous{};
            State current{};
            std::size_t sequence = 0;
        };

        StateMachine(State initial, std::vector<std::pair<State, State>> allowed)
            : m_current(initial), m_allowed(std::move(allowed)) {}

        StateMachine(const StateMachine&) = delete;
        StateMachine& operator=(const StateMachine&) = delete;

        [[nodiscard]] State Current() const noexcept { return m_current; }

        [[nodiscard]] bool CanTransition(State next) const noexcept
        {
            if (next == m_current) return true;
            for (const auto& transition : m_allowed)
                if (transition.first == m_current && transition.second == next)
                    return true;
            return false;
        }

        [[nodiscard]] bool TryTransition(State next, std::string* error = nullptr)
        {
            if (next == m_current)
            {
                if (error) error->clear();
                return true;
            }
            if (!CanTransition(next))
            {
                if (error) *error = "Illegal runtime state transition.";
                return false;
            }

            const State previous = m_current;
            // Append first: if allocation fails, the current state remains unchanged.
            m_history.push_back(TransitionRecord{previous, next, m_sequence + 1});
            m_current = next;
            ++m_sequence;
            if (error) error->clear();
            return true;
        }

        [[nodiscard]] const std::vector<TransitionRecord>& History() const noexcept
        {
            return m_history;
        }

        [[nodiscard]] std::size_t TransitionCount() const noexcept { return m_sequence; }

        // Explicit reset is reserved for owner-controlled full teardown/recovery.
        void Reset(State state) noexcept
        {
            m_current = state;
            m_history.clear();
            m_sequence = 0;
        }

    private:
        State m_current{};
        std::vector<std::pair<State, State>> m_allowed;
        std::vector<TransitionRecord> m_history;
        std::size_t m_sequence = 0;
    };
}
