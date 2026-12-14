#pragma once

#include "GPlatform/Editor/ThemeChangeSet.hpp"

#include <Windows.h>
#include <commctrl.h>
#include <functional>
#include <memory>
#include <mutex>
#include <atomic>
#include <deque>
#include <unordered_map>

namespace GPlatform::Editor
{
    using ThemeChangeCallback = std::function<void(HWND, const ThemeChangeSet&)>;

    // UI-thread dispatcher. Subscriptions and HWND callbacks are owned by one UI
    // thread; cross-thread publishers enqueue owned change sets to a private
    // message-only window and never call subscriber procedures directly.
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
        [[nodiscard]] bool BindCurrentThread() noexcept { return EnsureDispatchWindow(); }

        [[nodiscard]] std::size_t SubscriberCount() const noexcept;
        [[nodiscard]] bool IsUiThread() const noexcept
        { const DWORD owner = m_uiThreadId.load(std::memory_order_acquire); return owner != 0 && GetCurrentThreadId() == owner; }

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
        [[nodiscard]] bool EnsureDispatchWindow() noexcept;
        void DispatchPending(ULONG_PTR id) noexcept;
        void DispatchOnUiThread(const ThemeChangeSet& changes) noexcept;
        void ShutdownOnUiThread() noexcept;
        static LRESULT CALLBACK DispatchWindowProc(HWND window, UINT message,
            WPARAM wParam, LPARAM lParam) noexcept;

        static constexpr UINT DispatchMessage = WM_APP + 0x4B;
        static constexpr UINT ShutdownMessage = WM_APP + 0x4C;
        HWND m_dispatchWindow = nullptr;
        std::atomic<DWORD> m_uiThreadId{0};
        std::atomic<ULONG_PTR> m_nextPendingId{1};
        std::mutex m_pendingMutex;
        std::unordered_map<ULONG_PTR, ThemeChangeSet> m_pending;
        std::deque<ThemeChangeSet> m_reentrantQueue;
        bool m_dispatching = false;
        std::unordered_map<HWND, std::shared_ptr<Subscription>> m_subscriptions;
    };

    [[nodiscard]] ThemeChangeDispatcher& GetThemeChangeDispatcher() noexcept;
}
