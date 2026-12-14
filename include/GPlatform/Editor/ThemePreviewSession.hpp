#pragma once

#include "GPlatform/Editor/ThemeChangeDispatcher.hpp"

#include <filesystem>

namespace GPlatform::Editor
{
    class ThemePreviewSession final
    {
    public:
        explicit ThemePreviewSession(
            ThemeManager& manager = ThemeManager::Instance(),
            ThemeChangeDispatcher& dispatcher = GetThemeChangeDispatcher()) noexcept;

        ~ThemePreviewSession();

        ThemePreviewSession(const ThemePreviewSession&) = delete;
        ThemePreviewSession& operator=(const ThemePreviewSession&) = delete;

        void SetCommitPath(std::filesystem::path path);
        [[nodiscard]] bool Begin();
        [[nodiscard]] bool ApplyPreview(const ThemeChangeSet& changes);
        [[nodiscard]] bool Commit();
        [[nodiscard]] bool Cancel();
        [[nodiscard]] bool IsActive() const noexcept { return m_active; }
        [[nodiscard]] static bool HasActiveSession(const ThemeManager& manager) noexcept;

    private:
        struct Snapshot
        {
            ThemeTokenRegistry tokens;
            std::unordered_map<ThemeManager::WidgetKey, ThemeWidgetStyle> widgetStyles;
            std::unordered_map<ThemeManager::WidgetKey, WidgetStylingEngine::Entry> widgetStates;
        };

        [[nodiscard]] bool Capture(Snapshot& snapshot) const noexcept;
        [[nodiscard]] bool Restore(const Snapshot& snapshot) noexcept;
        [[nodiscard]] ThemeChangeSet MakeChangeSet(const Snapshot& snapshot) const;
        void ReleaseOwnership() noexcept;

        ThemeManager* m_manager = nullptr;
        ThemeChangeDispatcher* m_dispatcher = nullptr;
        std::filesystem::path m_commitPath;
        Snapshot m_original;
        bool m_active = false;
    };
}
