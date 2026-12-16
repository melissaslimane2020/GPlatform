#include "GPlatform/Editor/ThemeDesignerModel.hpp"
#include "GPlatform/Editor/ThemeDesigner.hpp"

#include <filesystem>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>

int main()
{
    using namespace GPlatform::Editor;
    const auto path = std::filesystem::temp_directory_path() / L"GPlatformThemeDesignerTests.cfg";
    auto& manager = ThemeManager::Instance();
    manager.Reset();
    if (!manager.Save(path)) return 1;
    std::ifstream savedInput(path, std::ios::binary);
    const std::string savedBytes((std::istreambuf_iterator<char>(savedInput)), std::istreambuf_iterator<char>());

    ThemeDesignerModel model(manager);
    if (!model.Load(path)) return 2;
    // Exercise real HWND geometry scaling across a 96 -> 144 -> 96 DPI transition.
    HWND dpiParent = CreateWindowExW(0, L"STATIC", L"dpi-parent", WS_OVERLAPPED,
        0, 0, 300, 200, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!dpiParent) return 49;
    HWND dpiChild = CreateWindowExW(0, L"STATIC", L"dpi-child", WS_CHILD | WS_VISIBLE,
        10, 20, 100, 40, dpiParent, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!dpiChild) { DestroyWindow(dpiParent); return 50; }
    if (!ThemeDesigner::ScaleChildWindowsForDpi(dpiParent, 96, 144)) { DestroyWindow(dpiParent); return 51; }
    RECT dpiRect{};
    GetWindowRect(dpiChild, &dpiRect);
    MapWindowPoints(HWND_DESKTOP, dpiParent, reinterpret_cast<POINT*>(&dpiRect), 2);
    if (dpiRect.left != 15 || dpiRect.top != 30 || dpiRect.right - dpiRect.left != 150 ||
        dpiRect.bottom - dpiRect.top != 60) { DestroyWindow(dpiParent); return 52; }
    if (!ThemeDesigner::ScaleChildWindowsForDpi(dpiParent, 144, 96)) { DestroyWindow(dpiParent); return 53; }
    GetWindowRect(dpiChild, &dpiRect);
    MapWindowPoints(HWND_DESKTOP, dpiParent, reinterpret_cast<POINT*>(&dpiRect), 2);
    if (dpiRect.left != 10 || dpiRect.top != 20 || dpiRect.right - dpiRect.left != 100 ||
        dpiRect.bottom - dpiRect.top != 40) { DestroyWindow(dpiParent); return 54; }
    DestroyWindow(dpiParent);

    // The native preview uses the same HWND adapter path but an isolated stable key.
    HWND previewRoot = CreateWindowExW(0, L"STATIC", L"theme-preview-test-root", WS_OVERLAPPED,
        0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!previewRoot) return 60;
    if (!manager.SetRootIdentity(previewRoot, "GPlatformThemeDesignerPreviewTestRoot")) {
        DestroyWindow(previewRoot); return 61;
    }
    HWND previewButton = CreateWindowExW(0, L"BUTTON", L"Native preview", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        12, 12, 180, 36, previewRoot, reinterpret_cast<HMENU>(601), GetModuleHandleW(nullptr), nullptr);
    if (!previewButton) { manager.ClearRootIdentity(previewRoot); DestroyWindow(previewRoot); return 62; }
    if (!manager.SetWidgetLogicalIdentity(previewButton, "native-preview")) {
        DestroyWindow(previewRoot); manager.ClearRootIdentity(previewRoot); return 63;
    }
    const auto previewKey = ThemeManager::BuildWidgetKey(previewButton);
    ThemeWidgetStyle previewStyle{}; previewStyle.background = RGB(17, 27, 37);
    if (previewKey.empty() || !manager.SetWidgetStyle(previewKey, previewStyle)) {
        DestroyWindow(previewRoot); manager.ClearRootIdentity(previewRoot); return 64;
    }
    manager.ApplyToWindow(previewRoot);
    if ((GetWindowLongPtrW(previewButton, GWL_STYLE) & BS_TYPEMASK) != BS_OWNERDRAW ||
        !manager.FindWidgetStyle(previewKey) ||
        manager.FindWidgetStyle(previewKey)->background != RGB(17, 27, 37)) {
        DestroyWindow(previewRoot); manager.ClearRootIdentity(previewRoot);
        (void)manager.RemoveWidgetStyle(previewKey); return 65;
    }
    DestroyWindow(previewRoot);
    manager.ClearRootIdentity(previewRoot);
    (void)manager.RemoveWidgetStyle(previewKey);

    ThemeTokenRegistry enumeratedRegistry;
    if (!enumeratedRegistry.Import(ThemePalette{}, ThemeMetrics{})) return 47;
    const auto registeredKeys = enumeratedRegistry.Keys();
    if (registeredKeys.size() != enumeratedRegistry.Size() || registeredKeys.size() !=
        ThemeTokenRegistry::ColorTokenCount() + ThemeTokenRegistry::MetricTokenCount()) return 48;
    const auto originalTimelineBackground = manager.Palette().timelineBackground;
    const auto timelineTokens = model.Tokens(ThemeDesignerCategory::Timeline);
    if (timelineTokens.empty()) return 55;
    const auto timelineBackgroundToken = std::find_if(timelineTokens.begin(), timelineTokens.end(),
        [](const ThemeDesignerToken& token) { return token.key == "color.timeline.background"; });
    if (timelineBackgroundToken == timelineTokens.end()) return 56;
    if (!model.UpdateToken("color.timeline.background", ThemeDesignerValue{RGB(13, 17, 23)})) return 57;
    if (manager.Palette().timelineBackground != RGB(13, 17, 23)) return 58;
    if (!model.Undo() || manager.Palette().timelineBackground != originalTimelineBackground) return 59;
    const auto original = manager.Palette().accent;
    if (!model.UpdateToken("color.accent", ThemeDesignerValue{RGB(12, 34, 56)})) return 3;
    if (manager.Palette().accent != RGB(12, 34, 56) || !model.HasUnsavedChanges()) return 4;
    if (!model.Undo() || manager.Palette().accent != original) return 5;
    if (!model.Redo()) return 6;
    if (manager.Palette().accent != RGB(12, 34, 56)) return 7;

    const bool hadUndoBeforeInvalid = model.CanUndo();
    if (model.UpdateToken("metric.margin", ThemeDesignerValue{999})) return 8;
    if (model.UpdateToken("color.accent", ThemeDesignerValue{1})) return 34;
    if (model.UpdateToken("color.unknown", ThemeDesignerValue{RGB(1, 2, 3)})) return 35;
    if (model.CanUndo() != hadUndoBeforeInvalid) return 36;
    if (!model.SelectWidget("stable.test.widget")) return 9;
    ThemeWidgetStyle style{};
    style.background = RGB(1, 2, 3);
    if (!model.UpdateWidgetStyle(style)) return 10;
    if (!manager.FindWidgetStyle("stable.test.widget")) return 11;

    // Invalid candidate styles must fail before they become the live theme,
    // and must not create an undo entry or corrupt the last accepted snapshot.
    const auto* acceptedStyle = manager.FindWidgetStyle("stable.test.widget");
    if (!acceptedStyle || acceptedStyle->background != style.background) return 66;
    ThemeWidgetStyle invalidCandidate = style;
    invalidCandidate.width = 9000;
    const bool undoBeforeRejectedCandidate = model.CanUndo();
    if (model.UpdateWidgetStyle(invalidCandidate)) return 67;
    const auto* styleAfterRejectedCandidate = manager.FindWidgetStyle("stable.test.widget");
    if (!styleAfterRejectedCandidate || styleAfterRejectedCandidate->width != style.width ||
        styleAfterRejectedCandidate->background != style.background ||
        model.CanUndo() != undoBeforeRejectedCandidate) return 68;
    if (!model.Undo() || manager.FindWidgetStyle("stable.test.widget")) return 12;
    if (!model.Redo() || !manager.FindWidgetStyle("stable.test.widget")) return 13;

    if (!model.CancelChanges() || manager.Palette().accent != original ||
        manager.FindWidgetStyle("stable.test.widget")) return 14;
    if (model.HasUnsavedChanges()) return 15;
    std::ifstream afterCancelInput(path, std::ios::binary);
    const std::string afterCancelBytes((std::istreambuf_iterator<char>(afterCancelInput)), std::istreambuf_iterator<char>());
    if (savedBytes != afterCancelBytes) return 37;

    // A per-widget edit must not leak to another stable identity.
    if (!model.SelectWidget("stable.widget.one")) return 16;
    ThemeWidgetStyle first{}; first.background = RGB(9, 8, 7);
    if (!model.UpdateWidgetStyle(first)) return 17;
    if (!model.SelectWidget("stable.widget.two")) return 18;
    ThemeWidgetStyle second{}; second.background = RGB(70, 80, 90);
    if (!model.UpdateWidgetStyle(second)) return 19;
    const auto* firstStored = manager.FindWidgetStyle("stable.widget.one");
    const auto* secondStored = manager.FindWidgetStyle("stable.widget.two");
    if (!firstStored || !secondStored || firstStored->background != RGB(9, 8, 7) ||
        secondStored->background != RGB(70, 80, 90)) return 20;
    if (!model.Undo()) return 21;
    const auto* oneAfterUndo = manager.FindWidgetStyle("stable.widget.one");
    const auto* twoAfterUndo = manager.FindWidgetStyle("stable.widget.two");
    if (!oneAfterUndo || oneAfterUndo->background != RGB(9, 8, 7) || twoAfterUndo != nullptr) return 22;
    if (!model.Redo()) return 23;
    const auto* twoAfterRedo = manager.FindWidgetStyle("stable.widget.two");
    if (!twoAfterRedo || twoAfterRedo->background != RGB(70, 80, 90)) return 24;

    if (!model.SelectWidget("stable.widget.one")) return 25;
    WidgetStylePatch hoverPatch{};
    hoverPatch.background = RGB(44, 55, 66);
    if (!model.UpdateWidgetStateStyle(WidgetVisualState::Hover, hoverPatch)) return 26;
    if (!manager.FindWidgetStateStyle("stable.widget.one", WidgetVisualState::Hover)) return 27;
    if (!model.Undo() || manager.FindWidgetStateStyle("stable.widget.one", WidgetVisualState::Hover)) return 70;
    if (!model.Redo() || !manager.FindWidgetStateStyle("stable.widget.one", WidgetVisualState::Hover)) return 71;
    if (model.Compare().empty()) return 28;

    const auto exportPath = std::filesystem::temp_directory_path() / L"GPlatformThemeDesignerRoundTrip.gtheme";
    const auto expectedAccent = manager.Palette().accent;
    if (!model.Export(exportPath)) return 29;
    // Release the first model's exclusive preview transaction before creating
    // a second model over the same ThemeManager instance.
    if (!model.CancelChanges()) return 72;
    manager.Reset();
    ThemeDesignerModel presetModel(manager);
    if (!presetModel.ApplyPreset(exportPath)) return 30;
    if (manager.Palette().accent != expectedAccent) return 31;
    if (!manager.FindWidgetStyle("stable.widget.one") || !manager.FindWidgetStyle("stable.widget.two") ||
        !manager.FindWidgetStateStyle("stable.widget.one", WidgetVisualState::Hover)) return 32;
    if (!presetModel.Undo() || manager.Palette().accent != ThemePalette{}.accent ||
        manager.FindWidgetStyle("stable.widget.one") ||
        manager.FindWidgetStateStyle("stable.widget.one", WidgetVisualState::Hover)) return 33;

    // Preset Manager validates, enumerates, renames and deletes real theme files.
    const auto presetDirectory = std::filesystem::temp_directory_path() / L"GPlatformThemePresetManagerTests";
    std::error_code presetError;
    std::filesystem::remove_all(presetDirectory, presetError);
    presetError.clear();
    std::filesystem::create_directories(presetDirectory, presetError);
    if (presetError) return 38;
    const auto managedPreset = presetDirectory / L"original.gtheme";
    if (!model.Export(managedPreset)) return 39;
    const auto listedPresets = model.ListPresets(presetDirectory);
    if (listedPresets.size() != 1 || listedPresets.front() != managedPreset) return 40;
    if (!model.ValidatePreset(managedPreset)) return 41;
    const auto invalidPreset = presetDirectory / L"invalid.gtheme";
    { std::ofstream invalid(invalidPreset, std::ios::binary); invalid << "not a theme"; }
    if (model.ValidatePreset(invalidPreset)) return 42;
    const auto accentBeforeInvalidPreset = manager.Palette().accent;
    if (model.ApplyPreset(invalidPreset) || manager.Palette().accent != accentBeforeInvalidPreset) return 69;
    if (!model.RenamePreset(presetDirectory, managedPreset, "renamed")) return 43;
    const auto renamedPreset = presetDirectory / L"renamed.gtheme";
    if (!std::filesystem::exists(renamedPreset) || std::filesystem::exists(managedPreset)) return 44;
    if (!model.DeletePreset(presetDirectory, renamedPreset) || std::filesystem::exists(renamedPreset)) return 45;
    if (model.DeletePreset(presetDirectory, presetDirectory / L"../outside.gtheme")) return 46;
    std::filesystem::remove_all(presetDirectory, presetError);

    std::error_code error;
    std::filesystem::remove(path, error);
    error.clear();
    std::filesystem::remove(exportPath, error);
    return 0;
}
