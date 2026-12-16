#include "GPlatform/Editor/ThemeLayout.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>

using namespace GPlatform::Editor;

int main()
{
    const LayoutRect parent{ 10, 20, 1000, 700 };
    ThemeLayoutItem stretch;
    stretch.id = "inspector";
    stretch.bounds = { 20, 30, 200, 100 };
    stretch.anchors = LayoutAnchor::Left | LayoutAnchor::Top |
        LayoutAnchor::Right | LayoutAnchor::Bottom;
    stretch.margins = { 5, 6, 7, 8 };
    stretch.minWidth = 180;
    stretch.minHeight = 120;
    const auto stretched = ResolveAnchoredLayout(stretch, parent);
    if (stretched != LayoutRect{ 35, 56, 768, 556 }) return 1;

    ThemeLayoutItem right;
    right.id = "right";
    right.bounds = { 24, 12, 200, 80 };
    right.anchors = LayoutAnchor::Right | LayoutAnchor::Bottom;
    const auto anchored = ResolveAnchoredLayout(right, parent);
    if (anchored != LayoutRect{ 786, 628, 200, 80 }) return 2;

    LayoutWorkspace workspace;
    workspace.id = "editing";
    ThemeLayoutItem left;
    left.id = "hierarchy";
    left.dock = LayoutDock::Left;
    left.bounds.width = 240;
    ThemeLayoutItem top;
    top.id = "toolbar";
    top.dock = LayoutDock::Top;
    top.bounds.height = 48;
    ThemeLayoutItem fill;
    fill.id = "viewport";
    fill.dock = LayoutDock::Fill;
    workspace.items = { left, top, fill };
    if (!ValidateLayoutWorkspace(workspace)) return 3;
    const auto layout = ResolveWorkspaceLayout(workspace, { 0, 0, 1200, 800 });
    if (layout.size() != 3) return 4;
    if (layout[0].bounds != LayoutRect{ 0, 0, 240, 800 }) return 5;
    if (layout[1].bounds != LayoutRect{ 240, 0, 960, 48 }) return 6;
    if (layout[2].bounds != LayoutRect{ 240, 48, 960, 752 }) return 7;

    workspace.items.push_back(fill);
    if (ValidateLayoutWorkspace(workspace)) return 8;
    workspace.items.pop_back();
    workspace.items[0].maxWidth = 100;
    if (ValidateLayoutWorkspace(workspace)) return 9;
    workspace.items[0].maxWidth = 0;

    const auto path = std::filesystem::temp_directory_path() / L"GPlatformThemeLayoutTests.cfg";
    std::error_code error;
    std::filesystem::remove(path, error);
    if (!SaveLayoutWorkspace(path, workspace)) return 10;
    LayoutWorkspace loaded;
    if (!LoadLayoutWorkspace(path, loaded)) return 11;
    if (loaded.id != workspace.id || loaded.items.size() != workspace.items.size() ||
        loaded.items[0].id != "hierarchy" || loaded.items[0].dock != LayoutDock::Left ||
        loaded.items[0].bounds.width != 240 || loaded.items[2].id != "viewport" ||
        loaded.items[2].dock != LayoutDock::Fill) return 12;

    {
        std::ofstream invalid(path, std::ios::trunc);
        if (!invalid) return 13;
        invalid << "GPLATFORM_LAYOUT 99\\n";
    }
    const auto previousId = loaded.id;
    if (LoadLayoutWorkspace(path, loaded) || loaded.id != previousId) return 14;
    std::filesystem::remove(path, error);
    return error ? 15 : EXIT_SUCCESS;
}
