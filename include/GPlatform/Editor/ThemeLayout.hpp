#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace GPlatform::Editor
{
    // Stable IDs are persisted; never use transient HWND values as layout identity.
    enum class LayoutAnchor : std::uint8_t
    {
        None = 0, Left = 1, Top = 2, Right = 4, Bottom = 8
    };

    constexpr LayoutAnchor operator|(LayoutAnchor left, LayoutAnchor right) noexcept
    {
        return static_cast<LayoutAnchor>(static_cast<unsigned>(left) | static_cast<unsigned>(right));
    }

    constexpr bool HasAnchor(LayoutAnchor value, LayoutAnchor flag) noexcept
    {
        return (static_cast<unsigned>(value) & static_cast<unsigned>(flag)) != 0;
    }

    enum class LayoutDock : std::uint8_t { None, Left, Top, Right, Bottom, Fill };

    struct LayoutRect
    {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        friend constexpr bool operator==(const LayoutRect&, const LayoutRect&) = default;
    };

    struct LayoutMargins
    {
        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;
    };

    struct ThemeLayoutItem
    {
        std::string id;
        LayoutRect bounds{};
        LayoutAnchor anchors = LayoutAnchor::Left | LayoutAnchor::Top;
        LayoutDock dock = LayoutDock::None;
        LayoutMargins margins{};
        int minWidth = 0;
        int minHeight = 0;
        int maxWidth = 0;  // zero means unbounded
        int maxHeight = 0; // zero means unbounded
        bool visible = true;
    };

    struct LayoutResult
    {
        std::string id;
        LayoutRect bounds{};
        bool visible = true;
    };

    struct LayoutWorkspace
    {
        std::string id;
        std::vector<ThemeLayoutItem> items;
    };

    [[nodiscard]] inline int ClampDimension(int value, int minimum, int maximum) noexcept
    {
        value = (std::max)(value, (std::max)(0, minimum));
        return maximum > 0 ? (std::min)(value, maximum) : value;
    }

    // Resolve non-docked geometry against the parent client area. Bounds are
    // edge offsets for anchored sides and dimensions for unanchored sides.
    [[nodiscard]] inline LayoutRect ResolveAnchoredLayout(
        const ThemeLayoutItem& item, const LayoutRect& parent) noexcept
    {
        const int parentWidth = (std::max)(0, parent.width);
        const int parentHeight = (std::max)(0, parent.height);
        const bool left = HasAnchor(item.anchors, LayoutAnchor::Left);
        const bool right = HasAnchor(item.anchors, LayoutAnchor::Right);
        const bool top = HasAnchor(item.anchors, LayoutAnchor::Top);
        const bool bottom = HasAnchor(item.anchors, LayoutAnchor::Bottom);

        int x = item.bounds.x;
        int y = item.bounds.y;
        int width = item.bounds.width;
        int height = item.bounds.height;

        if (left && right)
            width = parentWidth - item.bounds.x - item.bounds.width;
        else if (!left && right)
            x = parentWidth - item.bounds.x - width;

        if (top && bottom)
            height = parentHeight - item.bounds.y - item.bounds.height;
        else if (!top && bottom)
            y = parentHeight - item.bounds.y - height;

        width = ClampDimension(width, item.minWidth, item.maxWidth);
        height = ClampDimension(height, item.minHeight, item.maxHeight);
        x += item.margins.left;
        y += item.margins.top;
        width = (std::max)(0, width - item.margins.left - item.margins.right);
        height = (std::max)(0, height - item.margins.top - item.margins.bottom);
        return { parent.x + x, parent.y + y, width, height };
    }

    // Docked items consume the remaining client rectangle in declaration order.
    // Fill items receive the remaining area and do not consume it.
    [[nodiscard]] inline std::vector<LayoutResult> ResolveWorkspaceLayout(
        const LayoutWorkspace& workspace, LayoutRect client)
    {
        std::vector<LayoutResult> result;
        result.reserve(workspace.items.size());
        LayoutRect remaining = client;

        for (const auto& item : workspace.items)
        {
            if (!item.visible)
            {
                result.push_back({ item.id, {}, false });
                continue;
            }

            if (item.dock == LayoutDock::None)
            {
                result.push_back({ item.id, ResolveAnchoredLayout(item, client), true });
                continue;
            }

            const int leftMargin = (std::max)(0, item.margins.left);
            const int topMargin = (std::max)(0, item.margins.top);
            const int rightMargin = (std::max)(0, item.margins.right);
            const int bottomMargin = (std::max)(0, item.margins.bottom);
            LayoutRect bounds = remaining;

            switch (item.dock)
            {
            case LayoutDock::Left:
                bounds.width = ClampDimension(item.bounds.width, item.minWidth, item.maxWidth);
                remaining.x += bounds.width;
                remaining.width = (std::max)(0, remaining.width - bounds.width);
                break;
            case LayoutDock::Right:
                bounds.width = ClampDimension(item.bounds.width, item.minWidth, item.maxWidth);
                bounds.x = remaining.x + remaining.width - bounds.width;
                remaining.width = (std::max)(0, remaining.width - bounds.width);
                break;
            case LayoutDock::Top:
                bounds.height = ClampDimension(item.bounds.height, item.minHeight, item.maxHeight);
                remaining.y += bounds.height;
                remaining.height = (std::max)(0, remaining.height - bounds.height);
                break;
            case LayoutDock::Bottom:
                bounds.height = ClampDimension(item.bounds.height, item.minHeight, item.maxHeight);
                bounds.y = remaining.y + remaining.height - bounds.height;
                remaining.height = (std::max)(0, remaining.height - bounds.height);
                break;
            case LayoutDock::Fill:
                break;
            case LayoutDock::None:
                break;
            }

            bounds.x += leftMargin;
            bounds.y += topMargin;
            bounds.width = (std::max)(0, bounds.width - leftMargin - rightMargin);
            bounds.height = (std::max)(0, bounds.height - topMargin - bottomMargin);
            result.push_back({ item.id, bounds, true });
        }
        return result;
    }

    [[nodiscard]] inline bool ValidateLayoutWorkspace(const LayoutWorkspace& workspace) noexcept
    {
        if (workspace.id.empty()) return false;
        for (std::size_t i = 0; i < workspace.items.size(); ++i)
        {
            const auto& item = workspace.items[i];
            if (item.id.empty() || item.bounds.width < 0 || item.bounds.height < 0 ||
                item.minWidth < 0 || item.minHeight < 0 || item.maxWidth < 0 || item.maxHeight < 0)
                return false;
            if ((item.maxWidth > 0 && item.maxWidth < item.minWidth) ||
                (item.maxHeight > 0 && item.maxHeight < item.minHeight))
                return false;
            for (std::size_t j = i + 1; j < workspace.items.size(); ++j)
                if (item.id == workspace.items[j].id) return false;
        }
        return true;
    }
}
