#pragma once

#include "GPlatform/Editor/ThemeChangeSet.hpp"

#include <Windows.h>
#include <commctrl.h>
#include <functional>
#include <memory>
#include <unordered_map>

namespace GPlatform::Editor
{
    using ThemeChangeCallback = std::function<void(HWND, const ThemeChangeSet&)>;

    // UI-thread dispatcher. Subscriptions are bound to the creating UI thread;
    // cross-thread delivery is deliberately rejected rather than invoking Win32
    // callbacks on the wrong thread.
    class ThemeChangeDispatcher final
    {
    public:
        ThemeChangeDispatcher() = default;
        ThemeChangeDispatcher(const ThemeChangeDispatcher&) = delete;
        ThemeChangeDispatcher& operator=(const ThemeChangeDispatcher&) = delete;
        ~ThemeChangeDispatcher();

        void Subscribe(HWND root, ThemeChangeCallback callback);
        void Unsubscribe(HWND root);
        void Publish(const ThemeChangeSet& changes);

        [[nodiscard]] std::size_t SubscriberCount() const noexcept;

    private:
        struct Subscription
        {
            ThemeChangeDispatcher* owner = nullptr;
            HWND root = nullptr;
            DWORD threadId = 0;
            ULONG_PTR subclassId = 0;
            ThemeChangeCallback callback;
        };

        static LRESULT CALLBACK SubclassProc(HWND window, UINT message, WPARAM wParam,
            LPARAM lParam, UINT_PTR subclassId, DWORD_PTR referenceData) noexcept;
        void OnWindowDestroyed(HWND root, const Subscription* subscription) noexcept;

        std::unordered_map<HWND, std::shared_ptr<Subscription>> m_subscriptions;
    };

    [[nodiscard]] ThemeChangeDispatcher& GetThemeChangeDispatcher() noexcept;
}
