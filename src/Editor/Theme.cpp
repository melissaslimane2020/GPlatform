#include "GPlatform/Editor/Theme.hpp"
#include "GPlatform/Editor/ThemeTokens.hpp"
#include "GPlatform/Editor/WidgetStylingEngine.hpp"

#include <commctrl.h>
#include <commdlg.h>
#include <algorithm>
#include <array>
#include <fstream>
#include <functional>
#include <cwchar>
#include <iterator>
#include <string_view>
#include <charconv>
#include <cstdint>
#include <vector>
#include <unordered_map>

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

        std::unordered_map<HWND, std::string> RootLogicalIdentities;
        std::unordered_map<HWND, std::string> WidgetLogicalIdentities;
        std::unordered_map<HWND, std::string> WidgetDescriptors;
        constexpr UINT_PTR WidgetIdentitySubclassId = 0x47505749u;
        LRESULT CALLBACK WidgetIdentityLifetimeProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
            UINT_PTR subclassId, DWORD_PTR) noexcept
        {
            if (message == WM_NCDESTROY) {
                WidgetLogicalIdentities.erase(window);
                WidgetDescriptors.erase(window);
                RemoveWindowSubclass(window, WidgetIdentityLifetimeProc, subclassId);
            }
            return DefSubclassProc(window, message, wParam, lParam);
        }
        std::string EncodeWidgetKey(std::string_view value)
        {
            static constexpr char digits[] = "0123456789ABCDEF";
            std::string encoded; encoded.reserve(value.size() * 2);
            for (unsigned char ch : value) { encoded.push_back(digits[ch >> 4]); encoded.push_back(digits[ch & 15]); }
            return encoded;
        }
        bool DecodeWidgetKey(std::string_view value, std::string& decoded)
        {
            if (value.empty() || value.size() % 2 != 0) return false;
            const auto nibble = [](char ch) -> int {
                if (ch >= '0' && ch <= '9') return ch - '0';
                if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
                if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
                return -1;
            };
            decoded.clear(); decoded.reserve(value.size() / 2);
            for (std::size_t i = 0; i < value.size(); i += 2) {
                const int hi = nibble(value[i]), lo = nibble(value[i + 1]);
                if (hi < 0 || lo < 0) return false;
                decoded.push_back(static_cast<char>((hi << 4) | lo));
            }
            return !decoded.empty();
        }
        bool ParseWidgetKey(std::string_view setting, std::string& id, std::string_view& field)
        {
            constexpr std::string_view prefix = "widget.";
            if (!setting.starts_with(prefix)) return false;
            setting.remove_prefix(prefix.size());
            const auto separator = setting.find('.');
            if (separator == std::string_view::npos) return false;
            auto encodedId = setting.substr(0, separator);
            if (encodedId.starts_with("k")) {
                encodedId.remove_prefix(1);
                if (!DecodeWidgetKey(encodedId, id)) return false;
            } else {
                std::uint64_t legacyId = 0;
                const auto legacyParsed = std::from_chars(encodedId.data(), encodedId.data() + encodedId.size(), legacyId);
                if (legacyParsed.ec == std::errc{} && legacyParsed.ptr == encodedId.data() + encodedId.size() && legacyId > 0)
                    id = "legacy:" + std::to_string(legacyId);
                else if (!DecodeWidgetKey(encodedId, id)) return false;
            }
            field = setting.substr(separator + 1);
            return !field.empty();
        }
        std::string StableWidgetKey(HWND window)
        {
            if (!window || !IsWindow(window)) return {};
            HWND root = GetAncestor(window, GA_ROOT);
            if (!root) root = window;
            const auto rootIt = RootLogicalIdentities.find(root);
            if (rootIt == RootLogicalIdentities.end() || rootIt->second.empty()) return {};
            std::string key = rootIt->second;
            std::vector<HWND> ancestry;
            for (HWND node = window; node && node != root; node = GetParent(node)) ancestry.push_back(node);
            std::reverse(ancestry.begin(), ancestry.end());
            for (HWND node : ancestry) {
                const auto logical = WidgetLogicalIdentities.find(node);
                if (logical != WidgetLogicalIdentities.end()) {
                    key += "/!"; key += EncodeWidgetKey(logical->second);
                    continue;
                }
                wchar_t className[256]{};
                if (GetClassNameW(node, className, static_cast<int>(std::size(className))) <= 0) return {};
                const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, className, -1, nullptr, 0, nullptr, nullptr);
                if (count <= 1) return {};
                std::string utf8(static_cast<std::size_t>(count), '\0');
                if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, className, -1, utf8.data(), count, nullptr, nullptr)) return {};
                utf8.pop_back();
                key += "/" + EncodeWidgetKey(utf8) + ":" + std::to_string(static_cast<std::uint32_t>(GetDlgCtrlID(node)));
                int ordinal = 0;
                HWND parent = GetParent(node);
                for (HWND sibling = parent ? GetWindow(parent, GW_CHILD) : nullptr; sibling && sibling != node; sibling = GetWindow(sibling, GW_HWNDNEXT)) {
                    wchar_t siblingClass[256]{};
                    GetClassNameW(sibling, siblingClass, static_cast<int>(std::size(siblingClass)));
                    if (GetDlgCtrlID(sibling) == GetDlgCtrlID(node) && _wcsicmp(siblingClass, className) == 0) ++ordinal;
                }
                key += ":" + std::to_string(ordinal);
            }
            return key;
        }

        struct WidgetEnumeration { HWND list = nullptr; HWND excluded = nullptr; };

        BOOL CALLBACK AddWidgetToInspector(HWND child, LPARAM parameter) noexcept
        {
            auto* data = reinterpret_cast<WidgetEnumeration*>(parameter);
            if (!data || !IsWindow(child)) return TRUE;
            wchar_t cls[128]{}, title[256]{}, rootTitle[128]{};
            GetClassNameW(child, cls, static_cast<int>(std::size(cls)));
            GetWindowTextW(child, title, static_cast<int>(std::size(title)));
            GetWindowTextW(GetAncestor(child, GA_ROOT), rootTitle, static_cast<int>(std::size(rootTitle)));
            const auto logicalIdentity = ThemeManager::Instance().GetWidgetLogicalIdentity(child);
            const auto widgetKey = ThemeManager::BuildWidgetKey(child);
            wchar_t line[1400]{};
            swprintf_s(line, L"%s  |  %s  |  ID %d  |  %s  |  identity: %S  |  key: %S  |  %p",
                rootTitle, cls, GetDlgCtrlID(child), title, logicalIdentity.c_str(), widgetKey.c_str(), child);
            const LRESULT index = SendMessageW(data->list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line));
            if (index != LB_ERR && index != LB_ERRSPACE)
                SendMessageW(data->list, LB_SETITEMDATA, index, reinterpret_cast<LPARAM>(child));
            return TRUE;
        }

        BOOL CALLBACK EnumerateWidgetTopLevels(HWND top, LPARAM parameter) noexcept
        {
            auto* data = reinterpret_cast<WidgetEnumeration*>(parameter);
            if (!data || top == data->excluded) return TRUE;
            (void)ThemeManager::Instance().RegisterWidgetTreeLogicalIdentities(top);
            return EnumChildWindows(top, AddWidgetToInspector, parameter);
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
            const ThemeMetrics& metrics, const ResolvedWidgetStyle* style) noexcept
        {
            const bool disabled = (item.itemState & ODS_DISABLED) != 0;
            const bool pressed = (item.itemState & ODS_SELECTED) != 0;
            const bool hot = (item.itemState & ODS_HOTLIGHT) != 0;
            const COLORREF inheritedFill = disabled ? palette.panelHeader :
                pressed ? palette.buttonPressed : hot ? palette.buttonHover : palette.buttonBackground;
            const COLORREF stateFill = pressed && style && style->pressed != CLR_INVALID ? style->pressed :
                hot && style && style->hover != CLR_INVALID ? style->hover : inheritedFill;
            const COLORREF fill = style && style->background != CLR_INVALID && !hot && !pressed
                ? style->background : stateFill;
            const COLORREF border = style && style->border != CLR_INVALID ? style->border : palette.border;
            const COLORREF foreground = style && style->foreground != CLR_INVALID ? style->foreground :
                (disabled ? palette.textSecondary : palette.textPrimary);
            const int thickness = style && style->borderThickness >= 0 ? style->borderThickness : metrics.borderThickness;
            const int corner = style && style->cornerRadius >= 0 ? style->cornerRadius : metrics.buttonCornerRadius;
            HBRUSH brush = CreateSolidBrush(fill);
            HPEN pen = CreatePen(PS_SOLID, (std::max)(1, thickness), border);
            const auto oldBrush = SelectObject(item.hDC, brush);
            const auto oldPen = SelectObject(item.hDC, pen);
            RECT rect = item.rcItem;
            InflateRect(&rect, -1, -1);
            const int radius = corner * 2;
            RoundRect(item.hDC, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
            SetBkMode(item.hDC, TRANSPARENT);
            SetTextColor(item.hDC, foreground);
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

    ThemeManager::ThemeManager() : m_stylingEngine(std::make_unique<WidgetStylingEngine>()) {}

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
        for (auto& [id, font] : m_widgetFonts) { (void)id; if (font) DeleteObject(font); }
        for (auto& [id, brush] : m_widgetBrushes) { (void)id; if (brush) DeleteObject(brush); }
    }

    bool ThemeManager::SetRootIdentity(HWND root, std::string_view logicalId) noexcept
    {
        if (!root || !IsWindow(root) || GetAncestor(root, GA_ROOT) != root || logicalId.empty() || logicalId.size() > 1024) return false;
        for (const unsigned char ch : logicalId)
            if (ch == '/' || ch == 92 || ch == '=' || ch == 13 || ch == 10) return false;
        for (const auto& [registeredRoot, registeredId] : RootLogicalIdentities)
            if (registeredRoot != root && IsWindow(registeredRoot) && std::string_view(registeredId) == logicalId) return false;
        try { RootLogicalIdentities[root] = std::string(logicalId); return true; }
        catch (...) { return false; }
    }
    void ThemeManager::ClearRootIdentity(HWND root) noexcept
    {
        RootLogicalIdentities.erase(root);
        for (auto it = WidgetLogicalIdentities.begin(); it != WidgetLogicalIdentities.end();) {
            if (!IsWindow(it->first) || GetAncestor(it->first, GA_ROOT) == root) {
                WidgetDescriptors.erase(it->first);
                if (IsWindow(it->first)) RemoveWindowSubclass(it->first, WidgetIdentityLifetimeProc, WidgetIdentitySubclassId);
                it = WidgetLogicalIdentities.erase(it);
            } else ++it;
        }
    }

    bool ThemeManager::SetWidgetLogicalIdentity(HWND widget, std::string_view logicalId) noexcept
    {
        if (!widget || !IsWindow(widget) || logicalId.empty() || logicalId.size() > 1024) return false;
        const HWND root = GetAncestor(widget, GA_ROOT);
        if (!root || root == widget || !RootLogicalIdentities.contains(root)) return false;
        for (const unsigned char ch : logicalId)
            if (ch == '/' || ch == 92 || ch == '=' || ch < 32 || ch == 127) return false;
        if (!WidgetDescriptors.contains(widget))
            (void)RegisterWidgetTreeLogicalIdentities(root);
        for (auto it = WidgetLogicalIdentities.begin(); it != WidgetLogicalIdentities.end();) {
            if (!IsWindow(it->first)) { it = WidgetLogicalIdentities.erase(it); continue; }
            if (it->first != widget && GetAncestor(it->first, GA_ROOT) == root &&
                std::string_view(it->second) == logicalId) return false;
            ++it;
        }
        if (!SetWindowSubclass(widget, WidgetIdentityLifetimeProc, WidgetIdentitySubclassId, 0)) return false;
        try {
            WidgetLogicalIdentities[widget] = std::string(logicalId);
            const auto descriptor = WidgetDescriptors.find(widget);
            if (descriptor != WidgetDescriptors.end())
                m_widgetIdentityOverrides[descriptor->second] = std::string(logicalId);
            return true;
        }
        catch (...) {
            if (!WidgetLogicalIdentities.contains(widget))
                RemoveWindowSubclass(widget, WidgetIdentityLifetimeProc, WidgetIdentitySubclassId);
            return false;
        }
    }

    void ThemeManager::ClearWidgetLogicalIdentity(HWND widget) noexcept
    {
        if (widget && IsWindow(widget))
            RemoveWindowSubclass(widget, WidgetIdentityLifetimeProc, WidgetIdentitySubclassId);
        const auto descriptor = WidgetDescriptors.find(widget);
        if (descriptor != WidgetDescriptors.end()) {
            m_widgetIdentityOverrides.erase(descriptor->second);
            WidgetDescriptors.erase(descriptor);
        }
        WidgetLogicalIdentities.erase(widget);
    }

    std::string ThemeManager::GetWidgetLogicalIdentity(HWND widget) const
    {
        const auto found = WidgetLogicalIdentities.find(widget);
        return found == WidgetLogicalIdentities.end() ? std::string{} : found->second;
    }

    std::size_t ThemeManager::RegisterWidgetTreeLogicalIdentities(HWND root) noexcept
    {
        if (!root || !IsWindow(root) || GetAncestor(root, GA_ROOT) != root ||
            !RootLogicalIdentities.contains(root)) return 0;
        std::size_t registered = 0;
        try
        {
            const auto toUtf8 = [](const wchar_t* value) -> std::string
            {
                if (!value || !*value) return {};
                const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1, nullptr, 0, nullptr, nullptr);
                if (count <= 1) return {};
                std::string result(static_cast<std::size_t>(count), '\0');
                if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1, result.data(), count, nullptr, nullptr)) return {};
                result.pop_back();
                return result;
            };
            std::function<void(HWND, const std::string&, const std::string&)> visit =
                [&](HWND parent, const std::string& parentIdentity, const std::string& parentDescriptor)
            {
                std::unordered_map<std::string, unsigned> duplicates;
                for (HWND child = GetWindow(parent, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
                {
                    wchar_t className[256]{}, caption[256]{};
                    if (GetClassNameW(child, className, static_cast<int>(std::size(className))) <= 0) continue;
                    const std::string classUtf8 = toUtf8(className);
                    if (classUtf8.empty()) continue;
                    const int controlId = GetDlgCtrlID(child);
                    std::size_t sameClassAndId = 0;
                    for (HWND sibling = GetWindow(parent, GW_CHILD); sibling; sibling = GetWindow(sibling, GW_HWNDNEXT))
                    {
                        wchar_t siblingClass[256]{};
                        if (GetClassNameW(sibling, siblingClass, static_cast<int>(std::size(siblingClass))) > 0 &&
                            GetDlgCtrlID(sibling) == controlId && _wcsicmp(siblingClass, className) == 0)
                            ++sameClassAndId;
                    }
                    std::string identityPart = classUtf8 + ".id." + std::to_string(controlId);
                    if (controlId == 0 || sameClassAndId > 1)
                    {
                        GetWindowTextW(child, caption, static_cast<int>(std::size(caption)));
                        const auto captionUtf8 = toUtf8(caption);
                        identityPart += ".text." + (captionUtf8.empty() ? std::string("unnamed") : captionUtf8);
                    }
                    const std::string encodedPart = EncodeWidgetKey(identityPart);
                    unsigned& occurrence = duplicates[encodedPart];
                    std::string generatedIdentity = parentIdentity + "." + encodedPart;
                    std::string descriptor = parentDescriptor + "." + encodedPart;
                    if (occurrence != 0) {
                        const auto suffix = ".duplicate." + std::to_string(occurrence);
                        generatedIdentity += suffix;
                        descriptor += suffix;
                    }
                    ++occurrence;
                    WidgetDescriptors[child] = descriptor;
                    std::string logicalId = GetWidgetLogicalIdentity(child);
                    if (logicalId.empty()) {
                        const auto override = m_widgetIdentityOverrides.find(descriptor);
                        logicalId = override == m_widgetIdentityOverrides.end() ? generatedIdentity : override->second;
                        if (SetWidgetLogicalIdentity(child, logicalId)) ++registered;
                    }
                    visit(child, logicalId, descriptor);
                }
            };
            const auto rootIdentity = RootLogicalIdentities.at(root);
            visit(root, rootIdentity, rootIdentity);
        }
        catch (...) { return registered; }
        return registered;
    }

    ThemeManager::WidgetKey ThemeManager::BuildWidgetKey(HWND window) noexcept { try { return StableWidgetKey(window); } catch (...) { return {}; } }

    void ThemeManager::Reset() noexcept
    {
        m_palette = ThemePalette{};
        m_metrics = ThemeMetrics{};
        m_widgetStyles.clear();
        if (m_stylingEngine) m_stylingEngine->Clear();
        m_widgetIdentityOverrides.clear();
        RebuildResources();
    }

    bool ThemeManager::ExportTokens(ThemeTokenRegistry& destination) const noexcept
    {
        return destination.Import(m_palette, m_metrics);
    }

    bool ThemeManager::ImportTokens(const ThemeTokenRegistry& source) noexcept
    {
        ThemePalette palette = m_palette;
        ThemeMetrics metrics = m_metrics;
        if (!source.Apply(palette, metrics)) return false;
        m_palette = palette;
        m_metrics = metrics;
        RebuildResources();
        return true;
    }

    bool ThemeManager::SetWidgetStateStyle(const WidgetKey& key, WidgetVisualState state, const WidgetStylePatch& patch) noexcept
    {
        return m_stylingEngine && m_stylingEngine->SetStateStyle(key, state, patch);
    }

    bool ThemeManager::SetWidgetState(const WidgetKey& key, WidgetVisualState state) noexcept
    {
        return m_stylingEngine && m_stylingEngine->SetState(key, state);
    }

    bool ThemeManager::RemoveWidgetStateStyle(const std::string& key, WidgetVisualState state) noexcept
    {
        return m_stylingEngine && m_stylingEngine->RemoveStateStyle(key, state);
    }

    bool ThemeManager::SetWidgetStyle(const WidgetKey& controlId, const ThemeWidgetStyle& style) noexcept
    {
        if (controlId.empty() || style.borderThickness < -1 || style.borderThickness > 8 ||
            style.cornerRadius < -1 || style.cornerRadius > 32 || style.fontPoints < -1 || style.fontPoints > 72 ||
            style.fontWeight < -1 || style.fontWeight > 1000 || style.width < -1 || style.width > 8192 ||
            style.height < -1 || style.height > 8192 || style.fontFace.find_first_of(L"\r\n=") != std::wstring::npos)
            return false;
        try { m_widgetStyles[controlId] = style; RebuildResources(); return true; }
        catch (...) { return false; }
    }

    bool ThemeManager::RemoveWidgetStyle(const WidgetKey& controlId) noexcept
    {
        const auto removed = m_widgetStyles.erase(controlId) != 0;
        if (m_stylingEngine) m_stylingEngine->RemoveWidget(controlId);
        if (removed) RebuildResources();
        return removed;
    }

    const ThemeWidgetStyle* ThemeManager::FindWidgetStyle(const WidgetKey& controlId) const noexcept
    {
        const auto found = m_widgetStyles.find(controlId);
        return found == m_widgetStyles.end() ? nullptr : &found->second;
    }

    bool ThemeManager::Load(const std::filesystem::path& path) noexcept
    {
        if (path.empty()) { RebuildResources(); return false; }
        std::ifstream input(path);
        if (!input) { RebuildResources(); return false; }
        ThemePalette palette{};
        ThemeMetrics metrics{};
        m_widgetStyles.clear();
        if (m_stylingEngine) m_stylingEngine->Clear();
        m_widgetIdentityOverrides.clear();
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
                else if (key.starts_with("widget_identity.k"))
                {
                    std::string descriptor, logicalId;
                    const auto encodedDescriptor = key.substr(std::string_view("widget_identity.k").size());
                    if (DecodeWidgetKey(encodedDescriptor, descriptor) && DecodeWidgetKey(value, logicalId) &&
                        !descriptor.empty() && !logicalId.empty())
                        m_widgetIdentityOverrides[descriptor] = logicalId;
                }
                else
                {
                    std::string id; std::string_view field;
                    if (ParseWidgetKey(key, id, field))
                    {
                        auto& style = m_widgetStyles[id];
                        if (field == "background") style.background = static_cast<COLORREF>(std::stoul(std::string(value), nullptr, 16));
                        else if (field == "foreground") style.foreground = static_cast<COLORREF>(std::stoul(std::string(value), nullptr, 16));
                        else if (field == "border") style.border = static_cast<COLORREF>(std::stoul(std::string(value), nullptr, 16));
                        else if (field == "hover") style.hover = static_cast<COLORREF>(std::stoul(std::string(value), nullptr, 16));
                        else if (field == "pressed") style.pressed = static_cast<COLORREF>(std::stoul(std::string(value), nullptr, 16));
                        else if (field == "border_thickness") style.borderThickness = std::stoi(std::string(value));
                        else if (field == "corner_radius") style.cornerRadius = std::stoi(std::string(value));
                        else if (field == "font_points") style.fontPoints = std::stoi(std::string(value));
                        else if (field == "font_weight") style.fontWeight = std::stoi(std::string(value));
                        else if (field == "font_face") style.fontFace = std::wstring(value.begin(), value.end());
                        else if (field == "width") style.width = std::stoi(std::string(value));
                        else if (field == "height") style.height = std::stoi(std::string(value));
                        else if (field == "enabled") style.enabled = value == "1";
                        else if (field == "visible") style.visible = value == "1";
                    }
                }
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
        for (const auto& [id, style] : m_widgetStyles)
        {
            (void)id;
            if (style.borderThickness < -1 || style.borderThickness > 8 ||
                style.cornerRadius < -1 || style.cornerRadius > 32 ||
                style.fontPoints < -1 || style.fontPoints > 72 ||
                style.fontWeight < -1 || style.fontWeight > 1000 ||
                style.width < -1 || style.width > 8192 || style.height < -1 || style.height > 8192 ||
                style.fontFace.find_first_of(L"\r\n=") != std::wstring::npos) return false;
        }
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
            output << "theme_version=3\n";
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
            for (const auto& [descriptor, logicalId] : m_widgetIdentityOverrides)
                output << "widget_identity.k" << EncodeWidgetKey(descriptor) << '=' << EncodeWidgetKey(logicalId) << '\n';
            for (const auto& [id, style] : m_widgetStyles)
            {
                const auto prefix = "widget.k" + EncodeWidgetKey(id) + ".";
                const auto widgetColor = [&](const char* field, COLORREF value)
                { if (value != CLR_INVALID) output << prefix << field << '=' << std::hex << static_cast<unsigned long>(value) << std::dec << '\n'; };
                const auto widgetMetric = [&](const char* field, int value)
                { if (value >= 0) output << prefix << field << '=' << value << '\n'; };
                widgetColor("background", style.background); widgetColor("foreground", style.foreground);
                widgetColor("border", style.border); widgetColor("hover", style.hover); widgetColor("pressed", style.pressed);
                widgetMetric("border_thickness", style.borderThickness); widgetMetric("corner_radius", style.cornerRadius);
                widgetMetric("font_points", style.fontPoints); widgetMetric("font_weight", style.fontWeight);
                widgetMetric("width", style.width); widgetMetric("height", style.height);
                if (!style.fontFace.empty()) output << prefix << "font_face=" << std::string(style.fontFace.begin(), style.fontFace.end()) << '\n';
                output << prefix << "enabled=" << (style.enabled ? 1 : 0) << '\n';
                output << prefix << "visible=" << (style.visible ? 1 : 0) << '\n';
            }
            output.close();
            if (!output) { DeleteFileW(temporary.c_str()); return false; }
            return MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        }
        catch (...) { return false; }
    }

    bool ThemeManager::EditWidgetInspector(HWND owner, const std::filesystem::path& path) noexcept
    {
        struct State
        {
            ThemeManager* theme;
            std::filesystem::path path;
            HWND owner;
            HWND list = nullptr;
            HWND background = nullptr;
            HWND foreground = nullptr;
            HWND border = nullptr;
            HWND hover = nullptr;
            HWND pressed = nullptr;
            HWND width = nullptr;
            HWND height = nullptr;
            HWND fontPoints = nullptr;
            HWND fontWeight = nullptr;
            HWND fontFace = nullptr;
            HWND identity = nullptr;
            HWND borderThickness = nullptr;
            HWND cornerRadius = nullptr;
            HWND enabled = nullptr;
            HWND visible = nullptr;
            HWND target = nullptr;
            HWND preview = nullptr;
            bool saved = false;
        };
        State state{ this, path, owner };
        constexpr int ListId = 5101, BackgroundId = 5102, ForegroundId = 5103;
        constexpr int WidthId = 5104, HeightId = 5105, FontPointsId = 5106;
        constexpr int FontWeightId = 5107, FontFaceId = 5108, EnabledId = 5109;
        constexpr int ApplyId = 5110, SaveId = 5111, BorderId = 5112, HoverId = 5113;
        constexpr int PressedId = 5114, BorderThicknessId = 5115, CornerRadiusId = 5116, VisibleId = 5117;
        constexpr int IdentityId = 5119;
        const auto create = [](HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style,
            int x, int y, int w, int h, int id) -> HWND
        {
            return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                x, y, w, h, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                GetModuleHandleW(nullptr), nullptr);
        };
        const auto windowProc = [](HWND window, UINT message, WPARAM wParam, LPARAM lParam) -> LRESULT
        {
            auto* data = reinterpret_cast<State*>(GetWindowLongPtrW(window, GWLP_USERDATA));
            if (message == WM_NCCREATE)
            {
                const auto* createInfo = reinterpret_cast<const CREATESTRUCTW*>(lParam);
                SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(createInfo->lpCreateParams));
                return TRUE;
            }
            if (!data) return DefWindowProcW(window, message, wParam, lParam);
            if (message == WM_COMMAND)
            {
                const int id = LOWORD(wParam);
                if (id == ListId && HIWORD(wParam) == LBN_SELCHANGE)
                {
                    const LRESULT index = SendMessageW(data->list, LB_GETCURSEL, 0, 0);
                    data->target = reinterpret_cast<HWND>(SendMessageW(data->list, LB_GETITEMDATA, index, 0));
                    const auto currentIdentity = data->theme->GetWidgetLogicalIdentity(data->target);
                    const int identityLength = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                        currentIdentity.c_str(), -1, nullptr, 0);
                    if (identityLength > 0) {
                        std::wstring identityText(static_cast<std::size_t>(identityLength), L'\0');
                        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, currentIdentity.c_str(), -1,
                            identityText.data(), identityLength);
                        SetWindowTextW(data->identity, identityText.c_str());
                    } else SetWindowTextW(data->identity, L"");
                    const auto* style = data->theme->FindWidgetStyle(StableWidgetKey(data->target));
                    const auto color = [](COLORREF value, COLORREF fallback)
                    {
                        wchar_t text[16]{};
                        swprintf_s(text, L"%06X", static_cast<unsigned>(value == CLR_INVALID ? fallback : value));
                        return std::wstring(text);
                    };
                    const auto set = [](HWND edit, const std::wstring& value) { SetWindowTextW(edit, value.c_str()); };
                    ThemeWidgetStyle defaults{};
                    const auto& value = style ? *style : defaults;
                    set(data->background, color(value.background, data->theme->Palette().controlBackground));
                    set(data->foreground, color(value.foreground, data->theme->Palette().textPrimary));
                    set(data->border, color(value.border, data->theme->Palette().border));
                    set(data->hover, color(value.hover, data->theme->Palette().buttonHover));
                    set(data->pressed, color(value.pressed, data->theme->Palette().buttonPressed));
                    set(data->width, std::to_wstring(value.width));
                    set(data->height, std::to_wstring(value.height));
                    set(data->fontPoints, std::to_wstring(value.fontPoints));
                    set(data->fontWeight, std::to_wstring(value.fontWeight));
                    set(data->fontFace, value.fontFace);
                    set(data->borderThickness, std::to_wstring(value.borderThickness));
                    set(data->cornerRadius, std::to_wstring(value.cornerRadius));
                    SendMessageW(data->enabled, BM_SETCHECK, value.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
                    SendMessageW(data->visible, BM_SETCHECK, value.visible ? BST_CHECKED : BST_UNCHECKED, 0);
                    InvalidateRect(data->preview, nullptr, TRUE);
                    return 0;
                }
                if (id == ApplyId || id == SaveId)
                {
                    if (!data->target) return 0;
                    const auto read = [](HWND edit) { wchar_t value[256]{}; GetWindowTextW(edit, value, 256); return std::wstring(value); };
                    const auto parseColor = [&](HWND edit, COLORREF& output)
                    {
                        const auto value = read(edit);
                        if (value.empty()) return true;
                        wchar_t* end = nullptr; const auto parsed = wcstoul(value.c_str(), &end, 16);
                        if (!end || *end || parsed > 0xfffffful) return false;
                        output = static_cast<COLORREF>(parsed); return true;
                    };
                    ThemeWidgetStyle style{};
                    if (!parseColor(data->background, style.background) || !parseColor(data->foreground, style.foreground) ||
                        !parseColor(data->border, style.border) || !parseColor(data->hover, style.hover) ||
                        !parseColor(data->pressed, style.pressed))
                    {
                        MessageBoxW(window, L"Colors must be six hexadecimal digits (RRGGBB).", L"Widget Inspector", MB_OK | MB_ICONWARNING);
                        return 0;
                    }
                    try
                    {
                        const auto integer = [&](HWND edit, int& target, int minimum, int maximum)
                        {
                            const auto value = read(edit);
                            if (value.empty()) return true;
                            size_t used = 0; const int parsed = std::stoi(value, &used);
                            if (used != value.size() || parsed < minimum || parsed > maximum) return false;
                            target = parsed; return true;
                        };
                        if (!integer(data->width, style.width, 0, 8192) ||
                            !integer(data->height, style.height, 0, 8192) ||
                            !integer(data->fontPoints, style.fontPoints, -1, 72) ||
                            !integer(data->fontWeight, style.fontWeight, -1, 1000) ||
                            !integer(data->borderThickness, style.borderThickness, -1, 8) ||
                            !integer(data->cornerRadius, style.cornerRadius, -1, 32))
                        {
                            MessageBoxW(window, L"Invalid numeric value. Dimensions: 0-8192, font size: -1-72, weight: -1-1000.", L"Widget Inspector", MB_OK | MB_ICONWARNING);
                            return 0;
                        }
                    }
                    catch (...) { MessageBoxW(window, L"Invalid numeric value.", L"Widget Inspector", MB_OK | MB_ICONWARNING); return 0; }
                    style.fontFace = read(data->fontFace);
                    style.enabled = SendMessageW(data->enabled, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    style.visible = SendMessageW(data->visible, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    const auto newIdentity = [&]() {
                        wchar_t value[1024]{}; GetWindowTextW(data->identity, value, static_cast<int>(std::size(value)));
                        const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1, nullptr, 0, nullptr, nullptr);
                        if (count <= 1) return std::string{};
                        std::string result(static_cast<std::size_t>(count), '\0');
                        if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1, result.data(), count, nullptr, nullptr)) return std::string{};
                        result.pop_back(); return result;
                    }();
                    const auto oldIdentity = data->theme->GetWidgetLogicalIdentity(data->target);
                    const auto oldKey = StableWidgetKey(data->target);
                    if (newIdentity.empty())
                    {
                        MessageBoxW(window, L"Logical identity is required. Use a unique stable identifier.", L"Widget Inspector", MB_OK | MB_ICONWARNING);
                        return 0;
                    }
                    if (newIdentity != oldIdentity && !data->theme->SetWidgetLogicalIdentity(data->target, newIdentity))
                    {
                        MessageBoxW(window, L"Identity is invalid or already used by another widget in this window.", L"Widget Inspector", MB_OK | MB_ICONWARNING);
                        return 0;
                    }
                    const auto newKey = StableWidgetKey(data->target);
                    data->saved = false;
                    if (!data->theme->SetWidgetStyle(newKey, style))
                    {
                        if (oldIdentity.empty()) data->theme->ClearWidgetLogicalIdentity(data->target);
                        else (void)data->theme->SetWidgetLogicalIdentity(data->target, oldIdentity);
                        MessageBoxW(window, L"Could not apply this widget style.", L"Widget Inspector", MB_OK | MB_ICONERROR);
                        return 0;
                    }
                    if (oldKey != newKey) (void)data->theme->RemoveWidgetStyle(oldKey);
                    HWND root = GetAncestor(data->target, GA_ROOT);
                    data->theme->ApplyToWindow(root);
                    InvalidateRect(root, nullptr, TRUE);
                    InvalidateRect(data->preview, nullptr, TRUE);
                    if (id == SaveId)
                    {
                        data->saved = data->theme->Save(data->path);
                        if (!data->saved) MessageBoxW(window, L"Theme file could not be saved.", L"Widget Inspector", MB_OK | MB_ICONERROR);
                    }
                    return 0;
                }
                if (id == IDCANCEL) { DestroyWindow(window); return 0; }
            }
            if (message == WM_DRAWITEM && wParam == 5118)
            {
                const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
                if (item)
                {
                    const auto readColor = [](HWND edit, COLORREF fallback) {
                        wchar_t value[32]{}; GetWindowTextW(edit, value, 32);
                        if (!value[0]) return fallback;
                        wchar_t* end = nullptr; const auto parsed = wcstoul(value, &end, 16);
                        return end && *end == 0 && parsed <= 0xfffffful ? static_cast<COLORREF>(parsed) : fallback;
                    };
                    const COLORREF colors[] = {
                        readColor(data->background, data->theme->Palette().buttonBackground),
                        readColor(data->hover, data->theme->Palette().buttonHover),
                        readColor(data->pressed, data->theme->Palette().buttonPressed)
                    };
                    const COLORREF foreground = readColor(data->foreground, data->theme->Palette().textPrimary);
                    const COLORREF edge = readColor(data->border, data->theme->Palette().border);
                    const auto readInt = [](HWND edit, int fallback, int low, int high) {
                        wchar_t value[32]{}; GetWindowTextW(edit, value, 32);
                        if (!value[0]) return fallback;
                        wchar_t* end = nullptr; const long parsed = wcstol(value, &end, 10);
                        return end && *end == 0 && parsed >= low && parsed <= high ? static_cast<int>(parsed) : fallback;
                    };
                    const int points = readInt(data->fontPoints, 9, 1, 72);
                    const int weight = readInt(data->fontWeight, FW_NORMAL, 0, 1000);
                    const int thickness = readInt(data->borderThickness, 1, 1, 8);
                    const int radius = readInt(data->cornerRadius, 7, 0, 32);
                    wchar_t face[128]{}; GetWindowTextW(data->fontFace, face, 128);
                    if (!face[0]) wcscpy_s(face, L"Segoe UI");
                    HFONT previewFont = CreateFontW(-MulDiv(points, 96, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, face);
                    RECT bounds = item->rcItem; InflateRect(&bounds, -3, -3);
                    const int gap = 8, sampleWidth = (bounds.right - bounds.left - gap * 2) / 3;
                    const auto oldFont = SelectObject(item->hDC, previewFont ? previewFont : GetStockObject(DEFAULT_GUI_FONT));
                    SetBkMode(item->hDC, TRANSPARENT);
                    for (int state = 0; state < 3; ++state) {
                        RECT rect{ bounds.left + state * (sampleWidth + gap), bounds.top,
                            bounds.left + state * (sampleWidth + gap) + sampleWidth, bounds.bottom };
                        HBRUSH brush = CreateSolidBrush(colors[state]);
                        HPEN pen = CreatePen(PS_SOLID, thickness, edge);
                        const auto oldBrush = SelectObject(item->hDC, brush);
                        const auto oldPen = SelectObject(item->hDC, pen);
                        RoundRect(item->hDC, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
                        SetTextColor(item->hDC, foreground);
                        const wchar_t* caption = state == 0 ? L"Normal" : state == 1 ? L"Hover" : L"Pressed";
                        DrawTextW(item->hDC, caption, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                        SelectObject(item->hDC, oldBrush); SelectObject(item->hDC, oldPen);
                        DeleteObject(brush); DeleteObject(pen);
                    }
                    SelectObject(item->hDC, oldFont);
                    if (previewFont) DeleteObject(previewFont);
                    return TRUE;
                }
            }
            if (message == WM_COMMAND && HIWORD(wParam) == EN_CHANGE) InvalidateRect(data->preview, nullptr, TRUE);
            if (message == WM_CLOSE) { DestroyWindow(window); return 0; }
            return DefWindowProcW(window, message, wParam, lParam);
        };
        static const wchar_t className[] = L"GPlatform.Theme.WidgetInspector";
        static bool registered = false;
        if (!registered)
        {
            WNDCLASSEXW wc{ sizeof(wc) };
            wc.lpfnWndProc = windowProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
            wc.lpszClassName = className;
            registered = RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
        }
        if (!registered) return false;
        HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME, className, L"GPlatform — Widget Inspector",
            WS_CAPTION | WS_SYSMENU | WS_POPUP | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 760, 680,
            owner, nullptr, GetModuleHandleW(nullptr), &state);
        if (!dialog) return false;
        state.list = create(dialog, L"LISTBOX", L"", LBS_NOTIFY | WS_BORDER | WS_VSCROLL, 12, 12, 350, 490, ListId);
        const auto label = [&](const wchar_t* text, int y) { create(dialog, L"STATIC", text, 0, 380, y, 130, 22, 0); };
        const auto edit = [&](const wchar_t* text, int y, int id) { return create(dialog, L"EDIT", text, WS_BORDER | ES_AUTOHSCROLL, 515, y, 205, 24, id); };
        label(L"Background (hex RGB)", 18); state.background = edit(L"", 16, BackgroundId);
        label(L"Text color (hex RGB)", 54); state.foreground = edit(L"", 52, ForegroundId);
        label(L"Border color (hex RGB)", 90); state.border = edit(L"", 88, BorderId);
        label(L"Hover color (hex RGB)", 126); state.hover = edit(L"", 124, HoverId);
        label(L"Pressed color (hex RGB)", 162); state.pressed = edit(L"", 160, PressedId);
        label(L"Width (blank = inherit)", 198); state.width = edit(L"", 196, WidthId);
        label(L"Height (blank = inherit)", 234); state.height = edit(L"", 232, HeightId);
        label(L"Font size (blank = inherit)", 270); state.fontPoints = edit(L"", 268, FontPointsId);
        label(L"Font weight (400 normal)", 306); state.fontWeight = edit(L"", 304, FontWeightId);
        label(L"Font family", 342); state.fontFace = edit(L"", 340, FontFaceId);
        label(L"Border thickness (-1 inherit)", 378); state.borderThickness = edit(L"", 376, BorderThicknessId);
        label(L"Corner radius (-1 inherit)", 414); state.cornerRadius = edit(L"", 412, CornerRadiusId);
        label(L"Permanent logical identity", 448);
        state.identity = edit(L"", 446, IdentityId);
        state.enabled = create(dialog, L"BUTTON", L"Enabled", BS_AUTOCHECKBOX, 380, 480, 100, 24, EnabledId);
        state.visible = create(dialog, L"BUTTON", L"Visible", BS_AUTOCHECKBOX, 490, 480, 100, 24, VisibleId);
        create(dialog, L"BUTTON", L"Apply to selected", BS_PUSHBUTTON, 380, 514, 160, 30, ApplyId);
        create(dialog, L"BUTTON", L"Apply and Save Theme", BS_DEFPUSHBUTTON, 545, 514, 175, 30, SaveId);
        state.preview = create(dialog, L"STATIC", L"", SS_OWNERDRAW | WS_BORDER, 380, 554, 340, 66, 5118);
        WidgetEnumeration enumeration{ state.list, dialog };
        EnumThreadWindows(GetCurrentThreadId(), EnumerateWidgetTopLevels, reinterpret_cast<LPARAM>(&enumeration));
        EnableWindow(owner, FALSE);
        MSG message{};
        while (IsWindow(dialog) && GetMessageW(&message, nullptr, 0, 0) > 0)
        {
            if (!IsDialogMessageW(dialog, &message)) { TranslateMessage(&message); DispatchMessageW(&message); }
        }
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
        return state.saved;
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
        for (auto& [id, font] : m_widgetFonts) { (void)id; if (font) DeleteObject(font); }
        for (auto& [id, brush] : m_widgetBrushes) { (void)id; if (brush) DeleteObject(brush); }
        m_widgetFonts.clear();
        m_widgetBrushes.clear();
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
        for (const auto& [id, style] : m_widgetStyles)
        {
            if (style.background != CLR_INVALID) m_widgetBrushes.emplace(id, CreateSolidBrush(style.background));
            if (style.fontPoints < 0 && style.fontFace.empty() && style.fontWeight < 0) continue;
            const int points = style.fontPoints >= 0 ? style.fontPoints : m_metrics.bodyFontPoints;
            const int weight = style.fontWeight >= 0 ? style.fontWeight : FW_NORMAL;
            const wchar_t* face = style.fontFace.empty() ? L"Segoe UI" : style.fontFace.c_str();
            HFONT font = CreateFontW(-MulDiv(points, 96, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, face);
            if (font) m_widgetFonts.emplace(id, font);
        }
    }

    BOOL CALLBACK ThemeManager::ApplyChildTheme(HWND child, LPARAM context) noexcept
    {
        auto* self = reinterpret_cast<ThemeManager*>(context);
        if (!self || !IsWindow(child)) return TRUE;
        const auto* style = self->FindWidgetStyle(StableWidgetKey(child));
        const auto widgetId = StableWidgetKey(child);
        const HFONT font = style && self->m_widgetFonts.contains(widgetId) ? self->m_widgetFonts.at(widgetId) :
            (IsTitleControl(child) ? self->m_titleFont : self->m_bodyFont);
        SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        if (style)
        {
            EnableWindow(child, style->enabled ? TRUE : FALSE);
            ShowWindow(child, style->visible ? SW_SHOWNA : SW_HIDE);
            if (style->width > 0 || style->height > 0)
            {
                RECT bounds{};
                if (GetWindowRect(child, &bounds))
                {
                    HWND parent = GetParent(child);
                    POINT origin{ bounds.left, bounds.top };
                    if (parent) ScreenToClient(parent, &origin);
                    SetWindowPos(child, nullptr, origin.x, origin.y,
                        style->width > 0 ? style->width : bounds.right - bounds.left,
                        style->height > 0 ? style->height : bounds.bottom - bounds.top,
                        SWP_NOZORDER | SWP_NOACTIVATE);
                }
            }
        }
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

    HBRUSH ThemeManager::HandleColorMessage(UINT message, WPARAM wParam, LPARAM lParam) noexcept
    {
        HDC dc = reinterpret_cast<HDC>(wParam);
        const HWND control = reinterpret_cast<HWND>(lParam);
        const auto* style = FindWidgetStyle(StableWidgetKey(control));
        const auto brush = m_widgetBrushes.find(StableWidgetKey(control));
        if (style)
        {
            SetTextColor(dc, style->foreground != CLR_INVALID ? style->foreground : m_palette.textPrimary);
            if (style->background != CLR_INVALID)
            {
                SetBkColor(dc, style->background);
                return brush != m_widgetBrushes.end() ? brush->second : m_controlBrush;
            }
        }
        if (message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX)
        {
            SetTextColor(dc, style && style->foreground != CLR_INVALID ? style->foreground : m_palette.textPrimary);
            const COLORREF background = style && style->background != CLR_INVALID ? style->background : m_palette.controlBackground;
            SetBkColor(dc, background);
            return style && brush != m_widgetBrushes.end() ? brush->second : m_controlBrush;
        }
        if (message == WM_CTLCOLORSTATIC)
        {
            SetTextColor(dc, style && style->foreground != CLR_INVALID ? style->foreground : m_palette.textPrimary);
            if (style && style->background != CLR_INVALID)
            {
                SetBkColor(dc, style->background);
                return brush != m_widgetBrushes.end() ? brush->second : m_panelBrush;
            }
            SetBkMode(dc, TRANSPARENT);
            return m_panelBrush;
        }
        if (message == WM_CTLCOLORBTN)
        {
            SetTextColor(dc, style && style->foreground != CLR_INVALID ? style->foreground : m_palette.textPrimary);
            const COLORREF background = style && style->background != CLR_INVALID ? style->background : m_palette.buttonBackground;
            SetBkColor(dc, background);
            return style && brush != m_widgetBrushes.end() ? brush->second : m_buttonBrush;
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
            const auto key = StableWidgetKey(item->hwndItem);
            WidgetVisualState state = WidgetVisualState::Normal;
            if ((item->itemState & ODS_DISABLED) != 0) state = WidgetVisualState::Disabled;
            else if ((item->itemState & ODS_SELECTED) != 0) state = WidgetVisualState::Pressed;
            else if ((item->itemState & ODS_CHECKED) != 0) state = WidgetVisualState::Selected;
            else if ((item->itemState & ODS_HOTLIGHT) != 0) state = WidgetVisualState::Hover;
            else if ((item->itemState & ODS_FOCUS) != 0) state = WidgetVisualState::Focus;
            if (m_stylingEngine) (void)m_stylingEngine->SetState(key, state);
            const auto* base = FindWidgetStyle(key);
            const ThemeWidgetStyle emptyBase{};
            const auto& inherited = base ? *base : emptyBase;
            auto resolved = m_stylingEngine ? m_stylingEngine->Resolve(key, inherited) :
                ResolvedWidgetStyle{inherited.background, inherited.foreground, inherited.border,
                    inherited.hover, inherited.pressed, inherited.borderThickness, inherited.cornerRadius};
            if (state == WidgetVisualState::Hover && resolved.background != CLR_INVALID)
                resolved.hover = resolved.background;
            if (state == WidgetVisualState::Pressed && resolved.background != CLR_INVALID)
                resolved.pressed = resolved.background;
            DrawRoundedButton(*item, m_palette, m_metrics, &resolved);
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

    LRESULT ThemeManager::HandleCustomDraw(const NMHDR* notification) noexcept
    {
        if (!notification || notification->code != NM_CUSTOMDRAW) return 0;
        const auto* draw = reinterpret_cast<const NMCUSTOMDRAW*>(notification);
        if (draw->dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
        if (draw->dwDrawStage == CDDS_ITEMPREPAINT)
        {
            const auto key = StableWidgetKey(notification->hwndFrom);
            WidgetVisualState state = WidgetVisualState::Normal;
            if ((draw->uItemState & CDIS_DISABLED) != 0) state = WidgetVisualState::Disabled;
            else if ((draw->uItemState & CDIS_SELECTED) != 0) state = WidgetVisualState::Selected;
            else if ((draw->uItemState & CDIS_HOT) != 0) state = WidgetVisualState::Hover;
            else if ((draw->uItemState & CDIS_FOCUS) != 0) state = WidgetVisualState::Focus;
            if (m_stylingEngine) (void)m_stylingEngine->SetState(key, state);
            const auto* base = FindWidgetStyle(key);
            const ThemeWidgetStyle emptyBase{};
            const auto& inherited = base ? *base : emptyBase;
            const auto resolved = m_stylingEngine ? m_stylingEngine->Resolve(key, inherited) :
                ResolvedWidgetStyle{inherited.background, inherited.foreground, inherited.border,
                    inherited.hover, inherited.pressed, inherited.borderThickness, inherited.cornerRadius};
            auto* mutableDraw = const_cast<NMCUSTOMDRAW*>(draw);
            mutableDraw->clrText = resolved.foreground != CLR_INVALID ? resolved.foreground :
                (state == WidgetVisualState::Disabled ? m_palette.textSecondary :
                    state == WidgetVisualState::Selected ? m_palette.selectionText : m_palette.textPrimary);
            mutableDraw->clrTextBk = resolved.background != CLR_INVALID ? resolved.background :
                (state == WidgetVisualState::Disabled ? m_palette.panelHeader :
                    state == WidgetVisualState::Selected ? m_palette.selectionBackground : m_palette.panelBackground);
            return CDRF_DODEFAULT;
        }
        return CDRF_DODEFAULT;
    }
}
