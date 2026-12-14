#pragma once

#include "GPlatform/Editor/Theme.hpp"
#include "GPlatform/Editor/WidgetStylingEngine.hpp"
#include <Windows.h>
#include <commctrl.h>
#include <string>
#include <unordered_map>

namespace GPlatform::Editor
{
    // Resolves a live HWND to the stable logical key owned by ThemeManager.
    using WidgetKeyResolver = std::string(*)(HWND) noexcept;

    // Owns Win32/GDI presentation resources and translates native input/draw
    // notifications into WidgetStylingEngine states. It never owns the engine.
    class Win32WidgetStylingAdapter final
    {
    public:
        explicit Win32WidgetStylingAdapter(WidgetStylingEngine& engine) noexcept;
        ~Win32WidgetStylingAdapter();
        Win32WidgetStylingAdapter(const Win32WidgetStylingAdapter&) = delete;
        Win32WidgetStylingAdapter& operator=(const Win32WidgetStylingAdapter&) = delete;

        void RebuildResources(const ThemePalette& palette, const ThemeMetrics& metrics) noexcept;
        void ApplyToWindow(HWND root, WidgetKeyResolver resolver) noexcept;
        void InvalidateWidget(const std::string& key) noexcept;
        [[nodiscard]] HBRUSH HandleColorMessage(UINT message, WPARAM wParam, LPARAM lParam,
            WidgetKeyResolver resolver) noexcept;
        [[nodiscard]] bool DrawItem(const DRAWITEMSTRUCT* item, WidgetKeyResolver resolver) noexcept;
        [[nodiscard]] LRESULT HandleCustomDraw(const NMHDR* notification, WidgetKeyResolver resolver) noexcept;
        [[nodiscard]] HBRUSH MenuBrush() const noexcept { return m_menuBrush; }
        [[nodiscard]] HBRUSH WindowBrush() const noexcept { return m_windowBrush; }

    private:
        struct ApplyContext { Win32WidgetStylingAdapter* adapter; WidgetKeyResolver resolver; };
        static BOOL CALLBACK ApplyChild(HWND child, LPARAM context) noexcept;
        static LRESULT CALLBACK WidgetInputProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
            UINT_PTR subclassId, DWORD_PTR referenceData) noexcept;
        [[nodiscard]] ResolvedWidgetStyle ResolveKey(const std::string& key, WidgetVisualState state) noexcept;
        [[nodiscard]] ResolvedWidgetStyle Resolve(HWND widget, WidgetKeyResolver resolver,
            WidgetVisualState state) noexcept;
        [[nodiscard]] WidgetVisualState NativeState(HWND widget) const noexcept;
        void ReleaseResources() noexcept;
        [[nodiscard]] HBRUSH BrushForState(const std::string& key, WidgetVisualState state, COLORREF color) noexcept;

        WidgetStylingEngine* m_engine = nullptr;
        WidgetKeyResolver m_resolver = nullptr;
        ThemePalette m_palette{};
        ThemeMetrics m_metrics{};
        HFONT m_bodyFont = nullptr;
        HFONT m_titleFont = nullptr;
        HBRUSH m_windowBrush = nullptr;
        HBRUSH m_panelBrush = nullptr;
        HBRUSH m_controlBrush = nullptr;
        HBRUSH m_buttonBrush = nullptr;
        HBRUSH m_menuBrush = nullptr;
        std::unordered_map<std::string, HFONT> m_widgetFonts;
        std::unordered_map<std::string, HBRUSH> m_widgetBrushes;
        std::unordered_map<std::string, HBRUSH> m_stateBrushes;
        std::unordered_multimap<std::string, HWND> m_widgetWindows;
        static constexpr UINT_PTR InputSubclassId = 0x47505354u;
    };
}
