#include "GPlatform/Editor/ThemeChangeDispatcher.hpp"

#include <vector>
#include <utility>

namespace GPlatform::Editor
{
    namespace
    {
        constexpr UINT_PTR ThemeDispatcherSubclassId = 0x47505448u;
        constexpr wchar_t ThemeDispatcherWindowClass[] = L"GPlatform.ThemeChangeDispatcher";
    }

    ThemeChangeDispatcher::~ThemeChangeDispatcher()
    {
        if (m_uiThreadId != 0 && GetCurrentThreadId() != m_uiThreadId)
        {
            // Serialize teardown onto the owning UI thread so subclass callbacks
            // never retain a pointer to a destroyed dispatcher.
            HWND dispatchWindow = nullptr;
            {
                std::lock_guard lock(m_pendingMutex);
                dispatchWindow = m_dispatchWindow;
            }
            if (dispatchWindow && IsWindow(dispatchWindow))
                SendMessageW(dispatchWindow, ShutdownMessage, 0, 0);
        }
        else ShutdownOnUiThread();

        std::lock_guard lock(m_pendingMutex);
        m_pending.clear();
    }

    void ThemeChangeDispatcher::ShutdownOnUiThread() noexcept
    {
        if (m_uiThreadId != 0 && GetCurrentThreadId() != m_uiThreadId) return;
        while (!m_subscriptions.empty())
            Unsubscribe(m_subscriptions.begin()->first);
        HWND dispatchWindow = nullptr;
        {
            std::lock_guard lock(m_pendingMutex);
            dispatchWindow = m_dispatchWindow;
            m_dispatchWindow = nullptr;
            m_pending.clear();
        }
        if (dispatchWindow && IsWindow(dispatchWindow))
            DestroyWindow(dispatchWindow);
        m_reentrantQueue.clear();
        m_dispatching = false;
    }

    bool ThemeChangeDispatcher::EnsureDispatchWindow() noexcept
    {
        if (m_uiThreadId == 0) m_uiThreadId = GetCurrentThreadId();
        if (m_uiThreadId != GetCurrentThreadId()) return false;

        std::lock_guard lock(m_pendingMutex);
        if (m_dispatchWindow && IsWindow(m_dispatchWindow)) return true;

        static const ATOM windowClass = []() noexcept {
            WNDCLASSEXW cls{};
            cls.cbSize = sizeof(cls);
            cls.lpfnWndProc = &ThemeChangeDispatcher::DispatchWindowProc;
            cls.hInstance = GetModuleHandleW(nullptr);
            cls.lpszClassName = ThemeDispatcherWindowClass;
            const ATOM registered = RegisterClassExW(&cls);
            return registered ? registered : (GetLastError() == ERROR_CLASS_ALREADY_EXISTS ? 1 : 0);
        }();
        if (!windowClass) return false;

        m_dispatchWindow = CreateWindowExW(0, ThemeDispatcherWindowClass, L"",
            0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), this);
        return m_dispatchWindow != nullptr;
    }

    void ThemeChangeDispatcher::Subscribe(HWND root, ThemeChangeCallback callback)
    {
        if (!root || !callback || !IsWindow(root)) return;
        const DWORD threadId = GetWindowThreadProcessId(root, nullptr);
        if (threadId == 0 || threadId != GetCurrentThreadId()) return;
        if (m_uiThreadId != 0 && m_uiThreadId != threadId) return;
        if (!EnsureDispatchWindow()) return;

        Unsubscribe(root);
        auto subscription = std::make_shared<Subscription>();
        subscription->owner = this;
        subscription->root = root;
        subscription->threadId = threadId;
        subscription->subclassId = ThemeDispatcherSubclassId;
        subscription->callback = std::move(callback);

        if (!SetWindowSubclass(root, &ThemeChangeDispatcher::SubclassProc,
            subscription->subclassId, reinterpret_cast<DWORD_PTR>(subscription.get())))
            return;

        try
        {
            m_subscriptions.emplace(root, std::move(subscription));
        }
        catch (...)
        {
            RemoveWindowSubclass(root, &ThemeChangeDispatcher::SubclassProc, ThemeDispatcherSubclassId);
        }
    }

    void ThemeChangeDispatcher::Unsubscribe(HWND root)
    {
        if (m_uiThreadId != 0 && GetCurrentThreadId() != m_uiThreadId) return;
        const auto found = m_subscriptions.find(root);
        if (found == m_subscriptions.end()) return;
        const auto subscription = found->second;
        if (IsWindow(root) && GetWindowThreadProcessId(root, nullptr) == subscription->threadId)
            RemoveWindowSubclass(root, &ThemeChangeDispatcher::SubclassProc, subscription->subclassId);
        m_subscriptions.erase(found);
    }

    void ThemeChangeDispatcher::Publish(const ThemeChangeSet& changes)
    {
        if (changes.IsEmpty() || !changes.IsValid()) return;
        if (m_uiThreadId == 0) return;
        if (GetCurrentThreadId() == m_uiThreadId)
        {
            DispatchOnUiThread(changes);
            return;
        }

        const ULONG_PTR id = m_nextPendingId.fetch_add(1, std::memory_order_relaxed);
        if (id == 0) return;
        try
        {
            std::lock_guard lock(m_pendingMutex);
            if (!m_dispatchWindow || !IsWindow(m_dispatchWindow)) return;
            m_pending.emplace(id, changes);
            // Post to the dispatcher's private message-only HWND, not to each
            // subscriber HWND. The pending lock serializes posting against
            // dispatcher teardown and prevents posting to a recycled handle.
            if (!PostMessageW(m_dispatchWindow, DispatchMessage, static_cast<WPARAM>(id), 0))
                m_pending.erase(id);
        }
        catch (...)
        {
            std::lock_guard lock(m_pendingMutex);
            m_pending.erase(id);
        }
    }

    void ThemeChangeDispatcher::DispatchPending(ULONG_PTR id) noexcept
    {
        ThemeChangeSet changes;
        {
            std::lock_guard lock(m_pendingMutex);
            const auto found = m_pending.find(id);
            if (found == m_pending.end()) return;
            changes = std::move(found->second);
            m_pending.erase(found);
        }
        DispatchOnUiThread(changes);
    }

    void ThemeChangeDispatcher::DispatchOnUiThread(const ThemeChangeSet& changes) noexcept
    {
        if (GetCurrentThreadId() != m_uiThreadId) return;
        if (m_dispatching)
        {
            try { m_reentrantQueue.push_back(changes); }
            catch (...) { /* Preserve the active delivery if queuing fails. */ }
            return;
        }

        m_dispatching = true;
        const ThemeChangeSet* currentChanges = &changes;
        ThemeChangeSet queuedChanges;
        do
        {
            std::vector<std::shared_ptr<Subscription>> snapshot;
            try
            {
                snapshot.reserve(m_subscriptions.size());
                for (const auto& entry : m_subscriptions) snapshot.push_back(entry.second);
            }
            catch (...)
            {
                m_reentrantQueue.clear();
                break;
            }

            for (const auto& subscription : snapshot)
            {
                if (!subscription || !subscription->root) continue;
                const auto current = m_subscriptions.find(subscription->root);
                if (current == m_subscriptions.end() || current->second != subscription)
                    continue;
                if (!IsWindow(subscription->root) ||
                    GetWindowThreadProcessId(subscription->root, nullptr) != subscription->threadId)
                {
                    Unsubscribe(subscription->root);
                    continue;
                }
                try { subscription->callback(subscription->root, *currentChanges); }
                catch (...) { /* A faulty subscriber must not block other windows. */ }
            }

            if (m_reentrantQueue.empty()) break;
            queuedChanges = std::move(m_reentrantQueue.front());
            m_reentrantQueue.pop_front();
            currentChanges = &queuedChanges;
        } while (true);
        m_dispatching = false;
    }

    std::size_t ThemeChangeDispatcher::SubscriberCount() const noexcept
    {
        return IsUiThread() ? m_subscriptions.size() : 0;
    }

    LRESULT CALLBACK ThemeChangeDispatcher::DispatchWindowProc(HWND window, UINT message,
        WPARAM wParam, LPARAM lParam) noexcept
    {
        auto* owner = reinterpret_cast<ThemeChangeDispatcher*>(
            GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE)
        {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            owner = create ? static_cast<ThemeChangeDispatcher*>(create->lpCreateParams) : nullptr;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(owner));
        }
        if (owner && message == DispatchMessage)
        {
            owner->DispatchPending(static_cast<ULONG_PTR>(wParam));
            return 0;
        }
        if (owner && message == ShutdownMessage)
        {
            owner->ShutdownOnUiThread();
            return 0;
        }
        if (message == WM_NCDESTROY)
        {
            if (owner)
            {
                while (!owner->m_subscriptions.empty())
                    owner->Unsubscribe(owner->m_subscriptions.begin()->first);
                std::lock_guard lock(owner->m_pendingMutex);
                if (owner->m_dispatchWindow == window)
                    owner->m_dispatchWindow = nullptr;
                owner->m_pending.clear();
            }
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    LRESULT CALLBACK ThemeChangeDispatcher::SubclassProc(HWND window, UINT message,
        WPARAM wParam, LPARAM lParam, UINT_PTR subclassId, DWORD_PTR referenceData) noexcept
    {
        auto* subscription = reinterpret_cast<Subscription*>(referenceData);
        if (message == WM_NCDESTROY)
        {
            auto* owner = subscription ? subscription->owner : nullptr;
            const LRESULT result = DefSubclassProc(window, message, wParam, lParam);
            RemoveWindowSubclass(window, &ThemeChangeDispatcher::SubclassProc, subclassId);
            if (owner && subscription) owner->OnWindowDestroyed(window, subscription);
            return result;
        }
        return DefSubclassProc(window, message, wParam, lParam);
    }

    void ThemeChangeDispatcher::OnWindowDestroyed(HWND root, const Subscription* subscription) noexcept
    {
        const auto found = m_subscriptions.find(root);
        if (found != m_subscriptions.end() && found->second.get() == subscription)
            m_subscriptions.erase(found);
    }

    ThemeChangeDispatcher& GetThemeChangeDispatcher() noexcept
    {
        static ThemeChangeDispatcher dispatcher;
        return dispatcher;
    }
}
