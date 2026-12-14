#include "GPlatform/Editor/ThemeChangeDispatcher.hpp"

#include <vector>

namespace GPlatform::Editor
{
    namespace
    {
        constexpr UINT_PTR ThemeDispatcherSubclassId = 0x47505448u;
    }

    ThemeChangeDispatcher::~ThemeChangeDispatcher()
    {
        while (!m_subscriptions.empty())
            Unsubscribe(m_subscriptions.begin()->first);
    }

    void ThemeChangeDispatcher::Subscribe(HWND root, ThemeChangeCallback callback)
    {
        if (!root || !callback || !IsWindow(root)) return;
        const DWORD threadId = GetWindowThreadProcessId(root, nullptr);
        // The current implementation intentionally supports windows owned by
        // the publishing UI thread only. Never call a foreign HWND callback
        // synchronously from the wrong thread.
        if (threadId == 0 || threadId != GetCurrentThreadId()) return;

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

        std::vector<std::shared_ptr<Subscription>> snapshot;
        try
        {
            snapshot.reserve(m_subscriptions.size());
            for (const auto& entry : m_subscriptions) snapshot.push_back(entry.second);
        }
        catch (...) { return; }

        for (const auto& subscription : snapshot)
        {
            if (!subscription || !subscription->root ||
                subscription->threadId != GetCurrentThreadId())
                continue;

            const auto current = m_subscriptions.find(subscription->root);
            if (current == m_subscriptions.end() || current->second != subscription)
                continue;
            if (!IsWindow(subscription->root) ||
                GetWindowThreadProcessId(subscription->root, nullptr) != subscription->threadId)
            {
                Unsubscribe(subscription->root);
                continue;
            }

            try { subscription->callback(subscription->root, changes); }
            catch (...) { /* One faulty subscriber must not block the remaining windows. */ }
        }
    }

    std::size_t ThemeChangeDispatcher::SubscriberCount() const noexcept
    {
        return m_subscriptions.size();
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
