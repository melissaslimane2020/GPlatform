#include "GPlatform/Editor/ThemePreviewSession.hpp"

#include <utility>
#include <mutex>
#include <unordered_set>

namespace GPlatform::Editor
{
    namespace
    {
        std::mutex g_previewSessionMutex;
        std::unordered_set<ThemeManager*> g_activePreviewManagers;
    }

    ThemePreviewSession::ThemePreviewSession(ThemeManager& manager,
        ThemeChangeDispatcher& dispatcher) noexcept
        : m_manager(&manager), m_dispatcher(&dispatcher)
    {
    }

    ThemePreviewSession::~ThemePreviewSession()
    {
        if (m_active && !Cancel()) ReleaseOwnership();
    }

    bool ThemePreviewSession::HasActiveSession(const ThemeManager& manager) noexcept
    {
        std::lock_guard lock(g_previewSessionMutex);
        return g_activePreviewManagers.contains(const_cast<ThemeManager*>(&manager));
    }

    void ThemePreviewSession::SetCommitPath(std::filesystem::path path)
    {
        m_commitPath = std::move(path);
    }

    bool ThemePreviewSession::Capture(Snapshot& snapshot) const noexcept
    {
        if (!m_manager) return false;
        try
        {
            Snapshot candidate;
            if (!m_manager->ExportTokens(candidate.tokens) || !candidate.tokens.Validate())
                return false;
            candidate.widgetStyles = m_manager->WidgetStyles();
            candidate.widgetStates = m_manager->WidgetStateEntries();
            snapshot = std::move(candidate);
            return true;
        }
        catch (...) { return false; }
    }

    bool ThemePreviewSession::Restore(const Snapshot& snapshot) noexcept
    {
        if (!m_manager || !snapshot.tokens.Validate() ||
            !m_manager->ImportTokens(snapshot.tokens))
            return false;

        m_manager->ClearWidgetStyles();
        for (const auto& [key, style] : snapshot.widgetStyles)
            if (!m_manager->SetWidgetStyle(key, style)) return false;

        for (const auto& [key, entry] : snapshot.widgetStates)
        {
            for (std::size_t index = 0; index < entry.styles.size(); ++index)
            {
                if (!entry.styles[index].IsEmpty() &&
                    !m_manager->SetWidgetStateStyle(key,
                        static_cast<WidgetVisualState>(index), entry.styles[index]))
                    return false;
            }
            if (!m_manager->SetWidgetState(key, entry.active)) return false;
        }
        return true;
    }

    ThemeChangeSet ThemePreviewSession::MakeChangeSet(const Snapshot& snapshot) const
    {
        ThemeChangeSet changes;
        changes.hasTokens = true;
        changes.tokens = snapshot.tokens;
        changes.replaceWidgetStylesAndStates = true;
        changes.widgetStyles = snapshot.widgetStyles;
        changes.widgetStates = snapshot.widgetStates;
        return changes;
    }

    bool ThemePreviewSession::Begin()
    {
        if (m_active || !m_manager || !m_dispatcher ||
            !m_dispatcher->BindCurrentThread() || !m_dispatcher->IsUiThread()) return false;
        std::lock_guard lock(g_previewSessionMutex);
        if (g_activePreviewManagers.contains(m_manager)) return false;
        Snapshot original;
        if (!Capture(original)) return false;
        try
        {
            if (!g_activePreviewManagers.insert(m_manager).second) return false;
        }
        catch (...) { return false; }
        m_original = std::move(original);
        m_active = true;
        return true;
    }

    bool ThemePreviewSession::ApplyPreview(const ThemeChangeSet& changes)
    {
        if (!m_active || !m_manager || !m_dispatcher || !m_dispatcher->IsUiThread() ||
            changes.IsEmpty() || !changes.IsValid())
            return false;

        Snapshot before;
        if (!Capture(before)) return false;

        bool applied = true;
        if (changes.hasTokens)
            applied = m_manager->ImportTokens(changes.tokens);

        if (applied && changes.replaceWidgetStylesAndStates)
        {
            m_manager->ClearWidgetStyles();
            for (const auto& [key, style] : changes.widgetStyles)
            {
                if (!m_manager->SetWidgetStyle(key, style)) { applied = false; break; }
            }
            if (applied)
            {
                for (const auto& [key, entry] : changes.widgetStates)
                {
                    for (std::size_t index = 0; index < entry.styles.size(); ++index)
                    {
                        if (!entry.styles[index].IsEmpty() &&
                            !m_manager->SetWidgetStateStyle(key,
                                static_cast<WidgetVisualState>(index), entry.styles[index]))
                        { applied = false; break; }
                    }
                    if (!applied || !m_manager->SetWidgetState(key, entry.active))
                    { applied = false; break; }
                }
            }
        }

        if (!applied)
        {
            // A failed multi-part update must not leave a partially applied theme.
            // Restore the exact pre-call state and notify subscribers of the restored
            // data, not merely of an invalidation request.
            if (Restore(before))
                m_dispatcher->Publish(MakeChangeSet(before));
            return false;
        }

        Snapshot after;
        if (!Capture(after))
        {
            if (Restore(before))
                m_dispatcher->Publish(MakeChangeSet(before));
            return false;
        }

        // Publish an owned, complete description of the state that is now active.
        // This includes token values, base widget styles and every state override,
        // even when the initiating edit changed only one category.
        m_dispatcher->Publish(MakeChangeSet(after));
        return true;
    }

    bool ThemePreviewSession::Commit()
    {
        if (!m_active || !m_manager || !m_dispatcher || !m_dispatcher->IsUiThread() ||
            m_commitPath.empty()) return false;
        // Keep the session active if persistence fails so the caller can retry
        // or Cancel and restore the pre-preview state.
        if (!m_manager->Save(m_commitPath)) return false;
        ReleaseOwnership();
        m_original = Snapshot{};
        return true;
    }

    bool ThemePreviewSession::Cancel()
    {
        if (!m_active || !m_manager || !m_dispatcher || !m_dispatcher->IsUiThread()) return false;
        if (!Restore(m_original)) return false;
        const ThemeChangeSet restored = MakeChangeSet(m_original);
        m_dispatcher->Publish(restored);
        ReleaseOwnership();
        m_original = Snapshot{};
        return true;
    }

    void ThemePreviewSession::ReleaseOwnership() noexcept
    {
        if (!m_active || !m_manager) return;
        std::lock_guard lock(g_previewSessionMutex);
        g_activePreviewManagers.erase(m_manager);
        m_active = false;
    }
}
