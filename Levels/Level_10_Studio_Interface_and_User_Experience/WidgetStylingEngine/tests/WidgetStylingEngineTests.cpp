#include "GPlatform/Editor/WidgetStylingEngine.hpp"
#include <cstdlib>

using namespace GPlatform::Editor;

int main()
{
    WidgetStylingEngine engine;
    ThemeWidgetStyle base{};
    base.background = RGB(10, 20, 30);
    if (!engine.SetBaseStyle("windowA/button1", base) ||
        !engine.SetBaseStyle("windowA/button2", ThemeWidgetStyle{})) return 21;
    if (!engine.FindBaseStyle("windowA/button1") ||
        engine.FindBaseStyle("windowB/button1") ||
        engine.BaseStyles().size() != 2) return 22;
    base.foreground = RGB(240, 240, 240);
    WidgetStylePatch hover{}; hover.background = RGB(40, 50, 60);
    WidgetStylePatch pressed{}; pressed.background = RGB(70, 80, 90);
    WidgetStylePatch focus{}; focus.border = RGB(1, 2, 3);
    WidgetStylePatch selected{}; selected.background = RGB(100, 110, 120);
    WidgetStylePatch disabled{}; disabled.background = RGB(4, 5, 6); disabled.foreground = RGB(90, 90, 90);
    if (!engine.SetStateStyle("windowA/button1", WidgetVisualState::Hover, hover)) return 1;
    if (!engine.SetStateStyle("windowA/button1", WidgetVisualState::Pressed, pressed)) return 2;
    if (!engine.SetStateStyle("windowA/button1", WidgetVisualState::Focus, focus)) return 3;
    if (!engine.SetStateStyle("windowA/button1", WidgetVisualState::Selected, selected)) return 4;
    if (!engine.SetStateStyle("windowA/button1", WidgetVisualState::Disabled, disabled)) return 5;
    if (!engine.SetState("windowA/button1", WidgetVisualState::Hover)) return 6;
    if (engine.Resolve("windowA/button1", base).background != hover.background) return 7;
    const auto drawOnlyPressed = engine.ResolveForState("windowA/button1", base, WidgetVisualState::Pressed);
    if (drawOnlyPressed.background != pressed.background ||
        engine.GetState("windowA/button1") != WidgetVisualState::Hover) return 27;
    if (engine.Resolve("windowA/button2", base).background != base.background) return 8;
    if (engine.Resolve("windowB/button1", base).background != base.background) return 9;
    if (!engine.SetState("windowA/button1", WidgetVisualState::Pressed) ||
        engine.Resolve("windowA/button1", base).background != pressed.background) return 10;
    if (!engine.SetState("windowA/button1", WidgetVisualState::Focus) ||
        engine.Resolve("windowA/button1", base).border != focus.border ||
        engine.Resolve("windowA/button1", base).background != base.background) return 11;
    if (!engine.SetState("windowA/button1", WidgetVisualState::Selected) ||
        engine.Resolve("windowA/button1", base).background != selected.background) return 12;
    if (!engine.SetState("windowA/button1", WidgetVisualState::Disabled)) return 13;
    const auto resolved = engine.Resolve("windowA/button1", base);
    if (resolved.background != disabled.background || resolved.foreground != disabled.foreground) return 14;

    const WidgetVisualState extendedStates[] = {
        WidgetVisualState::Checked, WidgetVisualState::Expanded, WidgetVisualState::Collapsed,
        WidgetVisualState::Error, WidgetVisualState::Warning, WidgetVisualState::Loading
    };
    for (std::size_t i = 0; i < std::size(extendedStates); ++i) {
        WidgetStylePatch patch{};
        patch.background = RGB(static_cast<BYTE>(110 + i), static_cast<BYTE>(120 + i), static_cast<BYTE>(130 + i));
        if (!engine.SetStateStyle("windowA/button1", extendedStates[i], patch)) return 29;
        const auto preview = engine.ResolveForState("windowA/button1", base, extendedStates[i]);
        if (preview.background != patch.background ||
            engine.GetState("windowA/button1") != WidgetVisualState::Disabled) return 30;
    }
    if (engine.Resolve("windowA/button2", base).background != base.background) return 15;
    if (!engine.RemoveStateStyle("windowA/button1", WidgetVisualState::Disabled)) return 16;
    if (engine.GetState("windowA/button1") != WidgetVisualState::Normal) return 17;
    if (!engine.SetState("windowA/button1", WidgetVisualState::Hover) ||
        engine.Resolve("windowA/button1", base).background != hover.background) return 18;
    if (!engine.RemoveWidget("windowA/button1")) return 26;
    if (engine.Resolve("windowA/button1", base).background != base.background ||
        engine.GetState("windowA/button1") != WidgetVisualState::Normal ||
        engine.FindBaseStyle("windowA/button1") != nullptr ||
        engine.FindBaseStyle("windowA/button2") == nullptr) return 19;
    if (engine.SetState("", WidgetVisualState::Hover) ||
        engine.SetState("x", WidgetVisualState::Count)) return 20;
    if (!engine.SetStateStyle("state-only/widget", WidgetVisualState::Focus, focus) ||
        !engine.RemoveWidget("state-only/widget")) return 24;
    if (engine.RemoveWidget("state-only/widget")) return 25;
    engine.Clear();
    if (!engine.BaseStyles().empty() || engine.GetState("windowA/button2") != WidgetVisualState::Normal) return 23;
    return 0;
}
