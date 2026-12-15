#include "GPlatform/Editor/LogViewerWindow.hpp"
#include "GPlatform/Core/Logger.hpp"

#include <commctrl.h>
#include <commdlg.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cwctype>
#include <deque>
#include <fstream>
#include <filesystem>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace GPlatform::Editor
{
namespace
{
    constexpr wchar_t WindowClassName[] = L"GPlatform.Editor.LogViewer";
    constexpr UINT_PTR RefreshTimerId = 0x4C56;
    constexpr std::size_t MaximumBufferedRecords = 20000;
    constexpr std::size_t MaximumVisibleRows = 2500;
    constexpr int SearchEditId = 6101;
    constexpr int LevelComboId = 6102;
    constexpr int PauseCheckId = 6103;
    constexpr int ClearButtonId = 6104;
    constexpr int ExportButtonId = 6105;
    constexpr int StatusLabelId = 6106;

    HWND g_window = nullptr;
    HWND g_search = nullptr;
    HWND g_level = nullptr;
    HWND g_pause = nullptr;
    HWND g_status = nullptr;
    HWND g_list = nullptr;
    Core::LogSinkId g_sinkId = 0;

    class ViewerSink final : public Core::ILogSink
    {
    public:
        bool Write(const Core::LogRecord& record) override
        {
            try
            {
                std::lock_guard lock(m_mutex);
                m_records.push_back(record);
                while (m_records.size() > MaximumBufferedRecords) m_records.pop_front();
                return true;
            }
            catch (...) { return false; }
        }

        bool Flush() override { return true; }

        std::vector<Core::LogRecord> Snapshot() const
        {
            std::lock_guard lock(m_mutex);
            return { m_records.begin(), m_records.end() };
        }

        void Clear()
        {
            std::lock_guard lock(m_mutex);
            m_records.clear();
        }

    private:
        mutable std::mutex m_mutex;
        std::deque<Core::LogRecord> m_records;
    };

    std::shared_ptr<ViewerSink> g_sink;

    std::wstring ReadText(HWND control)
    {
        const int length = GetWindowTextLengthW(control);
        if (length <= 0) return {};
        std::wstring value(static_cast<std::size_t>(length) + 1, L'\0');
        const int copied = GetWindowTextW(control, value.data(), length + 1);
        value.resize(copied > 0 ? static_cast<std::size_t>(copied) : 0);
        return value;
    }

    std::wstring Lower(std::wstring value)
    {
        std::transform(value.begin(), value.end(), value.begin(),
            [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
        return value;
    }

    bool ContainsInsensitive(const std::wstring& value, const std::wstring& query)
    {
        return query.empty() || Lower(value).find(query) != std::wstring::npos;
    }

    const wchar_t* LevelName(Core::LogLevel level)
    {
        switch (level)
        {
        case Core::LogLevel::Trace: return L"TRACE";
        case Core::LogLevel::Debug: return L"DEBUG";
        case Core::LogLevel::Info: return L"INFO";
        case Core::LogLevel::Warning: return L"WARNING";
        case Core::LogLevel::Error: return L"ERROR";
        case Core::LogLevel::Fatal: return L"FATAL";
        default: return L"UNKNOWN";
        }
    }

    std::wstring Timestamp(const Core::LogRecord& record)
    {
        const auto point = record.timestamp.time_since_epoch().count() == 0
            ? std::chrono::system_clock::now() : record.timestamp;
        const auto time = std::chrono::system_clock::to_time_t(point);
        std::tm local{};
        localtime_s(&local, &time);
        wchar_t buffer[64]{};
        wcsftime(buffer, std::size(buffer), L"%Y-%m-%d %H:%M:%S", &local);
        const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(
            point.time_since_epoch()).count() % 1000;
        return std::wstring(buffer) + L"." + std::to_wstring(millis < 0 ? millis + 1000 : millis);
    }

    bool Matches(const Core::LogRecord& record, const std::wstring& query, int levelSelection)
    {
        if (levelSelection > 0 &&
            static_cast<int>(record.level) != levelSelection - 1) return false;
        return ContainsInsensitive(record.message, query) ||
            ContainsInsensitive(record.source, query) ||
            ContainsInsensitive(record.category, query) ||
            ContainsInsensitive(record.subsystem, query) ||
            ContainsInsensitive(record.formattedMessage, query);
    }

    std::string ToUtf8(const std::wstring& value)
    {
        if (value.empty()) return {};
        const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
            static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
        if (count <= 0) return {};
        std::string result(static_cast<std::size_t>(count), '\0');
        if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
            static_cast<int>(value.size()), result.data(), count, nullptr, nullptr) != count) return {};
        return result;
    }

    void AddColumn(const wchar_t* title, int width, int index)
    {
        LVCOLUMNW column{};
        column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        column.pszText = const_cast<wchar_t*>(title);
        column.cx = width;
        column.iSubItem = index;
        ListView_InsertColumn(g_list, index, &column);
    }

    void SetCell(int row, int column, const std::wstring& value)
    {
        LVITEMW item{};
        item.iSubItem = column;
        item.pszText = const_cast<wchar_t*>(value.c_str());
        if (column == 0)
        {
            item.mask = LVIF_TEXT;
            item.iItem = row;
            ListView_InsertItem(g_list, &item);
        }
        else
            ListView_SetItemText(g_list, row, column, const_cast<wchar_t*>(value.c_str()));
    }

    std::vector<Core::LogRecord> FilteredRecords()
    {
        if (!g_sink) return {};
        const auto records = g_sink->Snapshot();
        const auto query = Lower(ReadText(g_search));
        const int level = static_cast<int>(SendMessageW(g_level, CB_GETCURSEL, 0, 0));
        std::vector<Core::LogRecord> filtered;
        filtered.reserve((std::min)(records.size(), MaximumVisibleRows));
        for (const auto& record : records)
        {
            if (!Matches(record, query, level)) continue;
            filtered.push_back(record);
        }
        if (filtered.size() > MaximumVisibleRows)
            filtered.erase(filtered.begin(), filtered.end() - static_cast<std::ptrdiff_t>(MaximumVisibleRows));
        return filtered;
    }

    void RefreshList()
    {
        if (!g_window || !g_list || !g_sink) return;
        if (SendMessageW(g_pause, BM_GETCHECK, 0, 0) == BST_CHECKED) return;
        const auto records = FilteredRecords();
        const int previousCount = ListView_GetItemCount(g_list);
        const int oldTop = ListView_GetTopIndex(g_list);
        const bool wasAtBottom = previousCount == 0 ||
            oldTop + ListView_GetCountPerPage(g_list) >= previousCount - 1;
        ListView_DeleteAllItems(g_list);
        int row = 0;
        for (const auto& record : records)
        {
            SetCell(row, 0, Timestamp(record));
            SetCell(row, 1, LevelName(record.level));
            SetCell(row, 2, std::to_wstring(record.threadId));
            SetCell(row, 3, record.subsystem);
            SetCell(row, 4, record.source);
            SetCell(row, 5, record.category);
            SetCell(row, 6, record.message);
            ++row;
        }
        if (wasAtBottom && row > 0) ListView_EnsureVisible(g_list, row - 1, FALSE);
        const auto stats = Core::Logger::Statistics();
        const std::wstring status = L"Showing " + std::to_wstring(row) +
            L" matching records  |  Buffered: " + std::to_wstring(g_sink->Snapshot().size()) +
            L"  |  Accepted: " + std::to_wstring(stats.accepted) +
            L"  |  Dropped: " + std::to_wstring(stats.dropped) +
            L"  |  Queue: " + std::to_wstring(stats.queued) + L"/" + std::to_wstring(stats.capacity);
        SetWindowTextW(g_status, status.c_str());
    }

    void ExportRecords()
    {
        if (!g_sink) return;
        wchar_t path[MAX_PATH] = L"gplatform-logs.txt";
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = g_window;
        dialog.lpstrFilter = L"Log text (*.txt)\0*.txt\0All files (*.*)\0*.*\0\0";
        dialog.lpstrFile = path;
        dialog.nMaxFile = static_cast<DWORD>(std::size(path));
        dialog.lpstrDefExt = L"txt";
        dialog.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT;
        if (!GetSaveFileNameW(&dialog)) return;

        const auto records = FilteredRecords();
        std::ofstream output(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
        if (!output) { MessageBoxW(g_window, L"Could not create the log export file.", L"GPlatform Log Viewer", MB_OK | MB_ICONERROR); return; }
        for (const auto& record : records)
        {
            const std::wstring line = record.formattedMessage.empty()
                ? L"[" + Timestamp(record) + L"] [" + LevelName(record.level) + L"] " + record.message + L"\r\n"
                : record.formattedMessage;
            const auto bytes = ToUtf8(line);
            output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        }
        output.flush();
        if (!output.good()) MessageBoxW(g_window, L"The log export was incomplete because a write failed.", L"GPlatform Log Viewer", MB_OK | MB_ICONERROR);
    }

    void LayoutControls()
    {
        if (!g_window) return;
        RECT client{}; GetClientRect(g_window, &client);
        const int width = client.right - client.left;
        const int height = client.bottom - client.top;
        MoveWindow(g_search, 12, 12, (std::max)(180, width - 620), 28, TRUE);
        MoveWindow(g_level, (std::max)(200, width - 600), 12, 120, 250, TRUE);
        MoveWindow(g_pause, width - 470, 14, 90, 24, TRUE);
        MoveWindow(GetDlgItem(g_window, ClearButtonId), width - 370, 10, 80, 30, TRUE);
        MoveWindow(GetDlgItem(g_window, ExportButtonId), width - 280, 10, 90, 30, TRUE);
        MoveWindow(g_status, 12, 46, width - 24, 22, TRUE);
        MoveWindow(g_list, 12, 72, width - 24, (std::max)(80, height - 84), TRUE);
    }

    LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_CREATE:
        {
            const auto instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE));
            g_search = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 100, 28, window,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(SearchEditId)), instance, nullptr);
            g_level = CreateWindowExW(0, WC_COMBOBOXW, L"",
                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 120, 220,
                window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(LevelComboId)), instance, nullptr);
            g_pause = CreateWindowExW(0, L"BUTTON", L"Pause",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0, 90, 24, window,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(PauseCheckId)), instance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"Clear", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 80, 30, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ClearButtonId)), instance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"Export...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 90, 30, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ExportButtonId)), instance, nullptr);
            g_status = CreateWindowExW(0, L"STATIC", L"Connecting to logger...",
                WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 500, 22, window,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(StatusLabelId)), instance, nullptr);
            g_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL,
                0, 0, 100, 100, window, nullptr, instance, nullptr);
            if (!g_search || !g_level || !g_pause || !g_status || !g_list) return -1;
            ListView_SetExtendedListViewStyle(g_list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
            AddColumn(L"Timestamp", 155, 0);
            AddColumn(L"Level", 75, 1);
            AddColumn(L"Thread ID", 85, 2);
            AddColumn(L"Subsystem", 120, 3);
            AddColumn(L"Source", 150, 4);
            AddColumn(L"Category", 120, 5);
            AddColumn(L"Message", 600, 6);
            SendMessageW(g_level, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"All levels"));
            for (const auto* name : { L"Trace", L"Debug", L"Info", L"Warning", L"Error", L"Fatal" })
                SendMessageW(g_level, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
            SendMessageW(g_level, CB_SETCURSEL, 0, 0);
            SetTimer(window, RefreshTimerId, 250, nullptr);
            LayoutControls();
            return 0;
        }
        case WM_SIZE:
            LayoutControls();
            return 0;
        case WM_TIMER:
            if (wParam == RefreshTimerId) { RefreshList(); return 0; }
            break;
        case WM_COMMAND:
            switch (LOWORD(wParam))
            {
            case SearchEditId:
            case LevelComboId:
                if (HIWORD(wParam) == EN_CHANGE || HIWORD(wParam) == CBN_SELCHANGE) RefreshList();
                return 0;
            case ClearButtonId:
                if (g_sink) g_sink->Clear();
                RefreshList();
                return 0;
            case ExportButtonId:
                ExportRecords();
                return 0;
            default:
                break;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(window);
            return 0;
        case WM_DESTROY:
            KillTimer(window, RefreshTimerId);
            if (g_sinkId != 0) { (void)Core::Logger::RemoveSink(g_sinkId); g_sinkId = 0; }
            g_sink.reset();
            g_window = nullptr;
            g_search = g_level = g_pause = g_status = g_list = nullptr;
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

bool ShowLogViewerWindow(HWND owner, HINSTANCE instance)
{
    if (g_window)
    {
        ShowWindow(g_window, SW_SHOWNORMAL);
        SetForegroundWindow(g_window);
        return true;
    }
    INITCOMMONCONTROLSEX controls{ sizeof(controls), ICC_LISTVIEW_CLASSES };
    if (!InitCommonControlsEx(&controls)) return false;
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WindowProcedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    windowClass.lpszClassName = WindowClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    g_sink = std::make_shared<ViewerSink>();
    g_sinkId = Core::Logger::AddSink(g_sink);
    if (g_sinkId == 0) { g_sink.reset(); return false; }
    g_window = CreateWindowExW(WS_EX_TOOLWINDOW, WindowClassName, L"GPlatform — Log Viewer",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1180, 620,
        owner, nullptr, instance, nullptr);
    if (!g_window)
    {
        (void)Core::Logger::RemoveSink(g_sinkId);
        g_sinkId = 0;
        g_sink.reset();
        return false;
    }
    LayoutControls();
    ShowWindow(g_window, SW_SHOWNORMAL);
    UpdateWindow(g_window);
    return true;
}

void CloseLogViewerWindow() noexcept
{
    if (g_sinkId != 0)
    {
        (void)Core::Logger::RemoveSink(g_sinkId);
        g_sinkId = 0;
    }
    if (g_window) DestroyWindow(g_window);
    g_sink.reset();
}
}
