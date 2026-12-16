#include "GPlatform/Editor/ThemePreviewSession.hpp"

#include <filesystem>
#include <array>
#include <system_error>
#include <thread>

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
    bool callbackOnUiThread = true;
    bool triggerReentrantPublish = false;
    const DWORD uiThreadId = GetCurrentThreadId();
    dispatcher.Subscribe(root, [&](HWND target, const ThemeChangeSet& changes) {
        if (target != root || !IsWindow(target)) return;
        callbackOnUiThread = callbackOnUiThread && GetCurrentThreadId() == uiThreadId;
        ++notifications;
        receivedCompleteSnapshot = changes.hasTokens && changes.replaceWidgetStylesAndStates &&
            changes.widgetStyles.contains("theme-preview-test-widget") &&
            changes.widgetStates.contains("theme-preview-test-widget");
        manager.ApplyToWindow(target);
        InvalidateRect(target, nullptr, FALSE);
        if (triggerReentrantPublish)
        {
            triggerReentrantPublish = false;
            dispatcher.Publish(changes);
        }
    });
    std::array<HWND, 3> lifecycleRoots{};
    std::array<unsigned int, 3> lifecycleNotifications{};
    for (std::size_t i = 0; i < lifecycleRoots.size(); ++i)
    {
        lifecycleRoots[i] = CreateWindowExW(0, L"STATIC", L"Theme lifecycle test",
            WS_OVERLAPPED, 0, 0, 160, 90, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!lifecycleRoots[i]) { DestroyWindow(root); return 26; }
        dispatcher.Subscribe(lifecycleRoots[i], [&, i](HWND target, const ThemeChangeSet&) {
            if (target == lifecycleRoots[i] && IsWindow(target)) ++lifecycleNotifications[i];
        });
    }
    if (dispatcher.SubscriberCount() != 4) { DestroyWindow(root); return 3; }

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

    // Worker-thread publication must be queued and delivered on the owning UI thread.
    ThemeChangeSet workerChanges;
    workerChanges.hasTokens = manager.ExportTokens(workerChanges.tokens);
    workerChanges.replaceWidgetStylesAndStates = true;
    workerChanges.widgetStyles = manager.WidgetStyles();
    workerChanges.widgetStates = manager.WidgetStateEntries();
    std::thread publisher([&dispatcher, &workerChanges] { dispatcher.Publish(workerChanges); });
    publisher.join();
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (notifications != 3 || !callbackOnUiThread ||
        lifecycleNotifications[0] != 1 || lifecycleNotifications[1] != 1 ||
        lifecycleNotifications[2] != 1)
    { DestroyWindow(root); return 21; }

    // Destroy one subscriber, then publish again. Its stale HWND must not be
    // called, while the other three windows continue receiving the update.
    DestroyWindow(lifecycleRoots[1]);
    if (dispatcher.SubscriberCount() != 3) { DestroyWindow(root); return 27; }
    std::thread secondPublisher([&dispatcher, &workerChanges] { dispatcher.Publish(workerChanges); });
    secondPublisher.join();
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (notifications != 4 || lifecycleNotifications[0] != 2 ||
        lifecycleNotifications[1] != 1 || lifecycleNotifications[2] != 2)
    { DestroyWindow(root); return 28; }

    // Reentrant publication is queued until the current subscriber pass ends.
    triggerReentrantPublish = true;
    dispatcher.Publish(workerChanges);
    if (notifications != 6 || lifecycleNotifications[0] != 4 ||
        lifecycleNotifications[1] != 1 || lifecycleNotifications[2] != 4)
    { DestroyWindow(root); return 29; }

    // Force a failure after the base-style registry has been cleared. The
    // session must restore the exact prior style/state snapshot and publish it.
    if (!session.Begin()) { DestroyWindow(root); return 22; }
    ThemeChangeSet failingPreview;
    failingPreview.replaceWidgetStylesAndStates = true;
    failingPreview.widgetStyles = manager.WidgetStyles();
    failingPreview.widgetStates = manager.WidgetStateEntries();
    failingPreview.widgetStyles.at("theme-preview-test-widget").width = 9000;
    if (session.ApplyPreview(failingPreview)) { DestroyWindow(root); return 23; }
    const auto* afterFailedApply = manager.FindWidgetStyle("theme-preview-test-widget");
    const auto afterFailedStates = manager.WidgetStateEntries();
    if (!afterFailedApply || afterFailedApply->width != originalStyle.width ||
        !afterFailedStates.contains("theme-preview-test-widget") ||
        afterFailedStates.at("theme-preview-test-widget").styles[static_cast<std::size_t>(WidgetVisualState::Hover)].background != originalPatch.background ||
        notifications != 7)
    { DestroyWindow(root); return 24; }
    if (!session.Cancel()) { DestroyWindow(root); return 25; }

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

    for (std::size_t i : {0u, 2u})
        if (lifecycleRoots[i] && IsWindow(lifecycleRoots[i])) DestroyWindow(lifecycleRoots[i]);
    DestroyWindow(root);
    manager.ClearRootIdentity(root);
    if (dispatcher.SubscriberCount() != 0) return 15;

    std::error_code error;
    std::filesystem::remove(savePath, error);
    return 0;
}
