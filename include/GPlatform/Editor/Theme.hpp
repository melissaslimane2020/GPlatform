#pragma once

#include <Windows.h>
#include <commctrl.h>
#include <filesystem>
#include <string>
#include <cstdint>
#include <cstddef>
#include <unordered_map>
#include <string_view>
#include <memory>
#include "GPlatform/Editor/WidgetStyleTypes.hpp"
#include "GPlatform/Editor/WidgetStylingEngine.hpp"

namespace GPlatform::Editor
{
    class ThemeTokenRegistry;
    class WidgetStylingEngine;
    class Win32WidgetStylingAdapter;
    // One authoritative set of visual tokens for the Windows editor.
    struct ThemePalette
    {
        COLORREF windowBackground = RGB(22, 26, 34);
        COLORREF panelBackground = RGB(30, 36, 46);
        COLORREF panelHeader = RGB(38, 46, 59);
        COLORREF menuBackground = RGB(25, 31, 41);
        COLORREF controlBackground = RGB(18, 23, 31);
        COLORREF buttonBackground = RGB(47, 58, 74);
        COLORREF buttonHover = RGB(62, 79, 101);
        COLORREF buttonPressed = RGB(31, 111, 184);
        COLORREF textPrimary = RGB(229, 235, 243);
        COLORREF textSecondary = RGB(157, 170, 188);
        COLORREF accent = RGB(55, 145, 230);
        COLORREF border = RGB(57, 68, 84);
        COLORREF selectionBackground = RGB(35, 105, 170);
        COLORREF selectionText = RGB(255, 255, 255);
        COLORREF timelineBackground = RGB(17, 22, 30);
        COLORREF timelineGrid = RGB(49, 60, 75);
        COLORREF videoClip = RGB(48, 112, 174);
        COLORREF audioClip = RGB(42, 135, 105);
        COLORREF warning = RGB(220, 160, 65);
        COLORREF error = RGB(220, 82, 82);
    };

    // Geometry and typography tokens. Coordinates remain owned by each panel's
    // layout function, but all shared dimensions originate here.
    struct ThemeMetrics
    {
        int margin = 10;
        int panelSpacing = 10;
        int sponsorHeight = 42;
        int promptHeight = 138;
        int showcaseHeight = 76;
        int hierarchyWidth = 270;
        int runtimeWidth = 220;
        int inspectorWidth = 280;
        int controlHeight = 24;
        int buttonHeight = 28;
        int titleFontPoints = 10;
        int bodyFontPoints = 9;
        int timelineRulerHeight = 28;
        int timelineTrackHeight = 42;
        int timelineLabelWidth = 150;
        int buttonCornerRadius = 7;
        int borderThickness = 1;
    };

    class ThemeManager final
    {
    public:
        using WidgetKey = std::string;
        static ThemeManager& Instance() noexcept;

        [[nodiscard]] const ThemePalette& Palette() const noexcept { return m_palette; }
        [[nodiscard]] const ThemeMetrics& Metrics() const noexcept { return m_metrics; }
        [[nodiscard]] bool ExportTokens(ThemeTokenRegistry& destination) const noexcept;
        [[nodiscard]] bool LoadSnapshot(const std::filesystem::path& path, ThemeTokenRegistry& tokens,
            std::unordered_map<WidgetKey, ThemeWidgetStyle>& widgetStyles,
            std::unordered_map<WidgetKey, WidgetStylingEngine::Entry>& widgetStates,
            std::unordered_map<WidgetKey, WidgetKey>* widgetIdentityOverrides = nullptr) const noexcept;
        [[nodiscard]] bool ImportTokens(const ThemeTokenRegistry& source) noexcept;
        [[nodiscard]] bool SetWidgetStateStyle(const std::string& key, WidgetVisualState state, const WidgetStylePatch& patch) noexcept;
        [[nodiscard]] const WidgetStylePatch* FindWidgetStateStyle(const std::string& key, WidgetVisualState state) const noexcept;
        [[nodiscard]] bool SetWidgetState(const std::string& key, WidgetVisualState state) noexcept;
        [[nodiscard]] bool RemoveWidgetStateStyle(const std::string& key, WidgetVisualState state) noexcept;
        [[nodiscard]] HBRUSH MenuBrush() const noexcept;
        [[nodiscard]] HBRUSH WindowBrush() const noexcept;
        [[nodiscard]] bool Load(const std::filesystem::path& path) noexcept;
        [[nodiscard]] bool Save(const std::filesystem::path& path) const noexcept;
        void Reset() noexcept;
        [[nodiscard]] bool SetRootIdentity(HWND root, std::string_view logicalId) noexcept;
        void ClearRootIdentity(HWND root) noexcept;
        [[nodiscard]] bool SetWidgetLogicalIdentity(HWND widget, std::string_view logicalId) noexcept;
        void ClearWidgetLogicalIdentity(HWND widget) noexcept;
        [[nodiscard]] std::string GetWidgetLogicalIdentity(HWND widget) const;
        [[nodiscard]] std::size_t RegisterWidgetTreeLogicalIdentities(HWND root) noexcept;
        [[nodiscard]] static WidgetKey BuildWidgetKey(HWND window) noexcept;
        [[nodiscard]] bool SetWidgetStyle(const WidgetKey& key, const ThemeWidgetStyle& style) noexcept;
        [[nodiscard]] bool RemoveWidgetStyle(const WidgetKey& key) noexcept;
        [[nodiscard]] const ThemeWidgetStyle* FindWidgetStyle(const WidgetKey& key) const noexcept;
        [[nodiscard]] ResolvedWidgetStyle ResolveWidgetStyle(const WidgetKey& key, const ThemeWidgetStyle& base, WidgetVisualState state) const noexcept;
        [[nodiscard]] const std::unordered_map<WidgetKey, ThemeWidgetStyle>& WidgetStyles() const noexcept;
        [[nodiscard]] const std::unordered_map<WidgetKey, WidgetStylingEngine::Entry>& WidgetStateEntries() const noexcept;
        [[nodiscard]] const std::unordered_map<WidgetKey, WidgetKey>& WidgetIdentityOverrides() const noexcept
        { return m_widgetIdentityOverrides; }
        void ClearWidgetStyles() noexcept;
        [[nodiscard]] bool EditPalette(HWND owner, const std::filesystem::path& path) noexcept;
        [[nodiscard]] bool EditWidgetInspector(HWND owner, const std::filesystem::path& path) noexcept;
        void ApplyToWindow(HWND root) noexcept;
        [[nodiscard]] HBRUSH HandleColorMessage(UINT message, WPARAM wParam, LPARAM lParam) noexcept;
        [[nodiscard]] bool DrawButton(const DRAWITEMSTRUCT* item) noexcept;
        [[nodiscard]] LRESULT HandleCustomDraw(const NMHDR* notification) noexcept;

        ThemeManager(const ThemeManager&) = delete;
        ThemeManager& operator=(const ThemeManager&) = delete;
        ~ThemeManager();

    private:
        ThemeManager();
        void RebuildResources() noexcept;

        ThemePalette m_palette{};
        ThemeMetrics m_metrics{};
        std::unique_ptr<WidgetStylingEngine> m_stylingEngine;
        std::unique_ptr<Win32WidgetStylingAdapter> m_win32Adapter;
        std::unordered_map<WidgetKey, WidgetKey> m_widgetIdentityOverrides;
    };
}
