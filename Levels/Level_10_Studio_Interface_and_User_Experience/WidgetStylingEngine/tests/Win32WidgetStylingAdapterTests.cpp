#include "GPlatform/Editor/Win32WidgetStylingAdapter.hpp"
#include <cstdlib>
#include <algorithm>

using namespace GPlatform::Editor;

namespace
{
    std::string ResolveTestWidget(HWND) noexcept { return "adapter/button"; }
}

int main()
{
    WidgetStylingEngine engine;
    Win32WidgetStylingAdapter adapter(engine);
    ThemePalette palette{};
    ThemeMetrics metrics{};
    palette.buttonBackground = RGB(12, 22, 32);
    palette.buttonHover = RGB(42, 52, 62);
    palette.buttonPressed = RGB(72, 82, 92);
    palette.accent = RGB(90, 100, 110);
    palette.error = RGB(190, 30, 40);
    palette.warning = RGB(200, 140, 20);
    palette.textPrimary = RGB(240, 240, 240);
    adapter.RebuildResources(palette, metrics);

    WidgetStylePatch hover{}; hover.background = RGB(101, 111, 121);
    WidgetStylePatch disabled{}; disabled.background = RGB(8, 9, 10); disabled.foreground = RGB(20, 21, 22);
    WidgetStylePatch selected{}; selected.background = RGB(31, 41, 51); selected.foreground = RGB(61, 71, 81);
    if (!engine.SetStateStyle("adapter/button", WidgetVisualState::Hover, hover)) return 1;
    if (!engine.SetStateStyle("adapter/button", WidgetVisualState::Disabled, disabled)) return 2;
    if (!engine.SetStateStyle("adapter/button", WidgetVisualState::Selected, selected)) return 16;
    WidgetStylePatch checked{}; checked.background = RGB(91, 92, 93);
    if (!engine.SetStateStyle("adapter/button", WidgetVisualState::Checked, checked)) return 29;

    HDC screen = GetDC(nullptr);
    if (!screen) return 3;
    HDC dc = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, 120, 50);
    ReleaseDC(nullptr, screen);
    if (!dc || !bitmap) { if (dc) DeleteDC(dc); if (bitmap) DeleteObject(bitmap); return 4; }
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap);

    DRAWITEMSTRUCT item{};
    item.CtlType = ODT_BUTTON;
    item.hwndItem = nullptr;
    item.hDC = dc;
    item.rcItem = RECT{0, 0, 120, 50};
    item.itemState = ODS_HOTLIGHT;
    if (!adapter.DrawItem(&item, ResolveTestWidget)) return 5;
    if (GetPixel(dc, 15, 25) != hover.background) return 6;

    item.itemState = ODS_DISABLED;
    if (!adapter.DrawItem(&item, ResolveTestWidget)) return 7;
    if (GetPixel(dc, 15, 25) != disabled.background) return 8;

    NMCUSTOMDRAW custom{};
    custom.hdr.code = NM_CUSTOMDRAW;
    custom.dwDrawStage = CDDS_ITEMPREPAINT;
    custom.uItemState = CDIS_DISABLED;
    custom.hdc = dc;
    if (adapter.HandleCustomDraw(&custom.hdr, ResolveTestWidget) != CDRF_DODEFAULT) return 9;
    if (GetTextColor(dc) != disabled.foreground || GetBkColor(dc) != disabled.background) return 10;
    HMENU menu = CreateMenu();
    if (!menu || !AppendMenuW(menu, MF_STRING, 501, L"Menu item")) return 26;
    DRAWITEMSTRUCT menuItem{};
    menuItem.CtlType = ODT_MENU; menuItem.hwndItem = reinterpret_cast<HWND>(menu); menuItem.hDC = dc;
    menuItem.rcItem = RECT{0, 0, 120, 30}; menuItem.itemID = 501; menuItem.itemState = ODS_SELECTED;
    if (!adapter.DrawItem(&menuItem, ResolveTestWidget)) { DestroyMenu(menu); return 27; }
    if (GetPixel(dc, 110, 15) != palette.selectionBackground) { DestroyMenu(menu); return 28; }
    DestroyMenu(menu);

    HWND root = CreateWindowExW(0, L"STATIC", L"adapter-test-root", WS_OVERLAPPED,
        0, 0, 180, 80, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!root) return 11;
    HWND button = CreateWindowExW(0, L"BUTTON", L"test", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
        0, 0, 100, 30, root, reinterpret_cast<HMENU>(101), GetModuleHandleW(nullptr), nullptr);
    if (!button) { DestroyWindow(root); return 12; }
    HWND list = CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
        0, 32, 120, 60, root, reinterpret_cast<HMENU>(102), GetModuleHandleW(nullptr), nullptr);
    HWND combo = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS,
        0, 95, 120, 80, root, reinterpret_cast<HMENU>(103), GetModuleHandleW(nullptr), nullptr);
    if (!list || !combo) { DestroyWindow(root); return 17; }
    SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"List row"));
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Combo row"));
    adapter.ApplyToWindow(root, ResolveTestWidget);
    DRAWITEMSTRUCT listItem{};
    listItem.CtlType = ODT_LISTBOX; listItem.hwndItem = list; listItem.hDC = dc;
    listItem.rcItem = RECT{0, 0, 120, 24}; listItem.itemID = 0; listItem.itemState = ODS_SELECTED;
    if (!adapter.DrawItem(&listItem, ResolveTestWidget)) { DestroyWindow(root); return 18; }
    if (GetPixel(dc, 110, 12) != selected.background) { DestroyWindow(root); return 19; }
    DRAWITEMSTRUCT comboItem = listItem;
    comboItem.CtlType = ODT_COMBOBOX; comboItem.hwndItem = combo;
    if (!adapter.DrawItem(&comboItem, ResolveTestWidget)) { DestroyWindow(root); return 20; }
    if (GetPixel(dc, 15, 12) != selected.background) { DestroyWindow(root); return 21; }
    SendMessageW(button, WM_MOUSEMOVE, 0, 0);
    if (engine.GetState("adapter/button") != WidgetVisualState::Hover) { DestroyWindow(root); return 13; }
    SendMessageW(button, WM_LBUTTONDOWN, MK_LBUTTON, 0);
    if (engine.GetState("adapter/button") != WidgetVisualState::Pressed) { DestroyWindow(root); return 14; }
    SendMessageW(button, WM_KEYDOWN, VK_SPACE, 0);
    if (engine.GetState("adapter/button") != WidgetVisualState::Pressed) { DestroyWindow(root); return 24; }
    SendMessageW(button, BM_SETCHECK, BST_CHECKED, 0);
    if (engine.GetState("adapter/button") != WidgetVisualState::Checked) { DestroyWindow(root); return 25; }
    SendMessageW(button, BM_SETCHECK, BST_CHECKED, 0);
    if (adapter.HandleColorMessage(WM_CTLCOLORBTN, reinterpret_cast<WPARAM>(dc),
        reinterpret_cast<LPARAM>(button), ResolveTestWidget) == nullptr) { DestroyWindow(root); return 30; }
    const WidgetVisualState semanticStates[] = { WidgetVisualState::Error, WidgetVisualState::Warning, WidgetVisualState::Loading,
        WidgetVisualState::Expanded, WidgetVisualState::Collapsed };
    for (std::size_t index = 0; index < std::size(semanticStates); ++index) {
        WidgetStylePatch semanticPatch{};
        semanticPatch.background = RGB(static_cast<BYTE>(120 + index), 80, 40);
        if (!engine.SetStateStyle("adapter/button", semanticStates[index], semanticPatch) ||
            !engine.SetState("adapter/button", semanticStates[index])) { DestroyWindow(root); return 31; }
        const auto resolvedState = engine.ResolveForState("adapter/button", ThemeWidgetStyle{}, semanticStates[index]);
        if (resolvedState.background != semanticPatch.background) { DestroyWindow(root); return 32; }
    }
    SendMessageW(button, WM_ENABLE, FALSE, 0);
    if (engine.GetState("adapter/button") != WidgetVisualState::Disabled) { DestroyWindow(root); return 15; }
    HBRUSH dynamicBrush = adapter.HandleColorMessage(WM_CTLCOLORSTATIC,
        reinterpret_cast<WPARAM>(dc), reinterpret_cast<LPARAM>(button), ResolveTestWidget);
    if (!dynamicBrush) { DestroyWindow(root); return 22; }
    RECT brushRect{0, 0, 20, 20};
    FillRect(dc, &brushRect, dynamicBrush);
    if (GetPixel(dc, 5, 5) != disabled.background) { DestroyWindow(root); return 23; }
    DestroyWindow(root);

    // Recreate the HWND tree and verify the adapter can attach/detach repeatedly.
    HWND recreatedRoot = CreateWindowExW(0, L"STATIC", L"adapter-recreated-root", WS_OVERLAPPED,
        0, 0, 180, 80, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!recreatedRoot) return 33;
    HWND recreatedButton = CreateWindowExW(0, L"BUTTON", L"recreated", WS_CHILD | WS_VISIBLE,
        0, 0, 100, 30, recreatedRoot, reinterpret_cast<HMENU>(104), GetModuleHandleW(nullptr), nullptr);
    if (!recreatedButton) { DestroyWindow(recreatedRoot); return 34; }
    adapter.ApplyToWindow(recreatedRoot, ResolveTestWidget);
    SendMessageW(recreatedButton, WM_MOUSEMOVE, 0, 0);
    if (engine.GetState("adapter/button") != WidgetVisualState::Hover) { DestroyWindow(recreatedRoot); return 35; }
    RECT suggested{0, 0, 200, 100};
    SendMessageW(recreatedRoot, WM_DPICHANGED, MAKELONG(120, 120), reinterpret_cast<LPARAM>(&suggested));
    if (!IsWindow(recreatedRoot) || !IsWindow(recreatedButton)) { DestroyWindow(recreatedRoot); return 36; }
    DestroyWindow(recreatedRoot);

    const DWORD gdiBeforeRebuild = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    for (int iteration = 0; iteration < 24; ++iteration)
        adapter.RebuildResources(palette, metrics);
    const DWORD gdiAfterRebuild = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    if (gdiBeforeRebuild != 0 && gdiAfterRebuild > gdiBeforeRebuild + 2) return 37;

    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return 0;
}
