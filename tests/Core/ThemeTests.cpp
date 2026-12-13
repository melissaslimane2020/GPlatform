#include "GPlatform/Editor/Theme.hpp"

#include <filesystem>
#include <fstream>
#include <string>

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
    if (!theme.SetWidgetStyle(4201, widgetStyle)) return 8;
    if (!theme.Save(path)) return 14;

    theme.Reset();
    if (!theme.Load(path)) return 9;
    const auto* restoredStyle = theme.FindWidgetStyle(4201);
    if (!restoredStyle || restoredStyle->background != RGB(12, 34, 56) ||
        restoredStyle->foreground != RGB(240, 241, 242) || restoredStyle->border != RGB(70, 80, 90) ||
        restoredStyle->hover != RGB(30, 60, 90) || restoredStyle->pressed != RGB(10, 40, 70) ||
        restoredStyle->borderThickness != 3 || restoredStyle->cornerRadius != 11 ||
        restoredStyle->fontPoints != 13 || restoredStyle->fontWeight != FW_BOLD ||
        restoredStyle->width != 188 || restoredStyle->height != 36 ||
        restoredStyle->fontFace != L"Arial" || restoredStyle->enabled || !restoredStyle->visible) return 15;
    auto invalidStyle = widgetStyle;
    invalidStyle.width = 9000;
    if (theme.SetWidgetStyle(4202, invalidStyle)) return 16;
    if (!theme.RemoveWidgetStyle(4201) || theme.FindWidgetStyle(4201) != nullptr) return 17;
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

    std::filesystem::remove_all(root, error);
    return error ? 13 : 0;
}
