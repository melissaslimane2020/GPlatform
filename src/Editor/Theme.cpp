#include "GPlatform/Editor/Theme.hpp"

#include <commctrl.h>
#include <commdlg.h>
#include <algorithm>
#include <array>
#include <fstream>
#include <functional>
#include <cwchar>
#include <iterator>
#include <string_view>

namespace GPlatform::Editor
{
    namespace
    {
        COLORREF* PaletteColor(ThemePalette& palette, std::string_view key) noexcept
        {
            if (key == "window") return &palette.windowBackground;
            if (key == "panel") return &palette.panelBackground;
            if (key == "panel_header") return &palette.panelHeader;
            if (key == "menu") return &palette.menuBackground;
            if (key == "control") return &palette.controlBackground;
            if (key == "button") return &palette.buttonBackground;
            if (key == "button_hover") return &palette.buttonHover;
            if (key == "button_pressed") return &palette.buttonPressed;
            if (key == "text") return &palette.textPrimary;
            if (key == "text_secondary") return &palette.textSecondary;
            if (key == "accent") return &palette.accent;
            if (key == "border") return &palette.border;
            if (key == "selection") return &palette.selectionBackground;
            if (key == "selection_text") return &palette.selectionText;
            if (key == "timeline") return &palette.timelineBackground;
            if (key == "timeline_grid") return &palette.timelineGrid;
            if (key == "video_clip") return &palette.videoClip;
            if (key == "audio_clip") return &palette.audioClip;
            if (key == "warning") return &palette.warning;
            if (key == "error") return &palette.error;
            return nullptr;
        }

        int* MetricValue(ThemeMetrics& metrics, std::string_view key) noexcept
        {
            if (key == "margin") return &metrics.margin;
            if (key == "panel_spacing") return &metrics.panelSpacing;
            if (key == "sponsor_height") return &metrics.sponsorHeight;
            if (key == "prompt_height") return &metrics.promptHeight;
            if (key == "showcase_height") return &metrics.showcaseHeight;
            if (key == "hierarchy_width") return &metrics.hierarchyWidth;
            if (key == "runtime_width") return &metrics.runtimeWidth;
            if (key == "inspector_width") return &metrics.inspectorWidth;
            if (key == "control_height") return &metrics.controlHeight;
            if (key == "button_height") return &metrics.buttonHeight;
            if (key == "title_font_points") return &metrics.titleFontPoints;
            if (key == "body_font_points") return &metrics.bodyFontPoints;
            if (key == "timeline_ruler_height") return &metrics.timelineRulerHeight;
            if (key == "timeline_track_height") return &metrics.timelineTrackHeight;
            if (key == "timeline_label_width") return &metrics.timelineLabelWidth;
            if (key == "button_corner_radius") return &metrics.buttonCornerRadius;
            if (key == "border_thickness") return &metrics.borderThickness;
            return nullptr;
        }

        bool IsButtonControl(HWND window) noexcept
        {
            wchar_t className[32]{};
            if (GetClassNameW(window, className, static_cast<int>(std::size(className))) <= 0)
                return false;
            return _wcsicmp(className, L"Button") == 0;
        }

        bool IsTitleControl(HWND window) noexcept
        {
            wchar_t className[32]{};
            if (GetClassNameW(window, className, static_cast<int>(std::size(className))) <= 0 ||
                _wcsicmp(className, L"Static") != 0) return false;
            RECT bounds{};
            if (!GetWindowRect(window, &bounds)) return false;
            return bounds.right - bounds.left >= 160 && bounds.bottom - bounds.top <= 30;
        }

        void DrawRoundedButton(const DRAWITEMSTRUCT& item, const ThemePalette& palette,
            const ThemeMetrics& metrics) noexcept
        {
            const bool disabled = (item.itemState & ODS_DISABLED) != 0;
            const bool pressed = (item.itemState & ODS_SELECTED) != 0;
            const bool hot = (item.itemState & ODS_HOTLIGHT) != 0;
            const COLORREF fill = disabled ? palette.panelHeader :
                pressed ? palette.buttonPressed : hot ? palette.buttonHover : palette.buttonBackground;
            HBRUSH brush = CreateSolidBrush(fill);
            HPEN pen = CreatePen(PS_SOLID, metrics.borderThickness, palette.border);
            const auto oldBrush = SelectObject(item.hDC, brush);
            const auto oldPen = SelectObject(item.hDC, pen);
            RECT rect = item.rcItem;
            InflateRect(&rect, -1, -1);
            const int radius = metrics.buttonCornerRadius * 2;
            RoundRect(item.hDC, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
            SetBkMode(item.hDC, TRANSPARENT);
            SetTextColor(item.hDC, disabled ? palette.textSecondary : palette.textPrimary);
            wchar_t text[256]{};
            GetWindowTextW(item.hwndItem, text, static_cast<int>(std::size(text)));
            DrawTextW(item.hDC, text, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            if ((item.itemState & ODS_FOCUS) != 0)
            {
                InflateRect(&rect, -5, -5);
                DrawFocusRect(item.hDC, &rect);
            }
            SelectObject(item.hDC, oldBrush);
            SelectObject(item.hDC, oldPen);
            DeleteObject(brush);
            DeleteObject(pen);
        }

        constexpr wchar_t ThemeDialogClass[] = L"GPlatform.Theme.Settings";
        constexpr int ThemeColorButtonBase = 1000;
        constexpr int ThemeMetricEditBase = 2000;
        constexpr int ThemeSaveId = 3000;
        constexpr int ThemeCancelId = 3001;
        constexpr int ThemeDefaultsId = 3002;

        struct ThemeColorEntry
        {
            const wchar_t* label;
            COLORREF ThemePalette::*member;
        };

        constexpr std::array<ThemeColorEntry, 20> ThemeColorEntries{{
            {L"Application background", &ThemePalette::windowBackground},
            {L"Panel background", &ThemePalette::panelBackground},
            {L"Panel header", &ThemePalette::panelHeader},
            {L"Top and popup menu", &ThemePalette::menuBackground},
            {L"Input and list background", &ThemePalette::controlBackground},
            {L"Button background", &ThemePalette::buttonBackground},
            {L"Button hover", &ThemePalette::buttonHover},
            {L"Button pressed", &ThemePalette::buttonPressed},
            {L"Primary text", &ThemePalette::textPrimary},
            {L"Secondary text", &ThemePalette::textSecondary},
            {L"Accent", &ThemePalette::accent},
            {L"Border", &ThemePalette::border},
            {L"Selection background", &ThemePalette::selectionBackground},
            {L"Selection text", &ThemePalette::selectionText},
            {L"Timeline background", &ThemePalette::timelineBackground},
            {L"Timeline grid", &ThemePalette::timelineGrid},
            {L"Video clip", &ThemePalette::videoClip},
            {L"Audio clip", &ThemePalette::audioClip},
            {L"Warning", &ThemePalette::warning},
            {L"Error", &ThemePalette::error}
        }};

        struct ThemeMetricEntry
        {
            const wchar_t* label;
            int ThemeMetrics::*member;
            int minimum;
            int maximum;
        };

        constexpr std::array<ThemeMetricEntry, 17> ThemeMetricEntries{{
            {L"Global margin", &ThemeMetrics::margin, 2, 48},
            {L"Panel spacing", &ThemeMetrics::panelSpacing, 2, 48},
            {L"Sponsor strip height", &ThemeMetrics::sponsorHeight, 24, 120},
            {L"Prompt panel height", &ThemeMetrics::promptHeight, 80, 320},
            {L"Showcase height", &ThemeMetrics::showcaseHeight, 40, 180},
            {L"Hierarchy panel width", &ThemeMetrics::hierarchyWidth, 180, 520},
            {L"Runtime panel width", &ThemeMetrics::runtimeWidth, 150, 420},
            {L"Inspector panel width", &ThemeMetrics::inspectorWidth, 200, 520},
            {L"Control height", &ThemeMetrics::controlHeight, 18, 64},
            {L"Button height", &ThemeMetrics::buttonHeight, 20, 72},
            {L"Title font size", &ThemeMetrics::titleFontPoints, 7, 24},
            {L"Body font size", &ThemeMetrics::bodyFontPoints, 7, 20},
            {L"Timeline ruler height", &ThemeMetrics::timelineRulerHeight, 20, 64},
            {L"Timeline track height", &ThemeMetrics::timelineTrackHeight, 28, 100},
            {L"Timeline label width", &ThemeMetrics::timelineLabelWidth, 90, 300},
            {L"Button corner radius", &ThemeMetrics::buttonCornerRadius, 1, 24},
            {L"Border thickness", &ThemeMetrics::borderThickness, 1, 4}
        }};

        struct ThemeDialogState
        {
            ThemePalette palette;
            ThemeMetrics metrics;
            HWND colorButtons[20]{};
            HWND metricEdits[17]{};
            std::function<bool(const ThemePalette&, const ThemeMetrics&)> commit;
            bool accepted = false;
        };

        void UpdateThemeDialogControls(HWND window, ThemeDialogState& state)
        {
            for (std::size_t i = 0; i < ThemeColorEntries.size(); ++i)
            {
                const COLORREF color = state.palette.*(ThemeColorEntries[i].member);
                wchar_t label[32]{};
                swprintf_s(label, std::size(label), L"#%02X%02X%02X", GetRValue(color), GetGValue(color), GetBValue(color));
                if (state.colorButtons[i]) SetWindowTextW(state.colorButtons[i], label);
            }
            for (std::size_t i = 0; i < ThemeMetricEntries.size(); ++i)
            {
                if (state.metricEdits[i])
                    SetWindowTextW(state.metricEdits[i],
                        std::to_wstring(state.metrics.*(ThemeMetricEntries[i].member)).c_str());
            }
            InvalidateRect(window, nullptr, TRUE);
        }

        LRESULT CALLBACK ThemeDialogProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
        {
            auto* state = reinterpret_cast<ThemeDialogState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
            if (message == WM_NCCREATE)
            {
                const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
                state = static_cast<ThemeDialogState*>(create->lpCreateParams);
                SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
            }
            switch (message)
            {
            case WM_CREATE:
            {
                if (!state) return -1;
                const auto instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE));
                const HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
                for (std::size_t i = 0; i < ThemeColorEntries.size(); ++i)
                {
                    const int column = static_cast<int>(i / 10);
                    const int row = static_cast<int>(i % 10);
                    const int x = 20 + column * 445;
                    const int y = 18 + row * 30;
                    HWND label = CreateWindowExW(0, L"STATIC", ThemeColorEntries[i].label,
                        WS_CHILD | WS_VISIBLE | SS_LEFT, x, y + 4, 220, 22, window, nullptr, instance, nullptr);
                    state->colorButtons[i] = CreateWindowExW(0, L"BUTTON", L"Choose",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, x + 225, y, 130, 26,
                        window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ThemeColorButtonBase + i)),
                        instance, nullptr);
                    if (label) SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
                    if (state->colorButtons[i]) SendMessageW(state->colorButtons[i], WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
                }
                for (std::size_t i = 0; i < ThemeMetricEntries.size(); ++i)
                {
                    const int column = static_cast<int>(i / 9);
                    const int row = static_cast<int>(i % 9);
                    const int x = 20 + column * 445;
                    const int y = 338 + row * 32;
                    HWND label = CreateWindowExW(0, L"STATIC", ThemeMetricEntries[i].label,
                        WS_CHILD | WS_VISIBLE | SS_LEFT, x, y + 4, 190, 22, window, nullptr, instance, nullptr);
                    state->metricEdits[i] = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_AUTOHSCROLL,
                        x + 195, y, 80, 26, window,
                        reinterpret_cast<HMENU>(static_cast<INT_PTR>(ThemeMetricEditBase + i)),
                        instance, nullptr);
                    if (label) SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
                    if (state->metricEdits[i]) SendMessageW(state->metricEdits[i], WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
                }
                const struct { int id; const wchar_t* text; int x; int width; } actions[]{
                    {ThemeDefaultsId, L"Restore Defaults", 20, 150},
                    {ThemeCancelId, L"Cancel", 650, 100},
                    {ThemeSaveId, L"Apply and Save", 760, 140}
                };
                for (const auto& action : actions)
                {
                    HWND button = CreateWindowExW(0, L"BUTTON", action.text,
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                        action.x, 650, action.width, 32, window,
                        reinterpret_cast<HMENU>(static_cast<INT_PTR>(action.id)), instance, nullptr);
                    if (button) SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
                }
                UpdateThemeDialogControls(window, *state);
                return 0;
            }
            case WM_COMMAND:
            {
                if (!state) return 0;
                const int command = LOWORD(wParam);
                if (command >= ThemeColorButtonBase &&
                    command < ThemeColorButtonBase + static_cast<int>(ThemeColorEntries.size()))
                {
                    const auto index = static_cast<std::size_t>(command - ThemeColorButtonBase);
                    static COLORREF customColors[16]{};
                    CHOOSECOLORW chooser{};
                    chooser.lStructSize = sizeof(chooser);
                    chooser.hwndOwner = window;
                    chooser.rgbResult = state->palette.*(ThemeColorEntries[index].member);
                    chooser.lpCustColors = customColors;
                    chooser.Flags = CC_FULLOPEN | CC_RGBINIT;
                    if (ChooseColorW(&chooser))
                    {
                        state->palette.*(ThemeColorEntries[index].member) = chooser.rgbResult;
                        UpdateThemeDialogControls(window, *state);
                    }
                    return 0;
                }
                if (command == ThemeDefaultsId)
                {
                    state->palette = ThemePalette{};
                    state->metrics = ThemeMetrics{};
                    UpdateThemeDialogControls(window, *state);
                    return 0;
                }
                if (command == ThemeCancelId)
                {
                    DestroyWindow(window);
                    return 0;
                }
                if (command == ThemeSaveId)
                {
                    for (std::size_t i = 0; i < ThemeMetricEntries.size(); ++i)
                    {
                        wchar_t text[32]{};
                        GetWindowTextW(state->metricEdits[i], text, static_cast<int>(std::size(text)));
                        wchar_t* end = nullptr;
                        const long parsed = std::wcstol(text, &end, 10);
                        if (end == text || *end != L'\0' ||
                            parsed < ThemeMetricEntries[i].minimum || parsed > ThemeMetricEntries[i].maximum)
                        {
                            MessageBoxW(window, L"One or more layout values are invalid or outside their permitted range.",
                                L"Theme Settings", MB_OK | MB_ICONWARNING);
                            SetFocus(state->metricEdits[i]);
                            return 0;
                        }
                        state->metrics.*(ThemeMetricEntries[i].member) = static_cast<int>(parsed);
                    }
                    if (!state->commit || !state->commit(state->palette, state->metrics))
                    {
                        MessageBoxW(window, L"The theme could not be saved. The previous applied theme was retained.",
                            L"Theme Settings", MB_OK | MB_ICONERROR);
                        return 0;
                    }
                    state->accepted = true;
                    DestroyWindow(window);
                    return 0;
                }
                break;
            }
            case WM_CLOSE:
                DestroyWindow(window);
                return 0;
            }
            return DefWindowProcW(window, message, wParam, lParam);
        }
    }

    ThemeManager& ThemeManager::Instance() noexcept
    {
        static ThemeManager instance;
        return instance;
    }

    ThemeManager::~ThemeManager()
    {
        if (m_bodyFont) DeleteObject(m_bodyFont);
        if (m_titleFont) DeleteObject(m_titleFont);
        if (m_windowBrush) DeleteObject(m_windowBrush);
        if (m_panelBrush) DeleteObject(m_panelBrush);
        if (m_controlBrush) DeleteObject(m_controlBrush);
        if (m_buttonBrush) DeleteObject(m_buttonBrush);
        if (m_menuBrush) DeleteObject(m_menuBrush);
    }

    void ThemeManager::Reset() noexcept
    {
        m_palette = ThemePalette{};
        m_metrics = ThemeMetrics{};
        RebuildResources();
    }

    bool ThemeManager::Load(const std::filesystem::path& path) noexcept
    {
        if (path.empty()) { RebuildResources(); return false; }
        std::ifstream input(path);
        if (!input) { RebuildResources(); return false; }
        ThemePalette palette{};
        ThemeMetrics metrics{};
        std::string line;
        while (std::getline(input, line))
        {
            const auto separator = line.find('=');
            if (separator == std::string::npos) continue;
            const std::string_view key(line.data(), separator);
            const std::string_view value(line.data() + separator + 1, line.size() - separator - 1);
            try
            {
                if (auto* color = PaletteColor(palette, key))
                    *color = static_cast<COLORREF>(std::stoul(std::string(value), nullptr, 16));
                else if (auto* metric = MetricValue(metrics, key))
                    *metric = std::stoi(std::string(value));
            }
            catch (...) { /* Invalid individual tokens retain their safe defaults. */ }
        }
        const auto validMetric = [](int value, int low, int high) { return value >= low && value <= high; };
        if (!validMetric(metrics.margin, 2, 48) || !validMetric(metrics.panelSpacing, 2, 48) ||
            !validMetric(metrics.sponsorHeight, 24, 120) || !validMetric(metrics.promptHeight, 80, 320) ||
            !validMetric(metrics.showcaseHeight, 40, 180) || !validMetric(metrics.hierarchyWidth, 180, 520) ||
            !validMetric(metrics.runtimeWidth, 150, 420) || !validMetric(metrics.inspectorWidth, 200, 520) ||
            !validMetric(metrics.controlHeight, 18, 64) || !validMetric(metrics.buttonHeight, 20, 72) ||
            !validMetric(metrics.titleFontPoints, 7, 24) || !validMetric(metrics.bodyFontPoints, 7, 20) ||
            !validMetric(metrics.timelineRulerHeight, 20, 64) || !validMetric(metrics.timelineTrackHeight, 28, 100) ||
            !validMetric(metrics.timelineLabelWidth, 90, 300) ||
            !validMetric(metrics.buttonCornerRadius, 1, 24) || !validMetric(metrics.borderThickness, 1, 4))
            return false;
        m_palette = palette;
        m_metrics = metrics;
        RebuildResources();
        return true;
    }

    bool ThemeManager::Save(const std::filesystem::path& path) const noexcept
    {
        if (path.empty()) return false;
        try
        {
            std::error_code error;
            std::filesystem::create_directories(path.parent_path(), error);
            if (error) return false;
            const auto temporary = path.wstring() + L".tmp";
            std::ofstream output(std::filesystem::path(temporary), std::ios::trunc);
            if (!output) return false;
            const auto color = [&](const char* key, COLORREF value)
            { output << key << '=' << std::hex << static_cast<unsigned long>(value) << std::dec << '\n'; };
            const auto metric = [&](const char* key, int value) { output << key << '=' << value << '\n'; };
            output << "theme_version=1\n";
            color("window", m_palette.windowBackground); color("panel", m_palette.panelBackground);
            color("panel_header", m_palette.panelHeader); color("menu", m_palette.menuBackground);
            color("control", m_palette.controlBackground); color("button", m_palette.buttonBackground);
            color("button_hover", m_palette.buttonHover); color("button_pressed", m_palette.buttonPressed);
            color("text", m_palette.textPrimary); color("text_secondary", m_palette.textSecondary);
            color("accent", m_palette.accent); color("border", m_palette.border);
            color("selection", m_palette.selectionBackground); color("selection_text", m_palette.selectionText);
            color("timeline", m_palette.timelineBackground); color("timeline_grid", m_palette.timelineGrid);
            color("video_clip", m_palette.videoClip); color("audio_clip", m_palette.audioClip);
            color("warning", m_palette.warning); color("error", m_palette.error);
            metric("margin", m_metrics.margin); metric("panel_spacing", m_metrics.panelSpacing);
            metric("sponsor_height", m_metrics.sponsorHeight); metric("prompt_height", m_metrics.promptHeight);
            metric("showcase_height", m_metrics.showcaseHeight); metric("hierarchy_width", m_metrics.hierarchyWidth);
            metric("runtime_width", m_metrics.runtimeWidth); metric("inspector_width", m_metrics.inspectorWidth);
            metric("control_height", m_metrics.controlHeight); metric("button_height", m_metrics.buttonHeight);
            metric("title_font_points", m_metrics.titleFontPoints); metric("body_font_points", m_metrics.bodyFontPoints);
            metric("timeline_ruler_height", m_metrics.timelineRulerHeight);
            metric("timeline_track_height", m_metrics.timelineTrackHeight);
            metric("timeline_label_width", m_metrics.timelineLabelWidth);
            metric("button_corner_radius", m_metrics.buttonCornerRadius);
            metric("border_thickness", m_metrics.borderThickness);
            output.close();
            if (!output) { DeleteFileW(temporary.c_str()); return false; }
            return MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        }
        catch (...) { return false; }
    }

    bool ThemeManager::EditPalette(HWND owner, const std::filesystem::path& path) noexcept
    {
        static bool registered = false;
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        if (!registered)
        {
            WNDCLASSEXW windowClass{};
            windowClass.cbSize = sizeof(windowClass);
            windowClass.lpfnWndProc = ThemeDialogProcedure;
            windowClass.hInstance = instance;
            windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            windowClass.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
            windowClass.lpszClassName = ThemeDialogClass;
            if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
                return false;
            registered = true;
        }

        ThemeDialogState state{};
        state.palette = m_palette;
        state.metrics = m_metrics;
        state.commit = [this, &path](const ThemePalette& palette, const ThemeMetrics& metrics)
        {
            const auto previousPalette = m_palette;
            const auto previousMetrics = m_metrics;
            m_palette = palette;
            m_metrics = metrics;
            if (!Save(path))
            {
                m_palette = previousPalette;
                m_metrics = previousMetrics;
                return false;
            }
            RebuildResources();
            return true;
        };

        if (owner && IsWindow(owner)) EnableWindow(owner, FALSE);
        HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT,
            ThemeDialogClass, L"GPlatform — Theme and Layout Settings",
            WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
            CW_USEDEFAULT, CW_USEDEFAULT, 930, 760, owner, nullptr, instance, &state);
        if (!dialog)
        {
            if (owner && IsWindow(owner)) EnableWindow(owner, TRUE);
            return false;
        }
        RECT ownerRect{};
        if (owner && GetWindowRect(owner, &ownerRect))
        {
            const int x = ownerRect.left + ((ownerRect.right - ownerRect.left) - 930) / 2;
            const int y = ownerRect.top + ((ownerRect.bottom - ownerRect.top) - 760) / 2;
            SetWindowPos(dialog, HWND_TOP, x, y, 930, 760, SWP_SHOWWINDOW);
        }
        MSG message{};
        while (IsWindow(dialog) && GetMessageW(&message, nullptr, 0, 0) > 0)
        {
            if (!IsDialogMessageW(dialog, &message))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
        if (owner && IsWindow(owner))
        {
            EnableWindow(owner, TRUE);
            SetActiveWindow(owner);
        }
        return state.accepted;
    }

    void ThemeManager::RebuildResources() noexcept
    {
        if (m_bodyFont) DeleteObject(m_bodyFont);
        if (m_titleFont) DeleteObject(m_titleFont);
        if (m_windowBrush) DeleteObject(m_windowBrush);
        if (m_panelBrush) DeleteObject(m_panelBrush);
        if (m_controlBrush) DeleteObject(m_controlBrush);
        if (m_buttonBrush) DeleteObject(m_buttonBrush);
        if (m_menuBrush) DeleteObject(m_menuBrush);
        m_bodyFont = CreateFontW(-MulDiv(m_metrics.bodyFontPoints, 96, 72), 0, 0, 0,
            FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        m_titleFont = CreateFontW(-MulDiv(m_metrics.titleFontPoints, 96, 72), 0, 0, 0,
            FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        m_windowBrush = CreateSolidBrush(m_palette.windowBackground);
        m_panelBrush = CreateSolidBrush(m_palette.panelBackground);
        m_controlBrush = CreateSolidBrush(m_palette.controlBackground);
        m_buttonBrush = CreateSolidBrush(m_palette.buttonBackground);
        m_menuBrush = CreateSolidBrush(m_palette.menuBackground);
    }

    BOOL CALLBACK ThemeManager::ApplyChildTheme(HWND child, LPARAM context) noexcept
    {
        auto* self = reinterpret_cast<ThemeManager*>(context);
        if (!self || !IsWindow(child)) return TRUE;
        const HFONT font = IsTitleControl(child) ? self->m_titleFont : self->m_bodyFont;
        SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        if (IsButtonControl(child))
        {
            const LONG_PTR style = GetWindowLongPtrW(child, GWL_STYLE);
            const LONG_PTR type = style & BS_TYPEMASK;
            if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON)
                SetWindowLongPtrW(child, GWL_STYLE, (style & ~BS_TYPEMASK) | BS_OWNERDRAW);
        }
        InvalidateRect(child, nullptr, TRUE);
        return TRUE;
    }

    void ThemeManager::ApplyToWindow(HWND root) noexcept
    {
        if (!root || !IsWindow(root)) return;
        EnumChildWindows(root, ApplyChildTheme, reinterpret_cast<LPARAM>(this));
        InvalidateRect(root, nullptr, TRUE);
        RedrawWindow(root, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
    }

    HBRUSH ThemeManager::HandleColorMessage(UINT message, WPARAM wParam, LPARAM) noexcept
    {
        HDC dc = reinterpret_cast<HDC>(wParam);
        if (message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX)
        {
            SetTextColor(dc, m_palette.textPrimary);
            SetBkColor(dc, m_palette.controlBackground);
            return m_controlBrush;
        }
        if (message == WM_CTLCOLORSTATIC)
        {
            SetTextColor(dc, m_palette.textPrimary);
            SetBkMode(dc, TRANSPARENT);
            return m_panelBrush;
        }
        if (message == WM_CTLCOLORBTN)
        {
            SetTextColor(dc, m_palette.textPrimary);
            SetBkColor(dc, m_palette.buttonBackground);
            return m_buttonBrush;
        }
        if (message == WM_CTLCOLORDLG)
            return m_panelBrush;
        return m_windowBrush;
    }

    bool ThemeManager::DrawButton(const DRAWITEMSTRUCT* item) noexcept
    {
        if (!item) return false;
        if (item->CtlType == ODT_BUTTON)
        {
            DrawRoundedButton(*item, m_palette, m_metrics);
            return true;
        }
        if (item->CtlType == ODT_STATIC)
        {
            HBRUSH brush = CreateSolidBrush(m_palette.panelBackground);
            HPEN pen = CreatePen(PS_SOLID, m_metrics.borderThickness, m_palette.border);
            const auto oldBrush = SelectObject(item->hDC, brush);
            const auto oldPen = SelectObject(item->hDC, pen);
            RECT rect = item->rcItem;
            InflateRect(&rect, -1, -1);
            const int radius = m_metrics.buttonCornerRadius * 2;
            RoundRect(item->hDC, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
            SelectObject(item->hDC, oldBrush);
            SelectObject(item->hDC, oldPen);
            DeleteObject(brush);
            DeleteObject(pen);
            return true;
        }
        return false;
    }

    LRESULT ThemeManager::HandleCustomDraw(const NMHDR* notification) const noexcept
    {
        if (!notification || notification->code != NM_CUSTOMDRAW) return 0;
        const auto* draw = reinterpret_cast<const NMCUSTOMDRAW*>(notification);
        if (draw->dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
        if (draw->dwDrawStage == CDDS_ITEMPREPAINT)
        {
            auto* mutableDraw = const_cast<NMCUSTOMDRAW*>(draw);
            if ((draw->uItemState & CDIS_SELECTED) != 0)
            {
                mutableDraw->clrText = m_palette.selectionText;
                mutableDraw->clrTextBk = m_palette.selectionBackground;
            }
            else
            {
                mutableDraw->clrText = m_palette.textPrimary;
                mutableDraw->clrTextBk = m_palette.panelBackground;
            }
            return CDRF_DODEFAULT;
        }
        return CDRF_DODEFAULT;
    }
}
