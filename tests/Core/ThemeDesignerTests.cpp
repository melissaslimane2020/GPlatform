#include "GPlatform/Editor/ThemeDesignerModel.hpp"

#include <filesystem>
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
    if (model.Compare().empty()) return 28;

    const auto exportPath = std::filesystem::temp_directory_path() / L"GPlatformThemeDesignerRoundTrip.gtheme";
    const auto expectedAccent = manager.Palette().accent;
    if (!model.Export(exportPath)) return 29;
    manager.Reset();
    ThemeDesignerModel presetModel(manager);
    if (!presetModel.ApplyPreset(exportPath)) return 30;
    if (manager.Palette().accent != expectedAccent) return 31;
    if (!manager.FindWidgetStyle("stable.widget.one") || !manager.FindWidgetStyle("stable.widget.two") ||
        !manager.FindWidgetStateStyle("stable.widget.one", WidgetVisualState::Hover)) return 32;
    if (!presetModel.Undo() || manager.Palette().accent != ThemePalette{}.accent ||
        manager.FindWidgetStyle("stable.widget.one") ||
        manager.FindWidgetStateStyle("stable.widget.one", WidgetVisualState::Hover)) return 33;

    std::error_code error;
    std::filesystem::remove(path, error);
    error.clear();
    std::filesystem::remove(exportPath, error);
    return 0;
}
