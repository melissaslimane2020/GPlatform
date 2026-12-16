#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <string>
#include <string_view>
#include <utility>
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
                item.minWidth < 0 || item.minHeight < 0 || item.maxWidth < 0 || item.maxHeight < 0 ||
                item.margins.left < 0 || item.margins.top < 0 ||
                item.margins.right < 0 || item.margins.bottom < 0 ||
                static_cast<unsigned>(item.anchors) > 15 ||
                static_cast<unsigned>(item.dock) > static_cast<unsigned>(LayoutDock::Fill))
                return false;
            if ((item.maxWidth > 0 && item.maxWidth < item.minWidth) ||
                (item.maxHeight > 0 && item.maxHeight < item.minHeight))
                return false;
            for (std::size_t j = i + 1; j < workspace.items.size(); ++j)
                if (item.id == workspace.items[j].id) return false;
        }
        return true;
    }

    // Versioned workspace persistence. Loading is transactional: malformed or
    // unsupported files never partially overwrite the caller's workspace.
    [[nodiscard]] inline bool SaveLayoutWorkspace(
        const std::filesystem::path& path, const LayoutWorkspace& workspace) noexcept
    {
        if (path.empty() || !ValidateLayoutWorkspace(workspace)) return false;
        try
        {
            const auto temporary = path.wstring() + L".tmp";
            {
                std::ofstream output(std::filesystem::path(temporary), std::ios::trunc);
                if (!output) return false;
                output << "GPLATFORM_LAYOUT 1\n" << std::quoted(workspace.id) << '\n'
                    << workspace.items.size() << '\n';
                for (const auto& item : workspace.items)
                {
                    output << std::quoted(item.id) << ' '
                        << item.bounds.x << ' ' << item.bounds.y << ' '
                        << item.bounds.width << ' ' << item.bounds.height << ' '
                        << static_cast<unsigned>(item.anchors) << ' '
                        << static_cast<unsigned>(item.dock) << ' '
                        << item.margins.left << ' ' << item.margins.top << ' '
                        << item.margins.right << ' ' << item.margins.bottom << ' '
                        << item.minWidth << ' ' << item.minHeight << ' '
                        << item.maxWidth << ' ' << item.maxHeight << ' '
                        << (item.visible ? 1 : 0) << '\n';
                }
                output.flush();
                if (!output) return false;
            }
            std::error_code error;
            std::filesystem::rename(std::filesystem::path(temporary), path, error);
            if (error)
            {
                std::filesystem::remove(path, error);
                error.clear();
                std::filesystem::rename(std::filesystem::path(temporary), path, error);
            }
            if (error) std::filesystem::remove(std::filesystem::path(temporary), error);
            return !error;
        }
        catch (...) { return false; }
    }

    [[nodiscard]] inline bool LoadLayoutWorkspace(
        const std::filesystem::path& path, LayoutWorkspace& destination) noexcept
    {
        if (path.empty()) return false;
        try
        {
            std::ifstream input(path);
            std::string magic;
            unsigned version = 0;
            LayoutWorkspace candidate;
            std::size_t count = 0;
            if (!(input >> magic >> version) || magic != "GPLATFORM_LAYOUT" || version != 1 ||
                !(input >> std::quoted(candidate.id) >> count) || count > 4096)
                return false;
            candidate.items.reserve(count);
            for (std::size_t i = 0; i < count; ++i)
            {
                ThemeLayoutItem item;
                unsigned anchors = 0, dock = 0;
                int visible = 0;
                if (!(input >> std::quoted(item.id)
                    >> item.bounds.x >> item.bounds.y >> item.bounds.width >> item.bounds.height
                    >> anchors >> dock
                    >> item.margins.left >> item.margins.top >> item.margins.right >> item.margins.bottom
                    >> item.minWidth >> item.minHeight >> item.maxWidth >> item.maxHeight >> visible))
                    return false;
                if (anchors > 15 || dock > static_cast<unsigned>(LayoutDock::Fill) ||
                    (visible != 0 && visible != 1))
                    return false;
                item.anchors = static_cast<LayoutAnchor>(anchors);
                item.dock = static_cast<LayoutDock>(dock);
                item.visible = visible != 0;
                candidate.items.push_back(std::move(item));
            }
            std::string trailing;
            if (input >> trailing || !ValidateLayoutWorkspace(candidate)) return false;
            destination = std::move(candidate);
            return true;
        }
        catch (...) { return false; }
    }
}
