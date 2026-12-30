#include "GPlatform/Editor/Theme.hpp"
#include "GPlatform/Editor/ThemeTokens.hpp"

#include <array>
#include <filesystem>
#include <fstream>
#include <string>
#include <windows.h>

int main()
{
    const auto root = std::filesystem::temp_directory_path() / L"GPlatformThemeTests";
    std::error_code error;
    std::filesystem::create_directories(root, error);
    if (error) return 1;
    const auto path = root / L"theme.cfg";
    {
        std::ofstream output(path, std::ios::trunc);
        if (!output) return 2;
        output << "theme_version=1\n";
        output << "window=00112233\n";
        output << "panel=00223344\n";
        output << "accent=0000A0FF\n";
        output << "margin=14\n";
        output << "hierarchy_width=310\n";
        output << "inspector_width=340\n";
        output << "timeline_ruler_height=36\n";
        output << "timeline_track_height=48\n";
        output << "timeline_label_width=180\n";
        output << "button_corner_radius=9\n";
        output << "border_thickness=2\n";
    }

    auto& theme = GPlatform::Editor::ThemeManager::Instance();
    if (!theme.Load(path)) return 3;
    if (theme.Palette().windowBackground != static_cast<COLORREF>(0x00112233)) return 4;
    if (theme.Palette().panelBackground != static_cast<COLORREF>(0x00223344)) return 5;
    if (theme.Palette().accent != static_cast<COLORREF>(0x0000A0FF)) return 6;
    if (theme.Metrics().margin != 14 || theme.Metrics().hierarchyWidth != 310 ||
        theme.Metrics().inspectorWidth != 340 || theme.Metrics().timelineRulerHeight != 36 ||
        theme.Metrics().timelineTrackHeight != 48 || theme.Metrics().timelineLabelWidth != 180 ||
        theme.Metrics().buttonCornerRadius != 9 ||
        theme.Metrics().borderThickness != 2) return 7;

    GPlatform::Editor::ThemeTokenRegistry exportedTokens;
    if (!theme.ExportTokens(exportedTokens) || !exportedTokens.Validate()) return 53;
    if (!exportedTokens.SetColor("color.accent", RGB(1, 2, 3)) ||
        !exportedTokens.SetMetric("metric.margin", 16) ||
        !theme.ImportTokens(exportedTokens)) return 54;
    if (theme.Palette().accent != RGB(1, 2, 3) || theme.Metrics().margin != 16) return 55;
    if (!exportedTokens.SetColor("color.accent", RGB(0, 160, 255)) ||
        !exportedTokens.SetMetric("metric.margin", 14) ||
        !theme.ImportTokens(exportedTokens)) return 56;
    GPlatform::Editor::ThemeWidgetStyle widgetStyle{};
    widgetStyle.background = RGB(12, 34, 56);
    widgetStyle.foreground = RGB(240, 241, 242);
    widgetStyle.border = RGB(70, 80, 90);
    widgetStyle.hover = RGB(30, 60, 90);
    widgetStyle.pressed = RGB(10, 40, 70);
    widgetStyle.borderThickness = 3;
    widgetStyle.cornerRadius = 11;
    widgetStyle.fontPoints = 13;
    widgetStyle.fontWeight = FW_BOLD;
    widgetStyle.width = 188;
    widgetStyle.height = 36;
    widgetStyle.fontFace = L"Arial";
    widgetStyle.enabled = false;
    widgetStyle.visible = true;
    if (!theme.SetWidgetStyle("test.widget.4201", widgetStyle)) return 8;
    if (!theme.Save(path)) return 14;

    theme.Reset();
    if (!theme.Load(path)) return 9;
    const auto* restoredStyle = theme.FindWidgetStyle("test.widget.4201");
    if (!restoredStyle || restoredStyle->background != RGB(12, 34, 56) ||
        restoredStyle->foreground != RGB(240, 241, 242) || restoredStyle->border != RGB(70, 80, 90) ||
        restoredStyle->hover != RGB(30, 60, 90) || restoredStyle->pressed != RGB(10, 40, 70) ||
        restoredStyle->borderThickness != 3 || restoredStyle->cornerRadius != 11 ||
        restoredStyle->fontPoints != 13 || restoredStyle->fontWeight != FW_BOLD ||
        restoredStyle->width != 188 || restoredStyle->height != 36 ||
        restoredStyle->fontFace != L"Arial" || restoredStyle->enabled || !restoredStyle->visible) return 15;
    // State-specific patches must survive a full theme save/reset/load cycle.
    const std::array<GPlatform::Editor::WidgetVisualState, 12> persistedStates{{
        GPlatform::Editor::WidgetVisualState::Normal, GPlatform::Editor::WidgetVisualState::Hover, GPlatform::Editor::WidgetVisualState::Pressed,
        GPlatform::Editor::WidgetVisualState::Focus, GPlatform::Editor::WidgetVisualState::Selected, GPlatform::Editor::WidgetVisualState::Disabled,
        GPlatform::Editor::WidgetVisualState::Checked, GPlatform::Editor::WidgetVisualState::Expanded, GPlatform::Editor::WidgetVisualState::Collapsed,
        GPlatform::Editor::WidgetVisualState::Error, GPlatform::Editor::WidgetVisualState::Warning, GPlatform::Editor::WidgetVisualState::Loading
    }};
    for (std::size_t i = 0; i < persistedStates.size(); ++i)
    {
        GPlatform::Editor::WidgetStylePatch patch{};
        patch.background = RGB(static_cast<BYTE>(10 + i), static_cast<BYTE>(20 + i), static_cast<BYTE>(30 + i));
        patch.foreground = RGB(static_cast<BYTE>(40 + i), static_cast<BYTE>(50 + i), static_cast<BYTE>(60 + i));
        patch.border = RGB(static_cast<BYTE>(70 + i), static_cast<BYTE>(80 + i), static_cast<BYTE>(90 + i));
        patch.borderThickness = static_cast<int>(i % 4);
        patch.cornerRadius = static_cast<int>(i + 2);
        if (!theme.SetWidgetStateStyle("test.widget.4201", persistedStates[i], patch)) return 57;
    }
    // A state patch is independently removable and must not erase another state's data.
    if (!theme.RemoveWidgetStateStyle("test.widget.4201", GPlatform::Editor::WidgetVisualState::Normal) ||
        theme.FindWidgetStateStyle("test.widget.4201", GPlatform::Editor::WidgetVisualState::Normal) != nullptr ||
        theme.FindWidgetStateStyle("test.widget.4201", GPlatform::Editor::WidgetVisualState::Hover) == nullptr) return 58;
    if (!theme.Save(path)) return 59;
    theme.Reset();
    if (!theme.Load(path)) return 60;
    for (std::size_t i = 1; i < persistedStates.size(); ++i)
    {
        const auto* patch = theme.FindWidgetStateStyle("test.widget.4201", persistedStates[i]);
        if (!patch ||
            patch->background != RGB(static_cast<BYTE>(10 + i), static_cast<BYTE>(20 + i), static_cast<BYTE>(30 + i)) ||
            patch->foreground != RGB(static_cast<BYTE>(40 + i), static_cast<BYTE>(50 + i), static_cast<BYTE>(60 + i)) ||
            patch->border != RGB(static_cast<BYTE>(70 + i), static_cast<BYTE>(80 + i), static_cast<BYTE>(90 + i)) ||
            patch->borderThickness != static_cast<int>(i % 4) ||
            patch->cornerRadius != static_cast<int>(i + 2)) return 61;
    }
    if (theme.FindWidgetStateStyle("test.widget.4201", GPlatform::Editor::WidgetVisualState::Normal)) return 62;
    // State styles are additive to legacy theme files; old files without these keys still load.
    auto invalidStyle = widgetStyle;
    invalidStyle.width = 9000;
    if (theme.SetWidgetStyle("test.widget.4202", invalidStyle)) return 16;
    if (!theme.RemoveWidgetStyle("test.widget.4201") || theme.FindWidgetStyle("test.widget.4201") != nullptr) return 17;
    if (theme.Palette().windowBackground != static_cast<COLORREF>(0x00112233) ||
        theme.Metrics().margin != 14 || theme.Metrics().timelineTrackHeight != 48 ||
        theme.Metrics().timelineLabelWidth != 180 ||
        theme.Metrics().buttonCornerRadius != 9 || theme.Metrics().borderThickness != 2) return 10;

    {
        std::ofstream output(path, std::ios::trunc);
        if (!output) return 11;
        output << "margin=1\n";
    }
    if (theme.Load(path)) return 12;

    // Preserve v1 numeric widget entries without guessing which colliding control they belonged to.
    const auto legacyPath = root / L"legacy-theme.cfg";
    {
        std::ofstream output(legacyPath, std::ios::trunc);
        if (!output) return 29;
        output << "theme_version=1\nwidget.123456.background=00030201\n";
    }
    if (!theme.Load(legacyPath)) return 30;
    const auto* legacyStyle = theme.FindWidgetStyle("legacy:123456");
    if (!legacyStyle || legacyStyle->background != RGB(1, 2, 3)) return 31;
    if (!theme.Save(legacyPath)) return 32;
    theme.Reset();
    if (!theme.Load(legacyPath) || !theme.FindWidgetStyle("legacy:123456")) return 33;

    // Same native IDs in distinct roots and parent paths must resolve to independent styles.
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW testClass{}; testClass.lpfnWndProc = DefWindowProcW;
    testClass.hInstance = instance; testClass.lpszClassName = L"GPlatform.Theme.IdentityTest";
    RegisterClassW(&testClass);
    HWND rootA = CreateWindowW(testClass.lpszClassName, L"A", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, instance, nullptr);
    HWND rootB = CreateWindowW(testClass.lpszClassName, L"B", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, instance, nullptr);
    if (!rootA || !rootB) return 18;
    auto& themeManager = GPlatform::Editor::ThemeManager::Instance();
    if (!themeManager.SetRootIdentity(rootA, "test.root.a") || !themeManager.SetRootIdentity(rootB, "test.root.b")) return 24;
    if (themeManager.SetRootIdentity(rootB, "test.root.a")) return 28;
    HWND parentA = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 80, 80, rootA, reinterpret_cast<HMENU>(static_cast<INT_PTR>(101)), instance, nullptr);
    HWND parentB = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 80, 80, rootB, reinterpret_cast<HMENU>(static_cast<INT_PTR>(101)), instance, nullptr);
    HWND childA = CreateWindowW(L"EDIT", L"", WS_CHILD, 0, 0, 40, 20, parentA, reinterpret_cast<HMENU>(static_cast<INT_PTR>(77)), instance, nullptr);
    HWND childB = CreateWindowW(L"EDIT", L"", WS_CHILD, 0, 0, 40, 20, parentB, reinterpret_cast<HMENU>(static_cast<INT_PTR>(77)), instance, nullptr);
    HWND childNested = CreateWindowW(L"EDIT", L"", WS_CHILD, 0, 0, 40, 20, rootA, reinterpret_cast<HMENU>(static_cast<INT_PTR>(77)), instance, nullptr);
    if (!parentA || !parentB || !childA || !childB || !childNested) return 19;
    const auto keyA = GPlatform::Editor::ThemeManager::BuildWidgetKey(childA);
    const auto keyB = GPlatform::Editor::ThemeManager::BuildWidgetKey(childB);
    const auto keyNested = GPlatform::Editor::ThemeManager::BuildWidgetKey(childNested);
    if (keyA.empty() || keyB.empty() || keyNested.empty() || keyA == keyB || keyA == keyNested || keyB == keyNested) return 20;
    GPlatform::Editor::ThemeWidgetStyle isolated{}; isolated.background = RGB(1, 2, 3);
    if (!theme.SetWidgetStyle(keyA, isolated) || !theme.FindWidgetStyle(keyA) ||
        theme.FindWidgetStyle(keyB) || theme.FindWidgetStyle(keyNested)) return 21;
    if (!theme.Save(path)) return 22;
    theme.Reset();
    if (!theme.Load(path) || !theme.FindWidgetStyle(keyA) ||
        theme.FindWidgetStyle(keyB) || theme.FindWidgetStyle(keyNested)) return 23;
    themeManager.ClearRootIdentity(rootA); themeManager.ClearRootIdentity(rootB);
    DestroyWindow(rootA); DestroyWindow(rootB);
    HWND rootRecreated = CreateWindowW(testClass.lpszClassName, L"A2", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, instance, nullptr);
    if (!rootRecreated || !themeManager.SetRootIdentity(rootRecreated, "test.root.a")) return 25;
    HWND parentRecreated = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 80, 80, rootRecreated,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(101)), instance, nullptr);
    HWND childRecreated = CreateWindowW(L"EDIT", L"", WS_CHILD, 0, 0, 40, 20, parentRecreated,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(77)), instance, nullptr);
    if (!parentRecreated || !childRecreated) return 26;
    const auto recreatedKey = GPlatform::Editor::ThemeManager::BuildWidgetKey(childRecreated);
    if (recreatedKey != keyA || !theme.FindWidgetStyle(recreatedKey)) return 27;
    themeManager.ClearRootIdentity(rootRecreated);
    DestroyWindow(rootRecreated);

    // Tree registration assigns stable, inspectable identities to every ordinary child control.
    HWND bulkRoot = CreateWindowW(testClass.lpszClassName, L"Bulk", WS_POPUP, 0, 0, 120, 100, nullptr, nullptr, instance, nullptr);
    if (!bulkRoot || !themeManager.SetRootIdentity(bulkRoot, "test.root.bulk")) return 42;
    HWND bulkOne = CreateWindowW(L"BUTTON", L"One", WS_CHILD, 0, 0, 40, 20, bulkRoot,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(501)), instance, nullptr);
    HWND bulkTwo = CreateWindowW(L"BUTTON", L"Two", WS_CHILD, 0, 0, 40, 20, bulkRoot,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(502)), instance, nullptr);
    if (!bulkOne || !bulkTwo || themeManager.RegisterWidgetTreeLogicalIdentities(bulkRoot) != 2) return 43;
    const auto bulkIdentityOne = themeManager.GetWidgetLogicalIdentity(bulkOne);
    const auto bulkIdentityTwo = themeManager.GetWidgetLogicalIdentity(bulkTwo);
    const auto bulkKeyOne = themeManager.BuildWidgetKey(bulkOne);
    const auto bulkKeyTwo = themeManager.BuildWidgetKey(bulkTwo);
    if (bulkIdentityOne.empty() || bulkIdentityTwo.empty() || bulkIdentityOne == bulkIdentityTwo ||
        bulkKeyOne.empty() || bulkKeyTwo.empty() || bulkKeyOne == bulkKeyTwo) return 44;
    GPlatform::Editor::ThemeWidgetStyle bulkStyleOne{}; bulkStyleOne.background = RGB(11, 22, 33);
    GPlatform::Editor::ThemeWidgetStyle bulkStyleTwo{}; bulkStyleTwo.background = RGB(44, 55, 66);
    if (!theme.SetWidgetStyle(bulkKeyOne, bulkStyleOne) || !theme.SetWidgetStyle(bulkKeyTwo, bulkStyleTwo)) return 45;
    const auto* bulkRestoredOne = theme.FindWidgetStyle(bulkKeyOne);
    const auto* bulkRestoredTwo = theme.FindWidgetStyle(bulkKeyTwo);
    if (!bulkRestoredOne || !bulkRestoredTwo ||
        bulkRestoredOne->background != RGB(11, 22, 33) || bulkRestoredTwo->background != RGB(44, 55, 66)) return 46;
    if (!themeManager.SetWidgetLogicalIdentity(bulkOne, "persistent.action.one")) return 47;
    const auto persistentKeyOne = themeManager.BuildWidgetKey(bulkOne);
    if (persistentKeyOne.empty() || persistentKeyOne == bulkKeyOne ||
        !theme.RemoveWidgetStyle(bulkKeyOne) || !theme.SetWidgetStyle(persistentKeyOne, bulkStyleOne) ||
        !theme.Save(path)) return 48;
    themeManager.ClearRootIdentity(bulkRoot);
    DestroyWindow(bulkRoot);
    theme.Reset();
    if (!theme.Load(path)) return 49;
    HWND bulkRootAgain = CreateWindowW(testClass.lpszClassName, L"Bulk recreated", WS_POPUP, 0, 0, 120, 100, nullptr, nullptr, instance, nullptr);
    if (!bulkRootAgain || !themeManager.SetRootIdentity(bulkRootAgain, "test.root.bulk")) return 50;
    // Recreate in reverse order: distinct control IDs must preserve each identity and style.
    HWND bulkTwoAgain = CreateWindowW(L"BUTTON", L"Two", WS_CHILD, 0, 0, 40, 20, bulkRootAgain,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(502)), instance, nullptr);
    HWND bulkOneAgain = CreateWindowW(L"BUTTON", L"One", WS_CHILD, 0, 0, 40, 20, bulkRootAgain,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(501)), instance, nullptr);
    if (!bulkOneAgain || !bulkTwoAgain || themeManager.RegisterWidgetTreeLogicalIdentities(bulkRootAgain) != 2) return 51;
    const auto persistentKeyOneAgain = themeManager.BuildWidgetKey(bulkOneAgain);
    const auto persistentKeyTwoAgain = themeManager.BuildWidgetKey(bulkTwoAgain);
    const auto* persistentStyleOne = theme.FindWidgetStyle(persistentKeyOneAgain);
    const auto* persistentStyleTwo = theme.FindWidgetStyle(persistentKeyTwoAgain);
    if (themeManager.GetWidgetLogicalIdentity(bulkOneAgain) != "persistent.action.one" ||
        persistentKeyOneAgain != persistentKeyOne || !persistentStyleOne ||
        persistentStyleOne->background != RGB(11, 22, 33) ||
        !persistentStyleTwo || persistentStyleTwo->background != RGB(44, 55, 66)) return 52;
    themeManager.ClearRootIdentity(bulkRootAgain);
    DestroyWindow(bulkRootAgain);

    // Explicit logical IDs survive sibling reordering and complete HWND tree recreation.
    HWND stableRoot = CreateWindowW(testClass.lpszClassName, L"Stable", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, instance, nullptr);
    if (!stableRoot || !themeManager.SetRootIdentity(stableRoot, "test.root.stable")) return 34;
    HWND stableParent = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 80, 80, stableRoot,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(200)), instance, nullptr);
    HWND saveFirst = CreateWindowW(L"BUTTON", L"Save", WS_CHILD, 0, 0, 40, 20, stableParent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(300)), instance, nullptr);
    HWND openSecond = CreateWindowW(L"BUTTON", L"Open", WS_CHILD, 0, 0, 40, 20, stableParent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(300)), instance, nullptr);
    if (!stableParent || !saveFirst || !openSecond ||
        !themeManager.SetWidgetLogicalIdentity(stableParent, "layout.main") ||
        !themeManager.SetWidgetLogicalIdentity(saveFirst, "action.save") ||
        !themeManager.SetWidgetLogicalIdentity(openSecond, "action.open")) return 35;
    if (themeManager.SetWidgetLogicalIdentity(openSecond, "action.save")) return 36;
    const auto saveKey = themeManager.BuildWidgetKey(saveFirst);
    const auto openKey = themeManager.BuildWidgetKey(openSecond);
    if (saveKey.empty() || openKey.empty() || saveKey == openKey) return 37;
    GPlatform::Editor::ThemeWidgetStyle saveStyle{}; saveStyle.background = RGB(9, 19, 29);
    GPlatform::Editor::ThemeWidgetStyle openStyle{}; openStyle.background = RGB(39, 49, 59);
    if (!theme.SetWidgetStyle(saveKey, saveStyle) || !theme.SetWidgetStyle(openKey, openStyle)) return 38;

    themeManager.ClearRootIdentity(stableRoot);
    DestroyWindow(stableRoot);
    HWND stableRootAgain = CreateWindowW(testClass.lpszClassName, L"Stable recreated", WS_POPUP,
        0, 0, 100, 100, nullptr, nullptr, instance, nullptr);
    if (!stableRootAgain || !themeManager.SetRootIdentity(stableRootAgain, "test.root.stable")) return 39;
    HWND stableParentAgain = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 80, 80, stableRootAgain,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(200)), instance, nullptr);
    // Reverse creation order to prove sibling ordinals no longer affect explicitly named widgets.
    HWND openRecreated = CreateWindowW(L"BUTTON", L"Open", WS_CHILD, 0, 0, 40, 20, stableParentAgain,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(300)), instance, nullptr);
    HWND saveRecreated = CreateWindowW(L"BUTTON", L"Save", WS_CHILD, 0, 0, 40, 20, stableParentAgain,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(300)), instance, nullptr);
    if (!stableParentAgain || !openRecreated || !saveRecreated ||
        themeManager.RegisterWidgetTreeLogicalIdentities(stableRootAgain) != 3) return 40;
    const auto saveKeyAgain = themeManager.BuildWidgetKey(saveRecreated);
    const auto openKeyAgain = themeManager.BuildWidgetKey(openRecreated);
    const auto* saveStyleAgain = theme.FindWidgetStyle(saveKeyAgain);
    const auto* openStyleAgain = theme.FindWidgetStyle(openKeyAgain);
    if (saveKeyAgain != saveKey || openKeyAgain != openKey ||
        !saveStyleAgain || saveStyleAgain->background != RGB(9, 19, 29) ||
        !openStyleAgain || openStyleAgain->background != RGB(39, 49, 59)) return 41;
    themeManager.ClearRootIdentity(stableRootAgain);
    DestroyWindow(stableRootAgain);

    std::filesystem::remove_all(root, error);
    return error ? 13 : 0;
}
