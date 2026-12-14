#include "GPlatform/Editor/Win32WidgetStylingAdapter.hpp"
#include <cstdlib>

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
    palette.textPrimary = RGB(240, 240, 240);
    adapter.RebuildResources(palette, metrics);

    WidgetStylePatch hover{}; hover.background = RGB(101, 111, 121);
    WidgetStylePatch disabled{}; disabled.background = RGB(8, 9, 10); disabled.foreground = RGB(20, 21, 22);
    if (!engine.SetStateStyle("adapter/button", WidgetVisualState::Hover, hover)) return 1;
    if (!engine.SetStateStyle("adapter/button", WidgetVisualState::Disabled, disabled)) return 2;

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
    if (custom.clrText != disabled.foreground || custom.clrTextBk != disabled.background) return 10;

    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);

    HWND root = CreateWindowExW(0, L"STATIC", L"adapter-test-root", WS_OVERLAPPED,
        0, 0, 180, 80, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!root) return 11;
    HWND button = CreateWindowExW(0, L"BUTTON", L"test", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, 0, 100, 30, root, reinterpret_cast<HMENU>(101), GetModuleHandleW(nullptr), nullptr);
    if (!button) { DestroyWindow(root); return 12; }
    adapter.ApplyToWindow(root, ResolveTestWidget);
    SendMessageW(button, WM_MOUSEMOVE, 0, 0);
    if (engine.GetState("adapter/button") != WidgetVisualState::Hover) { DestroyWindow(root); return 13; }
    SendMessageW(button, WM_LBUTTONDOWN, MK_LBUTTON, 0);
    if (engine.GetState("adapter/button") != WidgetVisualState::Pressed) { DestroyWindow(root); return 14; }
    SendMessageW(button, WM_ENABLE, FALSE, 0);
    if (engine.GetState("adapter/button") != WidgetVisualState::Disabled) { DestroyWindow(root); return 15; }
    DestroyWindow(root);
    return 0;
}
