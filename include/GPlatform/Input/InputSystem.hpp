#pragma once

#include <Windows.h>

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace GPlatform::Input
{
    enum class InputContext : std::uint8_t
    {
        Editor = 0,
        Game = 1
    };

    enum class InputDevice : std::uint8_t
    {
        Keyboard,
        MouseButton
    };

    struct InputBinding
    {
        InputDevice device = InputDevice::Keyboard;
        std::uint16_t code = 0;
    };

    struct ButtonState
    {
        bool down = false;
        bool pressed = false;
        bool released = false;
    };

    struct ActionState
    {
        bool down = false;
        bool pressed = false;
        bool released = false;
    };

    // Event-driven Win32 input state. Editor and game contexts own independent
    // state and action maps; only the selected context receives window messages.
    class InputSystem final
    {
    public:
        static constexpr std::size_t KeyCount = 256;
        static constexpr std::size_t MouseButtonCount = 5;

        void SetActiveContext(InputContext context) noexcept
        {
            const std::size_t next = Index(context);
            if (next != m_activeContext)
            {
                Reset(m_states[m_activeContext]);
                RefreshActions(m_activeContext);
                m_activeContext = next;
            }
        }
        [[nodiscard]] InputContext GetActiveContext() const noexcept
        {
            return m_activeContext == 0 ? InputContext::Editor : InputContext::Game;
        }

        void ProcessWin32Message(UINT message, WPARAM wParam, LPARAM lParam) noexcept
        {
            State& state = m_states[m_activeContext];
            switch (message)
            {
            case WM_KEYDOWN:
            case WM_SYSKEYDOWN:
                if (wParam < KeyCount && (static_cast<std::uint64_t>(lParam) & (1ULL << 30U)) == 0)
                    SetButton(state.keys[static_cast<std::size_t>(wParam)], true);
                break;
            case WM_KEYUP:
            case WM_SYSKEYUP:
                if (wParam < KeyCount)
                    SetButton(state.keys[static_cast<std::size_t>(wParam)], false);
                break;
            case WM_LBUTTONDOWN: SetButton(state.mouse[0], true); break;
            case WM_LBUTTONUP: SetButton(state.mouse[0], false); break;
            case WM_RBUTTONDOWN: SetButton(state.mouse[1], true); break;
            case WM_RBUTTONUP: SetButton(state.mouse[1], false); break;
            case WM_MBUTTONDOWN: SetButton(state.mouse[2], true); break;
            case WM_MBUTTONUP: SetButton(state.mouse[2], false); break;
            case WM_XBUTTONDOWN:
                SetButton(state.mouse[HIWORD(wParam) == XBUTTON1 ? 3 : 4], true);
                break;
            case WM_XBUTTONUP:
                SetButton(state.mouse[HIWORD(wParam) == XBUTTON1 ? 3 : 4], false);
                break;
            case WM_MOUSEMOVE:
            {
                const int x = static_cast<short>(LOWORD(lParam));
                const int y = static_cast<short>(HIWORD(lParam));
                if (state.hasMousePosition)
                {
                    state.mouseDeltaX += x - state.mouseX;
                    state.mouseDeltaY += y - state.mouseY;
                }
                state.mouseX = x;
                state.mouseY = y;
                state.hasMousePosition = true;
                break;
            }
            case WM_MOUSEWHEEL:
                state.wheelDelta += static_cast<short>(HIWORD(wParam));
                break;
            case WM_KILLFOCUS:
                Reset(state);
                break;
            case WM_ACTIVATEAPP:
                if (wParam == FALSE) Reset(state);
                break;
            default:
                break;
            }
            RefreshActions(m_activeContext);
        }

        [[nodiscard]] bool IsKeyDown(std::uint16_t key, InputContext context) const noexcept
        { return key < KeyCount && m_states[Index(context)].keys[key].down; }
        [[nodiscard]] bool WasKeyPressed(std::uint16_t key, InputContext context) const noexcept
        { return key < KeyCount && m_states[Index(context)].keys[key].pressed; }
        [[nodiscard]] bool WasKeyReleased(std::uint16_t key, InputContext context) const noexcept
        { return key < KeyCount && m_states[Index(context)].keys[key].released; }

        [[nodiscard]] bool IsMouseButtonDown(std::size_t button, InputContext context) const noexcept
        { return button < MouseButtonCount && m_states[Index(context)].mouse[button].down; }
        [[nodiscard]] bool WasMouseButtonPressed(std::size_t button, InputContext context) const noexcept
        { return button < MouseButtonCount && m_states[Index(context)].mouse[button].pressed; }
        [[nodiscard]] bool WasMouseButtonReleased(std::size_t button, InputContext context) const noexcept
        { return button < MouseButtonCount && m_states[Index(context)].mouse[button].released; }

        [[nodiscard]] int GetMouseX(InputContext context) const noexcept { return m_states[Index(context)].mouseX; }
        [[nodiscard]] int GetMouseY(InputContext context) const noexcept { return m_states[Index(context)].mouseY; }
        [[nodiscard]] int GetMouseDeltaX(InputContext context) const noexcept { return m_states[Index(context)].mouseDeltaX; }
        [[nodiscard]] int GetMouseDeltaY(InputContext context) const noexcept { return m_states[Index(context)].mouseDeltaY; }
        [[nodiscard]] int GetWheelDelta(InputContext context) const noexcept { return m_states[Index(context)].wheelDelta; }

        [[nodiscard]] bool BindAction(InputContext context, const std::string& action, InputBinding binding)
        {
            if (action.empty()) return false;
            if ((binding.device == InputDevice::Keyboard && binding.code >= KeyCount) ||
                (binding.device == InputDevice::MouseButton && binding.code >= MouseButtonCount))
                return false;
            auto& bindings = m_actions[Index(context)][action];
            for (const auto& existing : bindings)
                if (existing.device == binding.device && existing.code == binding.code) return true;
            bindings.push_back(binding);
            (void)m_actionStates[Index(context)][action];
            RefreshActions(Index(context));
            return true;
        }

        [[nodiscard]] ActionState GetActionState(InputContext context, const std::string& action) const noexcept
        {
            const auto& states = m_actionStates[Index(context)];
            const auto found = states.find(action);
            return found == states.end() ? ActionState{} : found->second;
        }

        // Call once after the frame has consumed input. Events arriving between
        // calls accumulate, so short taps are not lost between timer/render ticks.
        void EndFrame() noexcept
        {
            for (State& state : m_states)
            {
                for (auto& key : state.keys) { key.pressed = false; key.released = false; }
                for (auto& button : state.mouse) { button.pressed = false; button.released = false; }
                state.mouseDeltaX = 0;
                state.mouseDeltaY = 0;
                state.wheelDelta = 0;
            }
            for (auto& contextActions : m_actionStates)
                for (auto& entry : contextActions)
                {
                    entry.second.pressed = false;
                    entry.second.released = false;
                }
        }

    private:
        struct State
        {
            std::array<ButtonState, KeyCount> keys{};
            std::array<ButtonState, MouseButtonCount> mouse{};
            int mouseX = 0;
            int mouseY = 0;
            int mouseDeltaX = 0;
            int mouseDeltaY = 0;
            int wheelDelta = 0;
            bool hasMousePosition = false;
        };

        static constexpr std::size_t Index(InputContext context) noexcept
        { return context == InputContext::Game ? 1U : 0U; }

        static void SetButton(ButtonState& button, bool down) noexcept
        {
            if (button.down == down) return;
            button.down = down;
            if (down) button.pressed = true;
            else button.released = true;
        }

        void RefreshActions(std::size_t context) noexcept
        {
            const State& state = m_states[context];
            auto& actionStates = m_actionStates[context];
            for (const auto& [name, bindings] : m_actions[context])
            {
                bool down = false;
                for (const auto& binding : bindings)
                {
                    const ButtonState& button = binding.device == InputDevice::Keyboard
                        ? state.keys[binding.code] : state.mouse[binding.code];
                    down = down || button.down;
                }
                const auto found = actionStates.find(name);
                if (found == actionStates.end()) continue;
                ActionState& action = found->second;
                if (down != action.down)
                {
                    if (down) action.pressed = true;
                    else action.released = true;
                    action.down = down;
                }
            }
        }

        static void Reset(State& state) noexcept
        {
            for (auto& key : state.keys) SetButton(key, false);
            for (auto& button : state.mouse) SetButton(button, false);
            state.mouseDeltaX = state.mouseDeltaY = state.wheelDelta = 0;
            state.hasMousePosition = false;
        }

        std::array<State, 2> m_states{};
        std::array<std::unordered_map<std::string, std::vector<InputBinding>>, 2> m_actions{};
        std::array<std::unordered_map<std::string, ActionState>, 2> m_actionStates{};
        std::size_t m_activeContext = 0;
    };
}
