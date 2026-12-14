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

    ThemeChangeDispatcher dispatcher;
    unsigned int notifications = 0;
    dispatcher.Subscribe(root, [&](HWND target, const ThemeChangeSet&) {
        if (target != root || !IsWindow(target)) return;
        ++notifications;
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
    if (manager.Palette().accent != RGB(12, 34, 56) || notifications != 1)
    { DestroyWindow(root); return 8; }

    if (!session.Cancel() || session.IsActive()) { DestroyWindow(root); return 9; }
    if (manager.Palette().accent != originalAccent || notifications != 2)
    { DestroyWindow(root); return 10; }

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
