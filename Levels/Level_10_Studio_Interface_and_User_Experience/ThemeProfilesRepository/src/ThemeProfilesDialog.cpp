#include "GPlatform/Editor/ThemeProfilesDialog.hpp"
#include "GPlatform/Editor/ThemeRepository.hpp"

#include <algorithm>
#include <array>
#include <commdlg.h>
#include <string>
#include <vector>

namespace GPlatform::Editor
{
    namespace
    {
        constexpr wchar_t WindowClass[] = L"GPlatform.ThemeProfilesDialog";
        constexpr int ProfileListId = 5100;
        constexpr int ProfileNameId = 5101;
        constexpr int CreateId = 5102;
        constexpr int DuplicateId = 5103;
        constexpr int RenameId = 5104;
        constexpr int ActivateId = 5105;
        constexpr int DeleteId = 5106;
        constexpr int ImportId = 5107;
        constexpr int ExportId = 5108;
        constexpr int CloseId = 5109;
        constexpr int StatusId = 5110;

        struct DialogState
        {
            ThemeRepository* repository = nullptr;
            HWND owner = nullptr;
            HWND list = nullptr;
            HWND name = nullptr;
            HWND status = nullptr;
            std::vector<ThemeProfileInfo> profiles;
            bool changed = false;
        };

        std::wstring ToWide(const std::string& value)
        {
            if (value.empty()) return {};
            const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                value.data(), static_cast<int>(value.size()), nullptr, 0);
            if (count <= 0) return std::wstring(value.begin(), value.end());
            std::wstring result(static_cast<std::size_t>(count), L'\0');
            if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                value.data(), static_cast<int>(value.size()), result.data(), count))
                return {};
            return result;
        }

        std::string ToUtf8(const std::wstring& value)
        {
            if (value.empty()) return {};
            const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
            if (count <= 0) return {};
            std::string result(static_cast<std::size_t>(count), '\0');
            if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                value.data(), static_cast<int>(value.size()), result.data(), count, nullptr, nullptr))
                return {};
            return result;
        }

        HWND AddControl(HWND parent, const wchar_t* type, const wchar_t* text,
            DWORD style, int x, int y, int width, int height, int id)
        {
            return CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | style,
                x, y, width, height, parent,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                GetModuleHandleW(nullptr), nullptr);
        }

        std::wstring ReadControl(HWND control)
        {
            const int length = GetWindowTextLengthW(control);
            std::wstring result(static_cast<std::size_t>((std::max)(0, length)) + 1, L'\0');
            const int copied = GetWindowTextW(control, result.data(), length + 1);
            result.resize(static_cast<std::size_t>((std::max)(0, copied)));
            return result;
        }

        void SetStatus(DialogState& state, const std::wstring& message, bool error = false)
        {
            if (state.status) SetWindowTextW(state.status, message.c_str());
            if (error) MessageBeep(MB_ICONWARNING);
        }

        const ThemeProfileInfo* SelectedProfile(DialogState& state)
        {
            const LRESULT index = SendMessageW(state.list, LB_GETCURSEL, 0, 0);
            if (index == LB_ERR || static_cast<std::size_t>(index) >= state.profiles.size())
                return nullptr;
            return &state.profiles[static_cast<std::size_t>(index)];
        }

        void Refresh(DialogState& state, std::string_view selectId = {})
        {
            state.profiles = state.repository->ListProfiles();
            SendMessageW(state.list, LB_RESETCONTENT, 0, 0);
            LRESULT selected = LB_ERR;
            for (std::size_t index = 0; index < state.profiles.size(); ++index)
            {
                const auto& profile = state.profiles[index];
                std::wstring label = ToWide(profile.name);
                if (profile.active) label += L"  [Active]";
                const LRESULT added = SendMessageW(state.list, LB_ADDSTRING, 0,
                    reinterpret_cast<LPARAM>(label.c_str()));
                if (added != LB_ERR && added != LB_ERRSPACE &&
                    profile.profileId == selectId) selected = added;
            }
            if (selected == LB_ERR && !state.profiles.empty()) selected = 0;
            if (selected != LB_ERR) SendMessageW(state.list, LB_SETCURSEL, selected, 0);
            const auto active = state.repository->GetActiveProfile();
            SetStatus(state, L"Active profile: " + ToWide(active.name));
        }

        std::filesystem::path ChooseThemeFile(HWND owner, bool save)
        {
            std::array<wchar_t, 32768> path{};
            constexpr wchar_t filter[] =
                L"Theme Files (*.gtheme;*.cfg)\0*.gtheme;*.cfg\0All Files (*.*)\0*.*\0\0";
            OPENFILENAMEW dialog{};
            dialog.lStructSize = sizeof(dialog);
            dialog.hwndOwner = owner;
            dialog.lpstrFilter = filter;
            dialog.lpstrFile = path.data();
            dialog.nMaxFile = static_cast<DWORD>(path.size());
            dialog.lpstrDefExt = L"gtheme";
            dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST |
                (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
            const BOOL accepted = save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
            return accepted ? std::filesystem::path(path.data()) : std::filesystem::path{};
        }

        void HandleCommand(DialogState& state, int command)
        {
            const auto* selected = SelectedProfile(state);
            const std::string selectedId = selected ? selected->profileId : std::string{};
            const std::string name = ToUtf8(ReadControl(state.name));
            bool success = false;
            switch (command)
            {
            case CreateId:
                success = state.repository->CreateProfile(name);
                if (success) SetWindowTextW(state.name, L"");
                break;
            case DuplicateId:
                success = selected && state.repository->DuplicateProfile(selectedId);
                break;
            case RenameId:
                success = selected && state.repository->RenameProfile(selectedId, name);
                break;
            case ActivateId:
                success = selected && state.repository->ActivateProfile(selectedId);
                break;
            case DeleteId:
                success = selected && state.repository->DeleteProfile(selectedId);
                break;
            case ImportId:
            {
                const auto path = ChooseThemeFile(state.owner, false);
                if (!path.empty()) success = state.repository->ImportProfile(path);
                else return;
                break;
            }
            case ExportId:
            {
                const auto path = ChooseThemeFile(state.owner, true);
                if (!path.empty()) success = selected && state.repository->ExportProfile(selectedId, path);
                else return;
                break;
            }
            default: return;
            }

            if (success)
            {
                state.changed = true;
                const std::string_view selectedAfterOperation =
                    command == ActivateId ? std::string_view(selectedId) : std::string_view{};
                Refresh(state, selectedAfterOperation);
                SetStatus(state, L"Theme profile operation completed.");
            }
            else
            {
                SetStatus(state, ToWide(state.repository->GetLastError()), true);
            }
        }

        LRESULT CALLBACK DialogProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
        {
            auto* state = reinterpret_cast<DialogState*>(
                GetWindowLongPtrW(window, GWLP_USERDATA));
            if (message == WM_NCCREATE)
            {
                const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
                state = create ? static_cast<DialogState*>(create->lpCreateParams) : nullptr;
                SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
            }
            if (!state) return DefWindowProcW(window, message, wParam, lParam);

            switch (message)
            {
            case WM_CREATE:
                state->list = AddControl(window, L"LISTBOX", L"",
                    LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_BORDER,
                    16, 16, 390, 300, ProfileListId);
                AddControl(window, L"STATIC", L"Profile name", 0, 426, 18, 210, 22, -1);
                state->name = AddControl(window, L"EDIT", L"",
                    WS_BORDER | ES_AUTOHSCROLL, 426, 42, 210, 26, ProfileNameId);
                AddControl(window, L"BUTTON", L"Create", BS_PUSHBUTTON, 426, 82, 100, 30, CreateId);
                AddControl(window, L"BUTTON", L"Duplicate", BS_PUSHBUTTON, 536, 82, 100, 30, DuplicateId);
                AddControl(window, L"BUTTON", L"Rename", BS_PUSHBUTTON, 426, 122, 100, 30, RenameId);
                AddControl(window, L"BUTTON", L"Activate", BS_PUSHBUTTON, 536, 122, 100, 30, ActivateId);
                AddControl(window, L"BUTTON", L"Delete", BS_PUSHBUTTON, 426, 162, 100, 30, DeleteId);
                AddControl(window, L"BUTTON", L"Import...", BS_PUSHBUTTON, 536, 162, 100, 30, ImportId);
                AddControl(window, L"BUTTON", L"Export...", BS_PUSHBUTTON, 426, 202, 100, 30, ExportId);
                AddControl(window, L"BUTTON", L"Close", BS_PUSHBUTTON, 536, 202, 100, 30, CloseId);
                state->status = AddControl(window, L"STATIC", L"",
                    SS_LEFT, 16, 330, 620, 28, StatusId);
                Refresh(*state);
                return 0;
            case WM_COMMAND:
                if (LOWORD(wParam) == CloseId)
                {
                    DestroyWindow(window);
                    return 0;
                }
                if (LOWORD(wParam) == ProfileListId && HIWORD(wParam) == LBN_DBLCLK)
                {
                    HandleCommand(*state, ActivateId);
                    return 0;
                }
                HandleCommand(*state, LOWORD(wParam));
                return 0;
            case WM_CLOSE:
                DestroyWindow(window);
                return 0;
            default:
                return DefWindowProcW(window, message, wParam, lParam);
            }
        }
    }

    bool ShowThemeProfilesDialog(HWND owner, ThemeRepository& repository) noexcept
    {
        try
        {
            static const ATOM registered = []() noexcept {
                WNDCLASSEXW cls{};
                cls.cbSize = sizeof(cls);
                cls.lpfnWndProc = DialogProc;
                cls.hInstance = GetModuleHandleW(nullptr);
                cls.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
                cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
                cls.lpszClassName = WindowClass;
                const ATOM atom = RegisterClassExW(&cls);
                return atom ? atom : (GetLastError() == ERROR_CLASS_ALREADY_EXISTS ? 1 : 0);
            }();
            if (!registered) return false;

            DialogState state;
            state.repository = &repository;
            state.owner = owner;
            HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME, WindowClass,
                L"Theme Profiles", WS_CAPTION | WS_SYSMENU | WS_POPUP,
                CW_USEDEFAULT, CW_USEDEFAULT, 670, 410, owner, nullptr,
                GetModuleHandleW(nullptr), &state);
            if (!dialog) return false;

            if (owner && IsWindow(owner)) EnableWindow(owner, FALSE);
            ShowWindow(dialog, SW_SHOW);
            UpdateWindow(dialog);
            MSG message{};
            while (IsWindow(dialog))
            {
                const BOOL result = GetMessageW(&message, nullptr, 0, 0);
                if (result <= 0) break;
                if (!IsDialogMessageW(dialog, &message))
                {
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                }
            }
            if (owner && IsWindow(owner))
            {
                EnableWindow(owner, TRUE);
                SetForegroundWindow(owner);
            }
            return true;
        }
        catch (...) { return false; }
    }
}
