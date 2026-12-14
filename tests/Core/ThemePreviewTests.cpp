#include "GPlatform/Editor/ThemePreviewSession.hpp"

#include <filesystem>
#include <system_error>

int main()
{
    using namespace GPlatform::Editor;
    auto& manager = ThemeManager::Instance();
    manager.Reset();

    HWND root = CreateWindowExW(0, L"STATIC", L"Live theme preview test",
        WS_OVERLAPPED, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!root) return 1;
    if (!manager.SetRootIdentity(root, "gplatform.theme-preview-test"))
    {
        DestroyWindow(root);
        return 2;
    }

    ThemeWidgetStyle originalStyle;
    originalStyle.background = RGB(21, 31, 41);
    originalStyle.foreground = RGB(230, 231, 232);
    originalStyle.width = 240;
    originalStyle.fontFace = L"Segoe UI";
    if (!manager.SetWidgetStyle("theme-preview-test-widget", originalStyle))
    { DestroyWindow(root); return 17; }
    WidgetStylePatch originalPatch;
    originalPatch.background = RGB(51, 61, 71);
    if (!manager.SetWidgetStateStyle("theme-preview-test-widget", WidgetVisualState::Hover, originalPatch) ||
        !manager.SetWidgetState("theme-preview-test-widget", WidgetVisualState::Hover))
    { DestroyWindow(root); return 18; }

    ThemeChangeDispatcher dispatcher;
    unsigned int notifications = 0;
    bool receivedCompleteSnapshot = false;
    dispatcher.Subscribe(root, [&](HWND target, const ThemeChangeSet& changes) {
        if (target != root || !IsWindow(target)) return;
        ++notifications;
        receivedCompleteSnapshot = changes.hasTokens && changes.replaceWidgetStylesAndStates &&
            changes.widgetStyles.contains("theme-preview-test-widget") &&
            changes.widgetStates.contains("theme-preview-test-widget");
        manager.ApplyToWindow(target);
        InvalidateRect(target, nullptr, FALSE);
    });
    if (dispatcher.SubscriberCount() != 1) { DestroyWindow(root); return 3; }

    const COLORREF originalAccent = manager.Palette().accent;
    ThemePreviewSession session(manager, dispatcher);
    const auto savePath = std::filesystem::temp_directory_path() / L"GPlatformLiveThemePreviewTests.gtheme";
    session.SetCommitPath(savePath);
    if (!session.Begin() || !session.IsActive()) { DestroyWindow(root); return 4; }
    ThemePreviewSession conflictingSession(manager, dispatcher);
    if (conflictingSession.Begin()) { DestroyWindow(root); return 16; }

    ThemeChangeSet invalid;
    invalid.hasTokens = true;
    if (session.ApplyPreview(invalid)) { DestroyWindow(root); return 5; }

    ThemeChangeSet preview;
    preview.hasTokens = manager.ExportTokens(preview.tokens);
    if (!preview.hasTokens || !preview.tokens.SetColor("color.accent", RGB(12, 34, 56)))
    { DestroyWindow(root); return 6; }
    if (!session.ApplyPreview(preview)) { DestroyWindow(root); return 7; }
    if (manager.Palette().accent != RGB(12, 34, 56) || notifications != 1 ||
        !receivedCompleteSnapshot)
    { DestroyWindow(root); return 8; }

    if (!session.Cancel() || session.IsActive()) { DestroyWindow(root); return 9; }
    const auto* restoredStyle = manager.FindWidgetStyle("theme-preview-test-widget");
    const auto restoredStates = manager.WidgetStateEntries();
    if (manager.Palette().accent != originalAccent || notifications != 2 ||
        !restoredStyle || restoredStyle->width != originalStyle.width ||
        !restoredStates.contains("theme-preview-test-widget") ||
        restoredStates.at("theme-preview-test-widget").active != WidgetVisualState::Hover ||
        restoredStates.at("theme-preview-test-widget").styles[static_cast<std::size_t>(WidgetVisualState::Hover)].background != originalPatch.background)
    { DestroyWindow(root); return 10; }

    // A widget-style/state preview is also rolled back as a complete transaction.
    if (!session.Begin()) { DestroyWindow(root); return 19; }
    ThemeChangeSet widgetPreview;
    widgetPreview.replaceWidgetStylesAndStates = true;
    widgetPreview.widgetStyles = manager.WidgetStyles();
    widgetPreview.widgetStates = manager.WidgetStateEntries();
    widgetPreview.widgetStyles.at("theme-preview-test-widget").width = 444;
    widgetPreview.widgetStates.at("theme-preview-test-widget").styles[static_cast<std::size_t>(WidgetVisualState::Hover)].background = RGB(90, 80, 70);
    if (!session.ApplyPreview(widgetPreview) ||
        manager.FindWidgetStyle("theme-preview-test-widget")->width != 444 ||
        !session.Cancel() ||
        manager.FindWidgetStyle("theme-preview-test-widget")->width != originalStyle.width ||
        manager.WidgetStateEntries().at("theme-preview-test-widget").styles[static_cast<std::size_t>(WidgetVisualState::Hover)].background != originalPatch.background)
    { DestroyWindow(root); return 20; }

    if (!session.Begin()) { DestroyWindow(root); return 11; }
    preview.tokens = ThemeTokenRegistry{};
    if (!manager.ExportTokens(preview.tokens) ||
        !preview.tokens.SetColor("color.accent", RGB(91, 72, 53)) ||
        !session.ApplyPreview(preview))
    { DestroyWindow(root); return 12; }
    if (!session.Commit() || session.IsActive()) { DestroyWindow(root); return 13; }

    manager.Reset();
    if (!manager.Load(savePath) || manager.Palette().accent != RGB(91, 72, 53))
    { DestroyWindow(root); return 14; }

    DestroyWindow(root);
    manager.ClearRootIdentity(root);
    if (dispatcher.SubscriberCount() != 0) return 15;

    std::error_code error;
    std::filesystem::remove(savePath, error);
    return 0;
}
