#include "GPlatform/Editor/Theme.hpp"
#include "GPlatform/Editor/ThemeTokens.hpp"
#include "GPlatform/Editor/ThemeDesigner.hpp"
#include "GPlatform/Editor/WidgetStylingEngine.hpp"
#include "GPlatform/Editor/Win32WidgetStylingAdapter.hpp"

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
#include <utility>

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
        bool ParseWidgetStateSetting(std::string_view setting, std::string& id,
            WidgetVisualState& state, std::string_view& field) noexcept
        {
            constexpr std::string_view prefix = "widget_state.k";
            if (!setting.starts_with(prefix)) return false;
            setting.remove_prefix(prefix.size());
            const auto idEnd = setting.find('.');
            if (idEnd == std::string_view::npos || !DecodeWidgetKey(setting.substr(0, idEnd), id)) return false;
            setting.remove_prefix(idEnd + 1);
            const auto stateEnd = setting.find('.');
            if (stateEnd == std::string_view::npos) return false;
            const auto stateName = setting.substr(0, stateEnd);
            if (stateName == "normal") state = WidgetVisualState::Normal;
            else if (stateName == "hover") state = WidgetVisualState::Hover;
            else if (stateName == "pressed") state = WidgetVisualState::Pressed;
            else if (stateName == "focus") state = WidgetVisualState::Focus;
            else if (stateName == "selected") state = WidgetVisualState::Selected;
            else if (stateName == "disabled") state = WidgetVisualState::Disabled;
            else if (stateName == "checked") state = WidgetVisualState::Checked;
            else if (stateName == "expanded") state = WidgetVisualState::Expanded;
            else if (stateName == "collapsed") state = WidgetVisualState::Collapsed;
            else if (stateName == "error") state = WidgetVisualState::Error;
            else if (stateName == "warning") state = WidgetVisualState::Warning;
            else if (stateName == "loading") state = WidgetVisualState::Loading;
            else return false;
            field = setting.substr(stateEnd + 1);
            return !field.empty();
        }

        const char* WidgetStateName(WidgetVisualState state) noexcept
        {
            switch (state)
            {
            case WidgetVisualState::Normal: return "normal";
            case WidgetVisualState::Hover: return "hover";
            case WidgetVisualState::Pressed: return "pressed";
            case WidgetVisualState::Focus: return "focus";
            case WidgetVisualState::Selected: return "selected";
            case WidgetVisualState::Disabled: return "disabled";
            case WidgetVisualState::Checked: return "checked";
            case WidgetVisualState::Expanded: return "expanded";
            case WidgetVisualState::Collapsed: return "collapsed";
            case WidgetVisualState::Error: return "error";
            case WidgetVisualState::Warning: return "warning";
            case WidgetVisualState::Loading: return "loading";
            default: return nullptr;
            }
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

    ThemeManager::ThemeManager() : m_stylingEngine(std::make_unique<WidgetStylingEngine>()),
        m_win32Adapter(std::make_unique<Win32WidgetStylingAdapter>(*m_stylingEngine))
    {
        // Keep the legacy dialog procedures linked for binary/source compatibility
        // while EditPalette and EditWidgetInspector delegate to ThemeDesigner.
        (void)AddWidgetToInspector;
        (void)EnumerateWidgetTopLevels;
        (void)ThemeDialogProcedure;
    }

    ThemeManager& ThemeManager::Instance() noexcept
    {
        static ThemeManager instance;
        return instance;
    }

    ThemeManager::~ThemeManager() = default;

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
        if (m_stylingEngine) m_stylingEngine->Clear();
        m_widgetIdentityOverrides.clear();
        RebuildResources();
    }

    bool ThemeManager::ExportTokens(ThemeTokenRegistry& destination) const noexcept
    {
        return destination.Import(m_palette, m_metrics);
    }

    bool ThemeManager::LoadSnapshot(const std::filesystem::path& path, ThemeTokenRegistry& tokens,
        std::unordered_map<WidgetKey, ThemeWidgetStyle>& widgetStyles,
        std::unordered_map<WidgetKey, WidgetStylingEngine::Entry>& widgetStates,
        std::unordered_map<WidgetKey, WidgetKey>* widgetIdentityOverrides) const noexcept
    {
        try
        {
            // Reject arbitrary/empty files before the permissive legacy parser
            // applies its default values. Recognize the same persisted setting
            // families written by ThemeManager::Save.
            std::ifstream probe(path);
            if (!probe) return false;
            bool recognizedSetting = false;
            ThemePalette probePalette{};
            ThemeMetrics probeMetrics{};
            std::string line;
            while (std::getline(probe, line))
            {
                const auto separator = line.find('=');
                if (separator == std::string::npos) continue;
                const std::string_view key(line.data(), separator);
                if (PaletteColor(probePalette, key) || MetricValue(probeMetrics, key) ||
                    key.starts_with("widget.") ||
                    key.starts_with("widget_state.k") || key.starts_with("widget_identity.k"))
                {
                    recognizedSetting = true;
                    break;
                }
            }
            if (!recognizedSetting) return false;

            // Reuse the production .gtheme parser against an isolated manager.
            // The active manager, HWND adapters and current preview are untouched.
            ThemeManager candidate;
            if (!candidate.Load(path) || !candidate.ExportTokens(tokens) || !tokens.Validate())
                return false;
            auto styles = candidate.WidgetStyles();
            auto states = candidate.WidgetStateEntries();
            widgetStyles = std::move(styles);
            widgetStates = std::move(states);
            if (widgetIdentityOverrides)
                *widgetIdentityOverrides = candidate.m_widgetIdentityOverrides;
            return true;
        }
        catch (...) { return false; }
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
        if (!m_stylingEngine || !m_stylingEngine->SetStateStyle(key, state, patch)) return false;
        if (m_win32Adapter) m_win32Adapter->InvalidateWidget(key);
        return true;
    }

    const WidgetStylePatch* ThemeManager::FindWidgetStateStyle(const std::string& key, WidgetVisualState state) const noexcept
    {
        return m_stylingEngine ? m_stylingEngine->FindStateStyle(key, state) : nullptr;
    }

    bool ThemeManager::SetWidgetState(const WidgetKey& key, WidgetVisualState state) noexcept
    {
        if (!m_stylingEngine || !m_stylingEngine->SetState(key, state)) return false;
        if (m_win32Adapter) m_win32Adapter->InvalidateWidget(key);
        return true;
    }

    bool ThemeManager::RemoveWidgetStateStyle(const std::string& key, WidgetVisualState state) noexcept
    {
        if (!m_stylingEngine || !m_stylingEngine->RemoveStateStyle(key, state)) return false;
        if (m_win32Adapter) m_win32Adapter->InvalidateWidget(key);
        return true;
    }

    bool ThemeManager::SetWidgetStyle(const WidgetKey& controlId, const ThemeWidgetStyle& style) noexcept
    {
        if (controlId.empty() || style.borderThickness < -1 || style.borderThickness > 8 ||
            style.cornerRadius < -1 || style.cornerRadius > 32 || style.fontPoints < -1 || style.fontPoints > 72 ||
            style.fontWeight < -1 || style.fontWeight > 1000 || style.width < -1 || style.width > 8192 ||
            style.height < -1 || style.height > 8192 || style.fontFace.find_first_of(L"\r\n=") != std::wstring::npos)
            return false;
        if (!m_stylingEngine || !m_stylingEngine->SetBaseStyle(controlId, style)) return false;
        RebuildResources();
        if (m_win32Adapter) m_win32Adapter->InvalidateWidget(controlId);
        return true;
    }

    bool ThemeManager::RemoveWidgetStyle(const WidgetKey& controlId) noexcept
    {
        const bool removed = m_stylingEngine && m_stylingEngine->RemoveWidget(controlId);
        if (removed) {
            RebuildResources();
            if (m_win32Adapter) m_win32Adapter->InvalidateWidget(controlId);
        }
        return removed;
    }

    const ThemeWidgetStyle* ThemeManager::FindWidgetStyle(const WidgetKey& controlId) const noexcept
    {
        return m_stylingEngine ? m_stylingEngine->FindBaseStyle(controlId) : nullptr;
    }

    ResolvedWidgetStyle ThemeManager::ResolveWidgetStyle(const WidgetKey& key,
        const ThemeWidgetStyle& base, WidgetVisualState state) const noexcept
    {
        return m_stylingEngine ? m_stylingEngine->ResolveForState(key, base, state) :
            ResolvedWidgetStyle{base.background, base.foreground, base.border, base.hover,
                base.pressed, base.borderThickness, base.cornerRadius};
    }

    const std::unordered_map<ThemeManager::WidgetKey, ThemeWidgetStyle>& ThemeManager::WidgetStyles() const noexcept
    {
        static const std::unordered_map<WidgetKey, ThemeWidgetStyle> empty;
        return m_stylingEngine ? m_stylingEngine->BaseStyles() : empty;
    }

    const std::unordered_map<ThemeManager::WidgetKey, WidgetStylingEngine::Entry>& ThemeManager::WidgetStateEntries() const noexcept
    {
        static const std::unordered_map<WidgetKey, WidgetStylingEngine::Entry> empty;
        return m_stylingEngine ? m_stylingEngine->StateEntries() : empty;
    }

    void ThemeManager::ClearWidgetStyles() noexcept
    {
        if (m_stylingEngine) m_stylingEngine->Clear();
        RebuildResources();
    }

    bool ThemeManager::Load(const std::filesystem::path& path) noexcept
    {
        if (path.empty()) { RebuildResources(); return false; }
        std::ifstream input(path);
        if (!input) { RebuildResources(); return false; }
        ThemePalette palette{};
        ThemeMetrics metrics{};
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
                else if (key.starts_with("widget_state.k"))
                {
                    std::string id; std::string_view field;
                    WidgetVisualState state{};
                    if (ParseWidgetStateSetting(key, id, state, field))
                    {
                        WidgetStylePatch patch{};
                        if (const auto* existing = m_stylingEngine->FindStateStyle(id, state)) patch = *existing;
                        if (field == "background") patch.background = static_cast<COLORREF>(std::stoul(std::string(value), nullptr, 16));
                        else if (field == "foreground") patch.foreground = static_cast<COLORREF>(std::stoul(std::string(value), nullptr, 16));
                        else if (field == "border") patch.border = static_cast<COLORREF>(std::stoul(std::string(value), nullptr, 16));
                        else if (field == "border_thickness") patch.borderThickness = std::stoi(std::string(value));
                        else if (field == "corner_radius") patch.cornerRadius = std::stoi(std::string(value));
                        else continue;
                        if (!m_stylingEngine->SetStateStyle(id, state, patch)) return false;
                    }
                }
                else
                {
                    std::string id; std::string_view field;
                    if (ParseWidgetKey(key, id, field))
                    {
                        auto& style = m_stylingEngine->EditBaseStyle(id);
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
        for (const auto& [id, style] : m_stylingEngine->BaseStyles())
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
            output << "theme_version=4\n";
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
            for (const auto& [id, style] : m_stylingEngine->BaseStyles())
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
            for (const auto& [id, entry] : m_stylingEngine->StateEntries())
            {
                for (std::size_t index = 0; index < entry.styles.size(); ++index)
                {
                    const auto state = static_cast<WidgetVisualState>(index);
                    const char* stateName = WidgetStateName(state);
                    if (!stateName) continue;
                    const auto& patch = entry.styles[index];
                    if (patch.IsEmpty()) continue;
                    const auto prefix = "widget_state.k" + EncodeWidgetKey(id) + "." + stateName + ".";
                    const auto patchColor = [&](const char* field, COLORREF value)
                    { if (value != CLR_INVALID) output << prefix << field << '=' << std::hex << static_cast<unsigned long>(value) << std::dec << '\n'; };
                    const auto patchMetric = [&](const char* field, int value)
                    { if (value >= 0) output << prefix << field << '=' << value << '\n'; };
                    patchColor("background", patch.background);
                    patchColor("foreground", patch.foreground);
                    patchColor("border", patch.border);
                    patchMetric("border_thickness", patch.borderThickness);
                    patchMetric("corner_radius", patch.cornerRadius);
                }
            }
            output.close();
            if (!output) { DeleteFileW(temporary.c_str()); return false; }
            return MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        }
        catch (...) { return false; }
    }

    bool ThemeManager::EditWidgetInspector(HWND owner, const std::filesystem::path& path) noexcept
    { return ThemeDesigner::Show(owner, path); }

    bool ThemeManager::EditPalette(HWND owner, const std::filesystem::path& path) noexcept
    { return ThemeDesigner::Show(owner, path); }

    void ThemeManager::RebuildResources() noexcept
    {
        if (m_win32Adapter) m_win32Adapter->RebuildResources(m_palette, m_metrics);
    }

    void ThemeManager::ApplyToWindow(HWND root) noexcept
    {
        if (m_win32Adapter) m_win32Adapter->ApplyToWindow(root, BuildWidgetKey);
    }

    HBRUSH ThemeManager::HandleColorMessage(UINT message, WPARAM wParam, LPARAM lParam) noexcept
    {
        return m_win32Adapter ? m_win32Adapter->HandleColorMessage(message, wParam, lParam, BuildWidgetKey) : nullptr;
    }

    HBRUSH ThemeManager::MenuBrush() const noexcept
    {
        return m_win32Adapter ? m_win32Adapter->MenuBrush() : nullptr;
    }

    HBRUSH ThemeManager::WindowBrush() const noexcept
    {
        return m_win32Adapter ? m_win32Adapter->WindowBrush() : nullptr;
    }

    bool ThemeManager::DrawButton(const DRAWITEMSTRUCT* item) noexcept
    {
        return m_win32Adapter && m_win32Adapter->DrawItem(item, BuildWidgetKey);
    }

    LRESULT ThemeManager::HandleCustomDraw(const NMHDR* notification) noexcept
    {
        return m_win32Adapter ? m_win32Adapter->HandleCustomDraw(notification, BuildWidgetKey) : 0;
    }

}
