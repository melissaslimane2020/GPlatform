#include "GPlatform/Editor/ThemeDesigner.hpp"
#include "GPlatform/Editor/Theme.hpp"
#include "GPlatform/Editor/ThemeDesignerModel.hpp"
#include "GPlatform/Editor/ThemeTokens.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cwchar>
#include <commdlg.h>
#include <sstream>
#include <limits>
#include <iterator>
#include <string>
#include <vector>

namespace GPlatform::Editor
{
    namespace
    {
        constexpr wchar_t DesignerClass[] = L"GPlatform.ThemeDesigner.Workspace";
        constexpr wchar_t PreviewClass[] = L"GPlatform.ThemeDesigner.Preview";
        constexpr int CategoryListId = 100;
        constexpr int TokenListId = 101;
        constexpr int WidgetListId = 102;
        constexpr int TokenValueId = 103;
        constexpr int ApplyTokenId = 104;
        constexpr int ResetTokenId = 105;
        constexpr int TokenSourceId = 106;
        constexpr int TokenColorPickerId = 107;
        constexpr int WidgetBackgroundId = 110;
        constexpr int WidgetForegroundId = 111;
        constexpr int WidgetBorderId = 112;
        constexpr int WidgetRadiusId = 113;
        constexpr int WidgetFontSizeId = 114;
        constexpr int WidgetWidthId = 115;
        constexpr int WidgetHeightId = 116;
        constexpr int ApplyWidgetId = 117;
        constexpr int PreviewStateId = 118;
        constexpr int UndoId = 120;
        constexpr int RedoId = 121;
        constexpr int SaveId = 122;
        constexpr int CancelId = 123;
        constexpr int ResetWidgetId = 124;
        constexpr int StatusId = 125;
        constexpr int PreviewId = 126;
        constexpr int ApplyStatePatchId = 127;
        constexpr int WidgetBorderThicknessId = 128;
        constexpr int CompareId = 130;
        constexpr int ApplyPresetId = 131;
        constexpr int SavePresetId = 132;
        constexpr int ExportId = 133;
        constexpr int ValidatePresetId = 134;
        constexpr int RenamePresetId = 135;
        constexpr int DeletePresetId = 136;
        constexpr int RefreshPresetsId = 137;
        constexpr int WidgetHoverId = 138;
        constexpr int WidgetPressedId = 139;
        constexpr int WidgetFontWeightId = 140;
        constexpr int WidgetFontFaceId = 141;
        constexpr int WidgetEnabledId = 142;
        constexpr int WidgetVisibleId = 143;

        constexpr std::array<const wchar_t*, 8> CategoryNames{
            L"Colors", L"Typography", L"Spacing", L"Components",
            L"States", L"Windows", L"Timeline", L"Presets"
        };
        constexpr std::array<const wchar_t*, 12> StateNames{
            L"Normal", L"Hover", L"Pressed", L"Focus", L"Selected", L"Disabled",
            L"Checked", L"Expanded", L"Collapsed", L"Error", L"Warning", L"Loading"
        };

        std::string g_selectedWidgetAfterRecreate;

        struct DesignerState
        {
            ThemeDesignerModel model;
            std::filesystem::path path;
            HWND owner = nullptr;
            HWND categories = nullptr;
            HWND tokens = nullptr;
            HWND widgets = nullptr;
            HWND tokenValue = nullptr;
            HWND tokenSource = nullptr;
            HWND widgetBackground = nullptr;
            HWND widgetForeground = nullptr;
            HWND widgetBorder = nullptr;
            HWND widgetRadius = nullptr;
            HWND widgetFontSize = nullptr;
            HWND widgetWidth = nullptr;
            HWND widgetHeight = nullptr;
            HWND widgetBorderThickness = nullptr;
            HWND widgetHover = nullptr;
            HWND widgetPressed = nullptr;
            HWND widgetFontWeight = nullptr;
            HWND widgetFontFace = nullptr;
            HWND widgetEnabled = nullptr;
            HWND widgetVisible = nullptr;
            HWND previewState = nullptr;
            HWND preview = nullptr;
            HWND nativePreview = nullptr;
            std::string previewKey, previewSourceKey;
            HWND status = nullptr;
            std::vector<ThemeDesignerToken> visibleTokens;
            std::vector<std::string> widgetKeys;
            std::vector<HWND> widgetWindows;
            std::vector<std::filesystem::path> presetPaths;
            ThemeDesignerCategory category = ThemeDesignerCategory::Colors;
            UINT dpi = 96;
            bool accepted = false;
            bool closing = false;

            explicit DesignerState(const std::filesystem::path& themePath)
                : model(ThemeManager::Instance()), path(themePath) {}
        };

        std::wstring Widen(const std::string& value)
        {
            if (value.empty()) return {};
            const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                value.data(), static_cast<int>(value.size()), nullptr, 0);
            if (count <= 0) return {};
            std::wstring result(static_cast<std::size_t>(count), L'\0');
            if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                value.data(), static_cast<int>(value.size()), result.data(), count)) return {};
            return result;
        }


        std::wstring ReadText(HWND control)
        {
            const int length = GetWindowTextLengthW(control);
            std::wstring value(static_cast<std::size_t>((std::max)(0, length)) + 1, L'\0');
            const int copied = GetWindowTextW(control, value.data(), length + 1);
            value.resize(static_cast<std::size_t>((std::max)(0, copied)));
            return value;
        }

        void SetText(HWND control, const std::wstring& value)
        {
            if (control) SetWindowTextW(control, value.c_str());
        }

        std::wstring ColorText(COLORREF color)
        {
            wchar_t value[16]{};
            swprintf_s(value, L"#%02X%02X%02X", GetRValue(color), GetGValue(color), GetBValue(color));
            return value;
        }

        bool ParseColor(const std::wstring& input, COLORREF& color)
        {
            std::wstring value = input;
            if (!value.empty() && value.front() == L'#') value.erase(value.begin());
            if (value.size() != 6) return false;
            unsigned long parsed = 0;
            for (wchar_t ch : value)
            {
                parsed <<= 4;
                if (ch >= L'0' && ch <= L'9') parsed |= static_cast<unsigned long>(ch - L'0');
                else if (ch >= L'a' && ch <= L'f') parsed |= static_cast<unsigned long>(ch - L'a' + 10);
                else if (ch >= L'A' && ch <= L'F') parsed |= static_cast<unsigned long>(ch - L'A' + 10);
                else return false;
            }
            color = RGB((parsed >> 16) & 0xff, (parsed >> 8) & 0xff, parsed & 0xff);
            return true;
        }

        bool ParseInteger(const std::wstring& value, int& number)
        {
            if (value.empty()) return false;
            wchar_t* end = nullptr;
            const long parsed = std::wcstol(value.c_str(), &end, 10);
            if (end == value.c_str() || *end != L'\0' ||
                parsed < (std::numeric_limits<int>::min)() ||
                parsed > (std::numeric_limits<int>::max)()) return false;
            number = static_cast<int>(parsed);
            return true;
        }

        HWND AddControl(HWND parent, const wchar_t* cls, const wchar_t* text,
            DWORD style, int x, int y, int width, int height, int id)
        {
            const DWORD tabStop = _wcsicmp(cls, L"STATIC") == 0 ? 0 : WS_TABSTOP;
            return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | tabStop | style,
                x, y, width, height, parent,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                GetModuleHandleW(nullptr), nullptr);
        }

        void SetStatus(DesignerState& state, const wchar_t* message, bool error = false)
        {
            SetText(state.status, message);
            if (state.status)
                SendMessageW(state.status, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(message));
            if (error) MessageBeep(MB_ICONWARNING);
        }

        UINT QueryWindowDpi(HWND window) noexcept
        {
            using GetDpiForWindowFunction = UINT(WINAPI*)(HWND);
            const auto user32 = GetModuleHandleW(L"user32.dll");
            const auto query = user32 ? reinterpret_cast<GetDpiForWindowFunction>(
                GetProcAddress(user32, "GetDpiForWindow")) : nullptr;
            const UINT dpi = query && IsWindow(window) ? query(window) : 96u;
            return dpi == 0 ? 96u : dpi;
        }

        std::filesystem::path PresetDirectory(const std::filesystem::path& themePath);

        void PopulateTokens(DesignerState& state)
        {
            SendMessageW(state.tokens, LB_RESETCONTENT, 0, 0);
            if (state.category == ThemeDesignerCategory::Presets)
            {
                state.presetPaths = state.model.ListPresets(PresetDirectory(state.path));
                for (const auto& preset : state.presetPaths)
                {
                    const auto label = preset.filename().wstring();
                    SendMessageW(state.tokens, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
                }
                SetText(state.tokenValue, L"");
                SetText(state.tokenSource, L"Preset files are validated before applying.");
                SetStatus(state, state.presetPaths.empty() ? L"No .gtheme presets found. Use Save Preset to create one." : L"Preset directory loaded; select a file to validate, rename, delete or apply.");
                return;
            }
            state.presetPaths.clear();
            state.visibleTokens = state.model.Tokens(state.category);
            for (const auto& token : state.visibleTokens)
            {
                const auto label = Widen(token.key);
                SendMessageW(state.tokens, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
            }
            if (state.visibleTokens.empty())
            {
                SetText(state.tokenValue, L"");
                SetText(state.tokenSource, L"Source: no registered token");
                SetStatus(state, L"No registered tokens exist in this category. Unsupported categories are not fabricated.");
                return;
            }
            SendMessageW(state.tokens, LB_SETCURSEL, 0, 0);
            SendMessageW(state.tokens, LB_SETCURSEL, 0, 0);
            const auto& token = state.visibleTokens.front();
            state.model.SelectToken(token.key);
            if (std::holds_alternative<COLORREF>(token.value))
                SetText(state.tokenValue, ColorText(std::get<COLORREF>(token.value)));
            else
                SetText(state.tokenValue, std::to_wstring(std::get<int>(token.value)));
            const wchar_t* source = token.source == ThemeDesignerValueSource::Default ? L"Source: Default" :
                token.source == ThemeDesignerValueSource::Inherited ? L"Source: Inherited" : L"Source: Custom";
            SetText(state.tokenSource, source);
            SetStatus(state, L"Token values are read from the live ThemeTokenRegistry.");
            if (state.owner && IsWindow(state.owner))
                PostMessageW(state.owner, ThemeDesignerThemeChangedMessage, 0, 0);

        }

        bool IsNativePreviewClass(const wchar_t* name) noexcept
        {
            constexpr const wchar_t* supported[] = { L"Button", L"Static", L"Edit", L"ListBox", L"ComboBox",
                L"SysListView32", L"SysTreeView32", L"SysTabControl32", L"msctls_trackbar32",
                L"msctls_progress32", L"ScrollBar" };
            for (const auto* candidate : supported) if (_wcsicmp(name, candidate) == 0) return true;
            return false;
        }

        DWORD PreviewControlStyle(HWND source) noexcept
        {
            constexpr DWORD windowFlags = WS_POPUP | WS_CHILD | WS_VISIBLE | WS_DISABLED | WS_TABSTOP | WS_GROUP |
                WS_BORDER | WS_DLGFRAME | WS_THICKFRAME | WS_MINIMIZE | WS_MAXIMIZE | WS_SYSMENU |
                WS_CAPTION | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
            return (static_cast<DWORD>(GetWindowLongPtrW(source, GWL_STYLE)) & ~windowFlags) |
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER;
        }

        void SyncNativePreview(DesignerState& state)
        {
            if (!state.preview || !IsWindow(state.preview)) return;
            const auto& key = state.model.SelectedWidget();
            const auto found = std::find(state.widgetKeys.begin(), state.widgetKeys.end(), key);
            if (key.empty() || found == state.widgetKeys.end()) {
                if (state.nativePreview && IsWindow(state.nativePreview)) DestroyWindow(state.nativePreview);
                state.nativePreview = nullptr;
                if (!state.previewKey.empty()) (void)ThemeManager::Instance().RemoveWidgetStyle(state.previewKey);
                state.previewKey.clear(); state.previewSourceKey.clear();
                SetStatus(state, L"Select a live Widget to create a native Win32 preview.");
                return;
            }
            const auto index = static_cast<std::size_t>(std::distance(state.widgetKeys.begin(), found));
            HWND source = index < state.widgetWindows.size() ? state.widgetWindows[index] : nullptr;
            if (!IsWindow(source)) {
                if (state.nativePreview && IsWindow(state.nativePreview)) DestroyWindow(state.nativePreview);
                state.nativePreview = nullptr;
                if (!state.previewKey.empty()) (void)ThemeManager::Instance().RemoveWidgetStyle(state.previewKey);
                state.previewKey.clear(); state.previewSourceKey.clear();
                SetStatus(state, L"The selected HWND no longer exists; refresh the Widget list.", true);
                return;
            }
            wchar_t className[128]{}, caption[256]{}, currentClass[128]{};
            if (GetClassNameW(source, className, 128) <= 0 || !IsNativePreviewClass(className)) {
                if (state.nativePreview && IsWindow(state.nativePreview)) DestroyWindow(state.nativePreview);
                state.nativePreview = nullptr;
                if (!state.previewKey.empty()) (void)ThemeManager::Instance().RemoveWidgetStyle(state.previewKey);
                state.previewKey.clear(); state.previewSourceKey.clear();
                SetStatus(state, L"Selected HWND class is not supported by the native styling preview.", true);
                return;
            }
            GetWindowTextW(source, caption, 256);
            auto& manager = ThemeManager::Instance();
            const bool recreate = !state.nativePreview || !IsWindow(state.nativePreview) ||
                state.previewSourceKey != key ||
                GetClassNameW(state.nativePreview, currentClass, 128) <= 0 || _wcsicmp(currentClass, className) != 0;
            if (recreate) {
                if (state.nativePreview && IsWindow(state.nativePreview)) DestroyWindow(state.nativePreview);
                state.nativePreview = nullptr;
                if (!state.previewKey.empty()) (void)manager.RemoveWidgetStyle(state.previewKey);
                state.previewKey.clear(); state.previewSourceKey.clear();
                INITCOMMONCONTROLSEX controls{ sizeof(controls), ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES |
                    ICC_TAB_CLASSES | ICC_BAR_CLASSES };
                (void)InitCommonControlsEx(&controls);
                const DWORD exStyle = static_cast<DWORD>(GetWindowLongPtrW(source, GWL_EXSTYLE)) &
                    (WS_EX_CLIENTEDGE | WS_EX_STATICEDGE);
                state.nativePreview = CreateWindowExW(exStyle, className, caption[0] ? caption : L"Native preview",
                    PreviewControlStyle(source), 18, 42, 430, 54, state.preview,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(0x6F01)), GetModuleHandleW(nullptr), nullptr);
                if (!state.nativePreview) { SetStatus(state, L"Win32 could not instantiate the selected native class.", true); return; }
                if (!manager.SetWidgetLogicalIdentity(state.nativePreview, "ThemeDesignerNativePreview")) {
                    DestroyWindow(state.nativePreview); state.nativePreview = nullptr;
                    SetStatus(state, L"Could not assign an isolated logical identity to the preview HWND.", true); return;
                }
                state.previewKey = ThemeManager::BuildWidgetKey(state.nativePreview);
                state.previewSourceKey = key;
                if (state.previewKey.empty()) {
                    DestroyWindow(state.nativePreview); state.nativePreview = nullptr;
                    SetStatus(state, L"Could not resolve the preview's stable logical key.", true); return;
                }
                if (_wcsicmp(className, L"ListBox") == 0) {
                    SendMessageW(state.nativePreview, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Preview item"));
                    SendMessageW(state.nativePreview, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Second item"));
                } else if (_wcsicmp(className, L"ComboBox") == 0) {
                    SendMessageW(state.nativePreview, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Preview item"));
                    SendMessageW(state.nativePreview, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Second item"));
                    SendMessageW(state.nativePreview, CB_SETCURSEL, 0, 0);
                } else if (_wcsicmp(className, L"SysTabControl32") == 0) {
                    TCITEMW tab{}; tab.mask = TCIF_TEXT; tab.pszText = const_cast<wchar_t*>(L"Preview");
                    TabCtrl_InsertItem(state.nativePreview, 0, &tab);
                } else if (_wcsicmp(className, L"msctls_trackbar32") == 0) {
                    SendMessageW(state.nativePreview, TBM_SETRANGE, TRUE, MAKELONG(0, 100));
                    SendMessageW(state.nativePreview, TBM_SETPOS, TRUE, 55);
                } else if (_wcsicmp(className, L"msctls_progress32") == 0) {
                    SendMessageW(state.nativePreview, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
                    SendMessageW(state.nativePreview, PBM_SETPOS, 65, 0);
                }
            }
            (void)manager.RemoveWidgetStyle(state.previewKey);
            if (const auto* style = manager.FindWidgetStyle(key)) (void)manager.SetWidgetStyle(state.previewKey, *style);
            const auto entries = manager.WidgetStateEntries().find(key);
            if (entries != manager.WidgetStateEntries().end()) {
                // Copy before inserting another key: SetWidgetStateStyle may rehash the engine map.
                const auto sourceStates = entries->second;
                for (std::size_t i = 0; i < static_cast<std::size_t>(WidgetVisualState::Count); ++i)
                    (void)manager.SetWidgetStateStyle(state.previewKey, static_cast<WidgetVisualState>(i), sourceStates.styles[i]);
                (void)manager.SetWidgetState(state.previewKey, sourceStates.active);
            }
            const int selectedState = static_cast<int>(SendMessageW(state.previewState, CB_GETCURSEL, 0, 0));
            if (selectedState >= 0 && selectedState < static_cast<int>(WidgetVisualState::Count))
                (void)manager.SetWidgetState(state.previewKey, static_cast<WidgetVisualState>(selectedState));
            manager.ApplyToWindow(state.preview);
            InvalidateRect(state.nativePreview, nullptr, TRUE);
            SetStatus(state, L"Native control preview uses ThemeManager and Win32WidgetStylingAdapter.");
        }

        void PopulateWidgetFields(DesignerState& state)
        {
            const auto* selected = state.model.SelectedWidgetStyle();
            const ThemeWidgetStyle style = selected ? *selected : ThemeWidgetStyle{};
            SetText(state.widgetBackground, style.background == CLR_INVALID ? L"(inherited)" : ColorText(style.background));
            SetText(state.widgetForeground, style.foreground == CLR_INVALID ? L"(inherited)" : ColorText(style.foreground));
            SetText(state.widgetBorder, style.border == CLR_INVALID ? L"(inherited)" : ColorText(style.border));
            SetText(state.widgetRadius, style.cornerRadius < 0 ? L"-1" : std::to_wstring(style.cornerRadius));
            SetText(state.widgetFontSize, style.fontPoints < 0 ? L"-1" : std::to_wstring(style.fontPoints));
            SetText(state.widgetWidth, style.width < 0 ? L"-1" : std::to_wstring(style.width));
            SetText(state.widgetHeight, style.height < 0 ? L"-1" : std::to_wstring(style.height));
            SetText(state.widgetBorderThickness, style.borderThickness < 0 ? L"-1" : std::to_wstring(style.borderThickness));
            SetText(state.widgetHover, style.hover == CLR_INVALID ? L"(inherited)" : ColorText(style.hover));
            SetText(state.widgetPressed, style.pressed == CLR_INVALID ? L"(inherited)" : ColorText(style.pressed));
            SetText(state.widgetFontWeight, style.fontWeight < 0 ? L"-1" : std::to_wstring(style.fontWeight));
            SetText(state.widgetFontFace, style.fontFace);
            SendMessageW(state.widgetEnabled, BM_SETCHECK, style.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
            SendMessageW(state.widgetVisible, BM_SETCHECK, style.visible ? BST_CHECKED : BST_UNCHECKED, 0);
            SyncNativePreview(state);
            if (state.preview) InvalidateRect(state.preview, nullptr, TRUE);
            if (state.owner && IsWindow(state.owner)) PostMessageW(state.owner, ThemeDesignerThemeChangedMessage, 0, 0);
            SetWindowTextW(state.owner, state.model.HasUnsavedChanges()
                ? L"GPlatform — Theme Designer *" : L"GPlatform — Theme Designer");
        }

        struct WidgetEnumeration
        {
            DesignerState* state = nullptr;
            HWND excluded = nullptr;
        };

        BOOL CALLBACK AddWidget(HWND child, LPARAM parameter)
        {
            auto* enumeration = reinterpret_cast<WidgetEnumeration*>(parameter);
            if (!enumeration || !enumeration->state || !IsWindow(child)) return TRUE;
            const auto key = ThemeManager::BuildWidgetKey(child);
            if (key.empty()) return TRUE;
            auto& state = *enumeration->state;
            if (std::find(state.widgetKeys.begin(), state.widgetKeys.end(), key) != state.widgetKeys.end())
                return TRUE;
            wchar_t className[128]{}, caption[192]{};
            GetClassNameW(child, className, static_cast<int>(std::size(className)));
            GetWindowTextW(child, caption, static_cast<int>(std::size(caption)));
            std::wstring label = className;
            if (caption[0]) label += L" — " + std::wstring(caption);
            label += L"  [";
            label += Widen(key);
            label += L"]";
            const LRESULT index = SendMessageW(state.widgets, LB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(label.c_str()));
            if (index != LB_ERR && index != LB_ERRSPACE) { state.widgetKeys.push_back(key); state.widgetWindows.push_back(child); }
            return TRUE;
        }

        BOOL CALLBACK EnumerateTopLevel(HWND top, LPARAM parameter)
        {
            auto* enumeration = reinterpret_cast<WidgetEnumeration*>(parameter);
            if (!enumeration || top == enumeration->excluded || !IsWindow(top)) return TRUE;
            (void)ThemeManager::Instance().RegisterWidgetTreeLogicalIdentities(top);
            EnumChildWindows(top, AddWidget, parameter);
            return TRUE;
        }

        void RefreshWidgets(DesignerState& state)
        {
            SendMessageW(state.widgets, LB_RESETCONTENT, 0, 0);
            state.widgetKeys.clear(); state.widgetWindows.clear();
            WidgetEnumeration enumeration{ &state, state.owner };
            EnumThreadWindows(GetCurrentThreadId(), EnumerateTopLevel, reinterpret_cast<LPARAM>(&enumeration));
            if (!g_selectedWidgetAfterRecreate.empty())
            {
                const auto found = std::find(state.widgetKeys.begin(), state.widgetKeys.end(),
                    g_selectedWidgetAfterRecreate);
                if (found != state.widgetKeys.end())
                {
                    const auto index = static_cast<int>(std::distance(state.widgetKeys.begin(), found));
                    SendMessageW(state.widgets, LB_SETCURSEL, index, 0);
                    (void)state.model.SelectWidget(*found);
                }
                else g_selectedWidgetAfterRecreate.clear();
            }
            if (SendMessageW(state.widgets, LB_GETCURSEL, 0, 0) == LB_ERR && !state.widgetKeys.empty())
            {
                SendMessageW(state.widgets, LB_SETCURSEL, 0, 0);
                (void)state.model.SelectWidget(state.widgetKeys.front());
            }
            PopulateWidgetFields(state);
        }

        void DrawPreview(HWND window, DesignerState& state, HDC dc)
        {
            RECT client{};
            GetClientRect(window, &client);
            HBRUSH background = CreateSolidBrush(ThemeManager::Instance().Palette().panelBackground);
            FillRect(dc, &client, background);
            DeleteObject(background);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, ThemeManager::Instance().Palette().textSecondary);
            const wchar_t* label = state.nativePreview && IsWindow(state.nativePreview)
                ? L"Native Win32 control — styled by the production adapter"
                : L"Native preview unavailable for this Widget class";
            TextOutW(dc, 18, 12, label, static_cast<int>(wcslen(label)));
        }

        LRESULT CALLBACK PreviewProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
        {
            auto* state = reinterpret_cast<DesignerState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
            if (message == WM_NCCREATE)
            {
                const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
                SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
                return TRUE;
            }
            if (message == WM_SIZE && state && state->nativePreview && IsWindow(state->nativePreview)) {
                const int width = LOWORD(lParam), height = HIWORD(lParam);
                SetWindowPos(state->nativePreview, nullptr, 18, 42, (std::max)(120, width - 36),
                    (std::max)(30, height - 54), SWP_NOZORDER | SWP_NOACTIVATE);
                return 0;
            }
            if (message == WM_CTLCOLORMSGBOX || message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX ||
                message == WM_CTLCOLORBTN || message == WM_CTLCOLORDLG || message == WM_CTLCOLORSCROLLBAR ||
                message == WM_CTLCOLORSTATIC)
                return reinterpret_cast<LRESULT>(ThemeManager::Instance().HandleColorMessage(message, wParam, lParam));
            if (message == WM_DRAWITEM && ThemeManager::Instance().DrawButton(reinterpret_cast<const DRAWITEMSTRUCT*>(lParam))) return TRUE;
            if (message == WM_NOTIFY)
                if (const auto* notification = reinterpret_cast<const NMHDR*>(lParam); notification && notification->code == NM_CUSTOMDRAW)
                    return ThemeManager::Instance().HandleCustomDraw(notification);
            if (message == WM_NCDESTROY && state && !state->previewKey.empty())
            {
                ThemeManager::Instance().ClearWidgetLogicalIdentity(state->nativePreview);
                if (!state->previewKey.empty()) (void)ThemeManager::Instance().RemoveWidgetStyle(state->previewKey);
                state->nativePreview = nullptr;
                state->previewKey.clear();
                state->previewSourceKey.clear();
            }
            if (message == WM_PAINT) {
                PAINTSTRUCT paint{}; HDC dc = BeginPaint(window, &paint);
                if (state) DrawPreview(window, *state, dc);
                EndPaint(window, &paint); return 0;
            }
            if (message == WM_NCDESTROY && state && state->nativePreview && IsWindow(state->nativePreview))
            {
                ThemeManager::Instance().ClearWidgetLogicalIdentity(state->nativePreview);
                if (!state->previewKey.empty()) (void)ThemeManager::Instance().RemoveWidgetStyle(state->previewKey);
                state->nativePreview = nullptr;
                state->previewKey.clear();
                state->previewSourceKey.clear();
            }
            return DefWindowProcW(window, message, wParam, lParam);
        }

        std::filesystem::path PresetDirectory(const std::filesystem::path& themePath)
        {
            const auto directory = themePath.parent_path() / L"ThemePresets";
            std::error_code error;
            std::filesystem::create_directories(directory, error);
            return error ? std::filesystem::path{} : directory;
        }

        std::filesystem::path ChooseThemeFile(HWND owner, bool save,
            const std::filesystem::path& initialDirectory = {})
        {
            wchar_t path[MAX_PATH]{};
            constexpr wchar_t filter[] = L"GPlatform Theme (*.gtheme;*.cfg)\\0*.gtheme;*.cfg\\0All Files (*.*)\\0*.*\\0\\0";
            OPENFILENAMEW dialog{};
            dialog.lStructSize = sizeof(dialog);
            dialog.hwndOwner = owner;
            dialog.lpstrFilter = filter;
            dialog.lpstrFile = path;
            const auto initialDirectoryText = initialDirectory.wstring();
            if (!initialDirectoryText.empty()) dialog.lpstrInitialDir = initialDirectoryText.c_str();
            dialog.nMaxFile = static_cast<DWORD>(std::size(path));
            dialog.lpstrDefExt = L"gtheme";
            dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR |
                (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
            const BOOL accepted = save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
            return accepted ? std::filesystem::path(path) : std::filesystem::path{};
        }

        const wchar_t* CategoryLabel(ThemeDesignerCategory category)
        {
            const auto index = static_cast<std::size_t>(category);
            return index < CategoryNames.size() ? CategoryNames[index] : L"Unknown";
        }

        void UpdateActionState(DesignerState& state)
        {
            EnableWindow(GetDlgItem(state.owner, UndoId), state.model.CanUndo());
            EnableWindow(GetDlgItem(state.owner, RedoId), state.model.CanRedo());
            if (state.preview) InvalidateRect(state.preview, nullptr, TRUE);
            std::wstring title = L"GPlatform — Theme Designer";
            if (!state.model.IsValid()) title += L" [Invalid]";
            if (state.model.HasUnsavedChanges()) title += L" *";
            SetWindowTextW(state.owner, title.c_str());
        }

        LRESULT CALLBACK DesignerProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
        {
            auto* state = reinterpret_cast<DesignerState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
            if (message == WM_NCCREATE)
            {
                const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
                state = static_cast<DesignerState*>(create->lpCreateParams);
                state->owner = window;
                SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
            }
            switch (message)
            {
            case WM_CREATE:
            {
                const auto instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE));
                if (!ThemeManager::Instance().SetRootIdentity(window, "GPlatformThemeDesignerPreviewRoot")) return -1;
                state->categories = AddControl(window, L"LISTBOX", L"", LBS_NOTIFY | WS_VSCROLL, 12, 34, 150, 235, CategoryListId);
                state->tokens = AddControl(window, L"LISTBOX", L"", LBS_NOTIFY | WS_VSCROLL, 174, 34, 330, 235, TokenListId);
                state->widgets = AddControl(window, L"LISTBOX", L"", LBS_NOTIFY | WS_VSCROLL | LBS_NOINTEGRALHEIGHT, 12, 300, 492, 360, WidgetListId);
                AddControl(window, L"BUTTON", L"Compare", BS_PUSHBUTTON, 520, 8, 82, 26, CompareId);
                AddControl(window, L"BUTTON", L"Apply Preset", BS_PUSHBUTTON, 610, 8, 100, 26, ApplyPresetId);
                AddControl(window, L"BUTTON", L"Save Preset", BS_PUSHBUTTON, 718, 8, 100, 26, SavePresetId);
                AddControl(window, L"BUTTON", L"Export", BS_PUSHBUTTON, 826, 8, 82, 26, ExportId);
                AddControl(window, L"BUTTON", L"Validate", BS_PUSHBUTTON, 520, 584, 90, 26, ValidatePresetId);
                AddControl(window, L"BUTTON", L"Rename", BS_PUSHBUTTON, 618, 584, 90, 26, RenamePresetId);
                AddControl(window, L"BUTTON", L"Delete", BS_PUSHBUTTON, 716, 584, 90, 26, DeletePresetId);
                AddControl(window, L"BUTTON", L"Refresh", BS_PUSHBUTTON, 814, 584, 90, 26, RefreshPresetsId);
                AddControl(window, L"STATIC", L"Categories", SS_LEFT, 12, 10, 150, 20, -1);
                AddControl(window, L"STATIC", L"Registered tokens", SS_LEFT, 174, 10, 330, 20, -1);
                AddControl(window, L"STATIC", L"Live Widgets (stable logical keys)", SS_LEFT, 12, 276, 492, 20, -1);
                AddControl(window, L"STATIC", L"Token value (#RRGGBB or integer)", SS_LEFT, 520, 34, 260, 20, -1);
                state->tokenValue = AddControl(window, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 520, 58, 260, 26, TokenValueId);
                AddControl(window, L"BUTTON", L"Apply Token", BS_PUSHBUTTON, 790, 56, 120, 30, ApplyTokenId);
                AddControl(window, L"BUTTON", L"Reset Token", BS_PUSHBUTTON, 918, 56, 112, 30, ResetTokenId);
                AddControl(window, L"BUTTON", L"Choose Color...", BS_PUSHBUTTON, 520, 84, 112, 26, TokenColorPickerId);
                state->tokenSource = AddControl(window, L"STATIC", L"Source: Default", SS_LEFT, 642, 88, 300, 20, TokenSourceId);
                AddControl(window, L"STATIC", L"Widget properties — every ThemeWidgetStyle field", SS_LEFT, 520, 112, 520, 22, -1);
                AddControl(window, L"STATIC", L"Background", SS_LEFT, 520, 148, 110, 20, -1);
                state->widgetBackground = AddControl(window, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 635, 145, 140, 24, WidgetBackgroundId);
                AddControl(window, L"STATIC", L"Foreground", SS_LEFT, 790, 148, 100, 20, -1);
                state->widgetForeground = AddControl(window, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 890, 145, 140, 24, WidgetForegroundId);
                AddControl(window, L"STATIC", L"Border", SS_LEFT, 520, 184, 110, 20, -1);
                state->widgetBorder = AddControl(window, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 635, 181, 140, 24, WidgetBorderId);
                AddControl(window, L"STATIC", L"Corner radius", SS_LEFT, 790, 184, 100, 20, -1);
                state->widgetRadius = AddControl(window, L"EDIT", L"-1", WS_BORDER | ES_AUTOHSCROLL, 890, 181, 140, 24, WidgetRadiusId);
                AddControl(window, L"STATIC", L"Font pt", SS_LEFT, 520, 220, 110, 20, -1);
                state->widgetFontSize = AddControl(window, L"EDIT", L"-1", WS_BORDER | ES_AUTOHSCROLL, 635, 217, 140, 24, WidgetFontSizeId);
                AddControl(window, L"STATIC", L"Font weight", SS_LEFT, 790, 220, 100, 20, -1);
                state->widgetFontWeight = AddControl(window, L"EDIT", L"-1", WS_BORDER | ES_AUTOHSCROLL, 890, 217, 140, 24, WidgetFontWeightId);
                AddControl(window, L"STATIC", L"Width", SS_LEFT, 520, 256, 110, 20, -1);
                state->widgetWidth = AddControl(window, L"EDIT", L"-1", WS_BORDER | ES_AUTOHSCROLL, 635, 253, 140, 24, WidgetWidthId);
                AddControl(window, L"STATIC", L"Height", SS_LEFT, 790, 256, 100, 20, -1);
                state->widgetHeight = AddControl(window, L"EDIT", L"-1", WS_BORDER | ES_AUTOHSCROLL, 890, 253, 140, 24, WidgetHeightId);
                AddControl(window, L"STATIC", L"Border px", SS_LEFT, 520, 292, 110, 20, -1);
                state->widgetBorderThickness = AddControl(window, L"EDIT", L"-1", WS_BORDER | ES_AUTOHSCROLL, 635, 289, 140, 24, WidgetBorderThicknessId);
                AddControl(window, L"STATIC", L"Font face", SS_LEFT, 790, 292, 100, 20, -1);
                state->widgetFontFace = AddControl(window, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 890, 289, 140, 24, WidgetFontFaceId);
                AddControl(window, L"STATIC", L"Hover", SS_LEFT, 520, 328, 110, 20, -1);
                state->widgetHover = AddControl(window, L"EDIT", L"(inherited)", WS_BORDER | ES_AUTOHSCROLL, 635, 325, 140, 24, WidgetHoverId);
                AddControl(window, L"STATIC", L"Pressed", SS_LEFT, 790, 328, 100, 20, -1);
                state->widgetPressed = AddControl(window, L"EDIT", L"(inherited)", WS_BORDER | ES_AUTOHSCROLL, 890, 325, 140, 24, WidgetPressedId);
                state->widgetEnabled = AddControl(window, L"BUTTON", L"Enabled", BS_AUTOCHECKBOX, 520, 360, 120, 24, WidgetEnabledId);
                state->widgetVisible = AddControl(window, L"BUTTON", L"Visible", BS_AUTOCHECKBOX, 660, 360, 120, 24, WidgetVisibleId);
                AddControl(window, L"BUTTON", L"Reset Widget", BS_PUSHBUTTON, 520, 397, 130, 30, ResetWidgetId);
                AddControl(window, L"BUTTON", L"Apply State Patch", BS_PUSHBUTTON, 660, 397, 120, 30, ApplyStatePatchId);
                AddControl(window, L"BUTTON", L"Apply Widget Style", BS_PUSHBUTTON, 790, 397, 160, 30, ApplyWidgetId);
                AddControl(window, L"STATIC", L"Preview state", SS_LEFT, 520, 444, 110, 20, -1);
                state->previewState = AddControl(window, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 635, 440, 180, 220, PreviewStateId);
                state->preview = CreateWindowExW(WS_EX_CLIENTEDGE, PreviewClass, L"",
                    WS_CHILD | WS_VISIBLE, 520, 480, 510, 100, window,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(PreviewId)), instance, state);
                state->status = AddControl(window, L"STATIC", L"Ready", SS_LEFT, 12, 674, 1020, 22, StatusId);
                AddControl(window, L"BUTTON", L"Undo", BS_PUSHBUTTON, 520, 620, 90, 30, UndoId);
                AddControl(window, L"BUTTON", L"Redo", BS_PUSHBUTTON, 618, 620, 90, 30, RedoId);
                AddControl(window, L"BUTTON", L"Cancel", BS_PUSHBUTTON, 820, 620, 90, 30, CancelId);
                AddControl(window, L"BUTTON", L"Save Theme", BS_DEFPUSHBUTTON, 918, 620, 112, 30, SaveId);
                if (!state->categories || !state->tokens || !state->widgets || !state->tokenValue ||
                    !state->tokenSource || !state->widgetBackground || !state->widgetForeground ||
                    !state->widgetBorder || !state->widgetRadius || !state->widgetFontSize ||
                    !state->widgetWidth || !state->widgetHeight || !state->widgetBorderThickness ||
                    !state->widgetHover || !state->widgetPressed || !state->widgetFontWeight ||
                    !state->widgetFontFace || !state->widgetEnabled || !state->widgetVisible ||
                    !state->previewState || !state->preview || !state->status)
                    return -1;
                for (const auto* category : CategoryNames)
                    SendMessageW(state->categories, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(category));
                for (const auto* visualState : StateNames)
                    SendMessageW(state->previewState, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(visualState));
                SendMessageW(state->previewState, CB_SETCURSEL, 0, 0);
                SendMessageW(state->categories, LB_SETCURSEL, 0, 0);
                state->dpi = QueryWindowDpi(window);
                if (state->dpi != 96 && !ThemeDesigner::ScaleChildWindowsForDpi(window, 96, state->dpi))
                    SetStatus(*state, L"Initial DPI layout scaling was incomplete.", true);
                PopulateTokens(*state);
                RefreshWidgets(*state);
                UpdateActionState(*state);
                return 0;
            }
            case WM_DPICHANGED:
            {
                if (!state) return 0;
                const UINT newDpi = HIWORD(wParam) == 0 ? 96u : HIWORD(wParam);
                if (const auto* suggested = reinterpret_cast<const RECT*>(lParam))
                    SetWindowPos(window, nullptr, suggested->left, suggested->top,
                        suggested->right - suggested->left, suggested->bottom - suggested->top,
                        SWP_NOZORDER | SWP_NOACTIVATE);
                if (!ThemeDesigner::ScaleChildWindowsForDpi(window, state->dpi, newDpi))
                    SetStatus(*state, L"DPI change applied with one or more child layout failures.", true);
                state->dpi = newDpi;
                ThemeManager::Instance().ApplyToWindow(window);
                if (state->preview) InvalidateRect(state->preview, nullptr, TRUE);
                return 0;
            }
            case WM_ERASEBKGND:
            {
                RECT client{};
                GetClientRect(window, &client);
                FillRect(reinterpret_cast<HDC>(wParam), &client, ThemeManager::Instance().WindowBrush());
                return TRUE;
            }
            case WM_CTLCOLORMSGBOX:
            case WM_CTLCOLOREDIT:
            case WM_CTLCOLORLISTBOX:
            case WM_CTLCOLORBTN:
            case WM_CTLCOLORDLG:
            case WM_CTLCOLORSCROLLBAR:
            case WM_CTLCOLORSTATIC:
                return reinterpret_cast<LRESULT>(ThemeManager::Instance().HandleColorMessage(message, wParam, lParam));
            case WM_DRAWITEM:
                if (ThemeManager::Instance().DrawButton(reinterpret_cast<const DRAWITEMSTRUCT*>(lParam)))
                    return TRUE;
                break;
            case WM_NOTIFY:
                if (const auto* notification = reinterpret_cast<const NMHDR*>(lParam);
                    notification && notification->code == NM_CUSTOMDRAW)
                    return ThemeManager::Instance().HandleCustomDraw(notification);
                break;
            case WM_COMMAND:
            {
                if (!state) return 0;
                const int command = LOWORD(wParam);
                if (command == CategoryListId && HIWORD(wParam) == LBN_SELCHANGE)
                {
                    const int selected = static_cast<int>(SendMessageW(state->categories, LB_GETCURSEL, 0, 0));
                    if (selected >= 0 && selected < static_cast<int>(CategoryNames.size()))
                    {
                        state->category = static_cast<ThemeDesignerCategory>(selected);
                        PopulateTokens(*state);
                    }
                    return 0;
                }
                if (command == TokenListId && HIWORD(wParam) == LBN_SELCHANGE)
                {
                    const int selected = static_cast<int>(SendMessageW(state->tokens, LB_GETCURSEL, 0, 0));
                    if (state->category == ThemeDesignerCategory::Presets)
                    {
                        if (selected >= 0 && selected < static_cast<int>(state->presetPaths.size()))
                        {
                            SetText(state->tokenValue, state->presetPaths[static_cast<std::size_t>(selected)].wstring());
                            SetText(state->tokenSource, L"Source: Preset file");
                            SetStatus(*state, L"Preset selected. Run Validate before applying it.");
                        }
                        return 0;
                    }
                    if (selected >= 0 && selected < static_cast<int>(state->visibleTokens.size()))
                    {
                        const auto& token = state->visibleTokens[static_cast<std::size_t>(selected)];
                        (void)state->model.SelectToken(token.key);
                        if (std::holds_alternative<COLORREF>(token.value))
                            SetText(state->tokenValue, ColorText(std::get<COLORREF>(token.value)));
                        else SetText(state->tokenValue, std::to_wstring(std::get<int>(token.value)));
                        SetText(state->tokenSource, token.source == ThemeDesignerValueSource::Default ? L"Source: Default" :
                            token.source == ThemeDesignerValueSource::Inherited ? L"Source: Inherited" : L"Source: Custom");
                    }
                    return 0;
                }
                if (command == WidgetListId && HIWORD(wParam) == LBN_SELCHANGE)
                {
                    const int selected = static_cast<int>(SendMessageW(state->widgets, LB_GETCURSEL, 0, 0));
                    if (selected >= 0 && selected < static_cast<int>(state->widgetKeys.size()))
                    {
                        g_selectedWidgetAfterRecreate = state->widgetKeys[static_cast<std::size_t>(selected)];
                        (void)state->model.SelectWidget(g_selectedWidgetAfterRecreate);
                        PopulateWidgetFields(*state);
                    }
                    return 0;
                }
                if (command == PreviewStateId && HIWORD(wParam) == CBN_SELCHANGE)
                {
                    SyncNativePreview(*state);
                    if (state->preview) InvalidateRect(state->preview, nullptr, TRUE);
                    return 0;
                }
                if (command == CompareId)
                {
                    const auto differences = state->model.Compare();
                    std::wostringstream report;
                    report << L"Theme differences: " << differences.size() << L"\\r\\n\\r\\n";
                    for (const auto& difference : differences)
                    {
                        report << CategoryLabel(difference.category) << L" | "
                            << Widen(difference.key) << L"\\r\\n  Before: "
                            << Widen(difference.before) << L"\\r\\n  After: "
                            << Widen(difference.after) << L"\\r\\n\\r\\n";
                        if (static_cast<std::streamoff>(report.tellp()) > 24000) { report << L"... report truncated"; break; }
                    }
                    const auto message = report.str();
                    MessageBoxW(window, message.c_str(), L"Theme Comparison", MB_OK | MB_ICONINFORMATION);
                    return 0;
                }
                if (command == ApplyPresetId)
                {
                    const auto presetDirectory = PresetDirectory(state->path);
                    if (presetDirectory.empty()) { SetStatus(*state, L"Could not create the ThemePresets directory.", true); return 0; }
                    const int selectedPreset = static_cast<int>(SendMessageW(state->tokens, LB_GETCURSEL, 0, 0));
                    const auto preset = state->category == ThemeDesignerCategory::Presets && selectedPreset >= 0 &&
                        selectedPreset < static_cast<int>(state->presetPaths.size())
                        ? state->presetPaths[static_cast<std::size_t>(selectedPreset)]
                        : ChooseThemeFile(window, false, presetDirectory);
                    if (preset.empty()) return 0;
                    if (!state->model.ValidatePreset(preset)) { SetStatus(*state, L"Preset validation failed; live theme was restored.", true); return 0; }
                    const bool applied = state->model.ApplyPreset(preset);
                    SetStatus(*state, applied ? L"Preset loaded into the live theme and added to Undo history." :
                        L"Preset import failed; the previous theme snapshot was restored.", !applied);
                    if (applied) { PopulateTokens(*state); PopulateWidgetFields(*state); UpdateActionState(*state); }
                    return 0;
                }
                if (command == ValidatePresetId || command == RenamePresetId || command == DeletePresetId || command == RefreshPresetsId)
                {
                    const auto directory = PresetDirectory(state->path);
                    const int selected = static_cast<int>(SendMessageW(state->tokens, LB_GETCURSEL, 0, 0));
                    if (command == RefreshPresetsId) { PopulateTokens(*state); return 0; }
                    if (state->category != ThemeDesignerCategory::Presets || selected < 0 || selected >= static_cast<int>(state->presetPaths.size()))
                    { SetStatus(*state, L"Select a preset in the Presets category first.", true); return 0; }
                    const auto selectedPath = state->presetPaths[static_cast<std::size_t>(selected)];
                    if (command == ValidatePresetId)
                    {
                        const bool valid = state->model.ValidatePreset(selectedPath);
                        SetStatus(*state, valid ? L"Preset file is valid and the active theme was restored after inspection." : L"Preset file is invalid or could not be loaded.", !valid);
                    }
                    else if (command == DeletePresetId)
                    {
                        if (MessageBoxW(window, L"Delete the selected preset file permanently?", L"Delete Theme Preset", MB_YESNO | MB_ICONWARNING) == IDYES)
                        {
                            const bool removed = state->model.DeletePreset(directory, selectedPath);
                            SetStatus(*state, removed ? L"Preset file deleted." : L"Preset deletion failed.", !removed);
                            PopulateTokens(*state);
                        }
                    }
                    else
                    {
                        const auto target = ChooseThemeFile(window, true, directory);
                        if (!target.empty() && target.parent_path() == directory)
                        {
                            const bool renamed = state->model.RenamePreset(directory, selectedPath, target.filename().string());
                            SetStatus(*state, renamed ? L"Preset renamed." : L"Preset rename failed or target already exists.", !renamed);
                            PopulateTokens(*state);
                        }
                    }
                    return 0;
                }
                if (command == SavePresetId || command == ExportId)
                {
                    const bool savingPreset = command == SavePresetId;
                    const auto initialDirectory = savingPreset ? PresetDirectory(state->path) : state->path.parent_path();
                    if (savingPreset && initialDirectory.empty())
                    { SetStatus(*state, L"Could not create the ThemePresets directory.", true); return 0; }
                    const auto output = ChooseThemeFile(window, true, initialDirectory);
                    if (output.empty()) return 0;
                    const bool exported = state->model.Export(output);
                    SetStatus(*state, exported ? L"Complete theme (tokens, Widget overrides and State Styles) exported." :
                        L"Theme export failed validation or file persistence.", !exported);
                    if (exported && savingPreset && state->category == ThemeDesignerCategory::Presets) PopulateTokens(*state);
                    return 0;
                }
                if (command == TokenColorPickerId)
                {
                    const int selected = static_cast<int>(SendMessageW(state->tokens, LB_GETCURSEL, 0, 0));
                    if (selected < 0 || selected >= static_cast<int>(state->visibleTokens.size()) ||
                        !std::holds_alternative<COLORREF>(state->visibleTokens[static_cast<std::size_t>(selected)].value))
                    { SetStatus(*state, L"The selected token is not a color token.", true); return 0; }
                    static COLORREF customColors[16]{};
                    CHOOSECOLORW chooser{};
                    chooser.lStructSize = sizeof(chooser);
                    chooser.hwndOwner = window;
                    chooser.rgbResult = std::get<COLORREF>(state->visibleTokens[static_cast<std::size_t>(selected)].value);
                    chooser.lpCustColors = customColors;
                    chooser.Flags = CC_FULLOPEN | CC_RGBINIT;
                    if (ChooseColorW(&chooser))
                        SetText(state->tokenValue, ColorText(chooser.rgbResult));
                    return 0;
                }
                if (command == ApplyTokenId)
                {
                    const int selected = static_cast<int>(SendMessageW(state->tokens, LB_GETCURSEL, 0, 0));
                    if (selected < 0 || selected >= static_cast<int>(state->visibleTokens.size()))
                    { SetStatus(*state, L"Select a registered token first.", true); return 0; }
                    const auto& token = state->visibleTokens[static_cast<std::size_t>(selected)];
                    bool applied = false;
                    if (std::holds_alternative<COLORREF>(token.value))
                    {
                        COLORREF color{};
                        if (ParseColor(ReadText(state->tokenValue), color))
                            applied = state->model.UpdateToken(token.key, ThemeDesignerValue{color});
                    }
                    else
                    {
                        int value{};
                        if (ParseInteger(ReadText(state->tokenValue), value))
                            applied = state->model.UpdateToken(token.key, ThemeDesignerValue{value});
                    }
                    SetStatus(*state, applied ? L"Token updated in the live ThemeManager." :
                        L"Invalid value or rejected token. No change was committed.", !applied);
                    if (applied) { PopulateTokens(*state); UpdateActionState(*state); }
                    return 0;
                }
                if (command == ResetTokenId)
                {
                    const int selected = static_cast<int>(SendMessageW(state->tokens, LB_GETCURSEL, 0, 0));
                    if (selected < 0 || selected >= static_cast<int>(state->visibleTokens.size()))
                    { SetStatus(*state, L"Select a registered token first.", true); return 0; }
                    const auto key = state->visibleTokens[static_cast<std::size_t>(selected)].key;
                    const bool reset = state->model.ResetToken(key);
                    SetStatus(*state, reset ? L"Token restored to its canonical default." :
                        L"Token could not be reset.", !reset);
                    if (reset) { PopulateTokens(*state); UpdateActionState(*state); }
                    return 0;
                }
                if (command == ApplyWidgetId)
                {
                    if (state->model.SelectedWidget().empty())
                    { SetStatus(*state, L"Select a live Widget before editing its style.", true); return 0; }
                    ThemeWidgetStyle style = state->model.SelectedWidgetStyle()
                        ? *state->model.SelectedWidgetStyle() : ThemeWidgetStyle{};
                    const auto readColor = [](HWND edit, COLORREF& target, COLORREF inherited)
                    {
                        const auto value = ReadText(edit);
                        if (value == L"(inherited)" || value == L"-1") { target = inherited; return true; }
                        return ParseColor(value, target);
                    };
                    int radius{}, fontSize{}, fontWeight{}, width{}, height{};
                    if (!readColor(state->widgetBackground, style.background, CLR_INVALID) ||
                        !readColor(state->widgetForeground, style.foreground, CLR_INVALID) ||
                        !readColor(state->widgetBorder, style.border, CLR_INVALID) ||
                        !readColor(state->widgetHover, style.hover, CLR_INVALID) ||
                        !readColor(state->widgetPressed, style.pressed, CLR_INVALID) ||
                        !ParseInteger(ReadText(state->widgetRadius), radius) ||
                        !ParseInteger(ReadText(state->widgetFontSize), fontSize) ||
                        !ParseInteger(ReadText(state->widgetFontWeight), fontWeight) ||
                        !ParseInteger(ReadText(state->widgetWidth), width) ||
                        !ParseInteger(ReadText(state->widgetHeight), height) ||
                        !ParseInteger(ReadText(state->widgetBorderThickness), style.borderThickness) ||
                        ReadText(state->widgetFontFace).size() > 64)
                    { SetStatus(*state, L"One or more Widget properties are invalid.", true); return 0; }
                    style.cornerRadius = radius;
                    style.fontPoints = fontSize;
                    style.fontWeight = fontWeight;
                    style.fontFace = ReadText(state->widgetFontFace);
                    style.width = width;
                    style.height = height;
                    style.enabled = SendMessageW(state->widgetEnabled, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    style.visible = SendMessageW(state->widgetVisible, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    const bool applied = state->model.UpdateWidgetStyle(style);
                    SetStatus(*state, applied ? L"Widget style applied to the selected stable key." :
                        L"Widget style was rejected; no update was committed.", !applied);
                    UpdateActionState(*state);
                    if (state->preview) InvalidateRect(state->preview, nullptr, TRUE);
                    return 0;
                }
                if (command == ApplyStatePatchId)
                {
                    if (state->model.SelectedWidget().empty())
                    { SetStatus(*state, L"Select a live Widget before editing a state.", true); return 0; }
                    const int selectedState = static_cast<int>(SendMessageW(state->previewState, CB_GETCURSEL, 0, 0));
                    if (selectedState < 0 || selectedState >= static_cast<int>(WidgetVisualState::Count))
                    { SetStatus(*state, L"Select a valid visual state.", true); return 0; }
                    WidgetStylePatch patch{};
                    const auto readPatchColor = [](HWND edit, COLORREF& target)
                    {
                        const auto value = ReadText(edit);
                        if (value == L"(inherited)" || value == L"-1") { target = CLR_INVALID; return true; }
                        return ParseColor(value, target);
                    };
                    if (!readPatchColor(state->widgetBackground, patch.background) ||
                        !readPatchColor(state->widgetForeground, patch.foreground) ||
                        !readPatchColor(state->widgetBorder, patch.border) ||
                        !ParseInteger(ReadText(state->widgetRadius), patch.cornerRadius) ||
                        !ParseInteger(ReadText(state->widgetBorderThickness), patch.borderThickness))
                    { SetStatus(*state, L"Invalid state patch values.", true); return 0; }
                    const bool applied = state->model.UpdateWidgetStateStyle(
                        static_cast<WidgetVisualState>(selectedState), patch);
                    SetStatus(*state, applied ? L"State override committed to WidgetStylingEngine." :
                        L"State override was rejected.", !applied);
                    UpdateActionState(*state);
                    if (state->preview) InvalidateRect(state->preview, nullptr, TRUE);
                    return 0;
                }
                if (command == ResetWidgetId)
                {
                    const bool reset = state->model.ResetSelectedWidget();
                    SetStatus(*state, reset ? L"Selected Widget overrides were removed." :
                        L"No custom Widget override exists or the selection is invalid.", !reset);
                    PopulateWidgetFields(*state);
                    UpdateActionState(*state);
                    return 0;
                }
                if (command == UndoId || command == RedoId)
                {
                    const bool changed = command == UndoId ? state->model.Undo() : state->model.Redo();
                    SetStatus(*state, changed ? L"Theme transaction restored." : L"No transaction available.", !changed);
                    PopulateTokens(*state);
                    PopulateWidgetFields(*state);
                    UpdateActionState(*state);
                    return 0;
                }
                if (command == SaveId)
                {
                    if (!state->model.IsValid() || !state->model.Save(state->path))
                    { SetStatus(*state, L"Save failed validation or atomic theme persistence.", true); return 0; }
                    state->accepted = true;
                    state->closing = true;
                    DestroyWindow(window);
                    return 0;
                }
                if (command == CancelId)
                {
                    if (!state->model.CancelChanges())
                    { SetStatus(*state, L"Could not restore the editor's opening snapshot.", true); return 0; }
                    state->closing = true;
                    DestroyWindow(window);
                    return 0;
                }
                break;
            }
            case WM_NCDESTROY:
                ThemeManager::Instance().ClearRootIdentity(window);
                return 0;
            case WM_CLOSE:
                if (state && !state->closing)
                {
                    if (!state->model.CancelChanges())
                    { SetStatus(*state, L"Could not restore the opening snapshot.", true); return 0; }
                }
                DestroyWindow(window);
                return 0;
            }
            return DefWindowProcW(window, message, wParam, lParam);
        }

        bool RegisterClass(const wchar_t* name, WNDPROC procedure, HBRUSH background)
        {
            WNDCLASSEXW type{};
            type.cbSize = sizeof(type);
            type.lpfnWndProc = procedure;
            type.hInstance = GetModuleHandleW(nullptr);
            type.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
            type.hbrBackground = background;
            type.lpszClassName = name;
            return RegisterClassExW(&type) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
        }
    }

    bool ThemeDesigner::ScaleChildWindowsForDpi(HWND parent, UINT oldDpi, UINT newDpi) noexcept
    {
        if (!IsWindow(parent) || oldDpi == 0 || newDpi == 0) return false;
        if (oldDpi == newDpi) return true;
        struct Context { HWND parent; UINT oldDpi; UINT newDpi; bool valid = true; } context{ parent, oldDpi, newDpi, true };
        const auto callback = [](HWND child, LPARAM parameter) -> BOOL
        {
            auto* context = reinterpret_cast<Context*>(parameter);
            if (!context || !IsWindow(child)) return TRUE;
            RECT rect{};
            if (!GetWindowRect(child, &rect)) { context->valid = false; return TRUE; }
            MapWindowPoints(HWND_DESKTOP, context->parent, reinterpret_cast<POINT*>(&rect), 2);
            const int x = MulDiv(rect.left, static_cast<int>(context->newDpi), static_cast<int>(context->oldDpi));
            const int y = MulDiv(rect.top, static_cast<int>(context->newDpi), static_cast<int>(context->oldDpi));
            const int width = MulDiv(rect.right - rect.left, static_cast<int>(context->newDpi), static_cast<int>(context->oldDpi));
            const int height = MulDiv(rect.bottom - rect.top, static_cast<int>(context->newDpi), static_cast<int>(context->oldDpi));
            if (!SetWindowPos(child, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE))
                context->valid = false;
            return TRUE;
        };
        EnumChildWindows(parent, callback, reinterpret_cast<LPARAM>(&context));
        return context.valid;
    }

    bool ThemeDesigner::Show(HWND owner, const std::filesystem::path& themePath) noexcept
    {
        if (themePath.empty()) return false;
        try
        {
            if (!RegisterClass(DesignerClass, DesignerProcedure, reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1)) ||
                !RegisterClass(PreviewClass, PreviewProcedure, reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1)))
                return false;
            DesignerState state(themePath);
            if (owner && IsWindow(owner)) EnableWindow(owner, FALSE);
            constexpr int width = 1080, height = 740;
            HWND window = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT,
                DesignerClass, L"GPlatform — Theme Designer",
                WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                CW_USEDEFAULT, CW_USEDEFAULT, width, height, owner, nullptr,
                GetModuleHandleW(nullptr), &state);
            if (!window)
            {
                if (owner && IsWindow(owner)) EnableWindow(owner, TRUE);
                return false;
            }
            ThemeManager::Instance().ApplyToWindow(window);
            RECT ownerRect{};
            if (owner && GetWindowRect(owner, &ownerRect))
            {
                const int x = ownerRect.left + ((ownerRect.right - ownerRect.left) - width) / 2;
                const int y = ownerRect.top + ((ownerRect.bottom - ownerRect.top) - height) / 2;
                SetWindowPos(window, HWND_TOP, x, y, width, height, SWP_SHOWWINDOW);
            }
            MSG message{};
            while (IsWindow(window) && GetMessageW(&message, nullptr, 0, 0) > 0)
            {
                if (!IsDialogMessageW(window, &message))
                {
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                }
            }
            if (owner && IsWindow(owner))
            {
                EnableWindow(owner, TRUE);
                SetForegroundWindow(owner);
                ThemeManager::Instance().ApplyToWindow(owner);
            }
            return state.accepted;
        }
        catch (...)
        {
            if (owner && IsWindow(owner)) EnableWindow(owner, TRUE);
            return false;
        }
    }
}
