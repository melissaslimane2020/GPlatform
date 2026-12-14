#pragma once

#include "GPlatform/Editor/Theme.hpp"
#include "GPlatform/Editor/ThemeTokens.hpp"
#include "GPlatform/Editor/ThemePreviewSession.hpp"

#include <filesystem>
#include <unordered_map>
#include <utility>
#include <string>
#include <variant>
#include <vector>

namespace GPlatform::Editor
{
    enum class ThemeDesignerCategory : unsigned char
    {
        Colors, Typography, Spacing, Components, States, Windows, Timeline, Presets
    };

    enum class ThemeDesignerValueSource : unsigned char { Default, Inherited, Custom };
    enum class ThemeDesignerValidation : unsigned char { Valid, Invalid, Unsupported, ApplyFailed };

    using ThemeDesignerValue = std::variant<COLORREF, int>;

    struct ThemeDesignerToken
    {
        std::string key;
        ThemeDesignerCategory category = ThemeDesignerCategory::Colors;
        ThemeDesignerValue value = COLORREF{};
        ThemeDesignerValueSource source = ThemeDesignerValueSource::Default;
    };

    struct ThemeDesignerDifference
    {
        std::string key;
        ThemeDesignerCategory category = ThemeDesignerCategory::Colors;
        std::string before;
        std::string after;
    };

    // UI-independent transaction model over the existing ThemeManager.
    // It deliberately does not own a second theme engine or persist HWND values.
    class ThemeDesignerModel final
    {
    public:
        explicit ThemeDesignerModel(ThemeManager& manager = ThemeManager::Instance()) noexcept;

        [[nodiscard]] bool Load(const std::filesystem::path& path);
        [[nodiscard]] bool Save(const std::filesystem::path& path);
        [[nodiscard]] bool Export(const std::filesystem::path& path) const;
        [[nodiscard]] bool ApplyPreset(const std::filesystem::path& path);
        // Preset Manager filesystem operations. Only regular .gtheme files in the selected directory are accepted.
        [[nodiscard]] std::vector<std::filesystem::path> ListPresets(const std::filesystem::path& directory) const;
        [[nodiscard]] bool ValidatePreset(const std::filesystem::path& path);
        [[nodiscard]] bool RenamePreset(const std::filesystem::path& directory, const std::filesystem::path& path, std::string_view newName) const;
        [[nodiscard]] bool DeletePreset(const std::filesystem::path& directory, const std::filesystem::path& path) const;
        [[nodiscard]] bool CancelChanges();

        [[nodiscard]] std::vector<ThemeDesignerToken> Tokens(ThemeDesignerCategory category) const;
        [[nodiscard]] bool SelectToken(std::string_view key);
        [[nodiscard]] const std::string& SelectedToken() const noexcept { return m_selectedToken; }
        [[nodiscard]] bool UpdateToken(std::string_view key, const ThemeDesignerValue& value);
        [[nodiscard]] bool ResetToken(std::string_view key);

        [[nodiscard]] bool SelectWidget(std::string_view stableKey);
        [[nodiscard]] const std::string& SelectedWidget() const noexcept { return m_selectedWidget; }
        [[nodiscard]] const ThemeWidgetStyle* SelectedWidgetStyle() const noexcept;
        [[nodiscard]] bool UpdateWidgetStyle(const ThemeWidgetStyle& style);
        [[nodiscard]] bool UpdateWidgetStateStyle(WidgetVisualState state, const WidgetStylePatch& patch);
        [[nodiscard]] bool ResetSelectedWidget();

        [[nodiscard]] bool Undo();
        [[nodiscard]] bool Redo();
        [[nodiscard]] bool CanUndo() const noexcept { return m_historyCursor > 0; }
        [[nodiscard]] bool CanRedo() const noexcept { return m_historyCursor < m_history.size(); }
        [[nodiscard]] bool HasUnsavedChanges() const noexcept;
        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] std::vector<ThemeDesignerDifference> Compare() const;

    private:
        struct Snapshot
        {
            ThemeTokenRegistry tokens;
            std::unordered_map<ThemeManager::WidgetKey, ThemeWidgetStyle> widgetStyles;
            std::unordered_map<ThemeManager::WidgetKey, WidgetStylingEngine::Entry> widgetStates;
        };

        [[nodiscard]] bool Capture(Snapshot& snapshot) const noexcept;
        [[nodiscard]] bool ApplySnapshot(const Snapshot& snapshot) noexcept;
        [[nodiscard]] bool Restore(const Snapshot& snapshot) noexcept;
        [[nodiscard]] bool CommitMutation(const Snapshot& before, const Snapshot& candidate) noexcept;
        [[nodiscard]] static ThemeDesignerCategory CategoryFor(std::string_view key) noexcept;
        [[nodiscard]] static std::vector<std::string> AllTokenKeys();

        ThemeManager* m_manager = nullptr;
        ThemePreviewSession m_previewSession;
        Snapshot m_saved;
        Snapshot m_current;
        std::vector<std::pair<Snapshot, Snapshot>> m_history;
        std::size_t m_historyCursor = 0;
        std::string m_selectedToken;
        std::string m_selectedWidget;
        std::filesystem::path m_path;
        bool m_loaded = false;
    };
}
