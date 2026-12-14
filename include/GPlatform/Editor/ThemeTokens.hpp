#pragma once

#include <Windows.h>
#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace GPlatform::Editor
{
    struct ThemePalette;
    struct ThemeMetrics;

    // A typed, validated view over the palette and metrics already persisted by
    // ThemeManager. Token names are stable API identifiers, not HWND identities.
    class ThemeTokenRegistry final
    {
    public:
        using Value = std::variant<COLORREF, int>;

        ThemeTokenRegistry() = default;

        [[nodiscard]] bool Import(const ThemePalette& palette, const ThemeMetrics& metrics) noexcept;
        [[nodiscard]] bool Apply(ThemePalette& palette, ThemeMetrics& metrics) const noexcept;

        [[nodiscard]] bool SetColor(std::string_view key, COLORREF value) noexcept;
        [[nodiscard]] bool SetMetric(std::string_view key, int value) noexcept;
        [[nodiscard]] bool GetColor(std::string_view key, COLORREF& value) const noexcept;
        [[nodiscard]] bool GetMetric(std::string_view key, int& value) const noexcept;

        [[nodiscard]] bool Validate() const noexcept;
        // Enumerates the active registry schema; UI clients must not maintain a parallel token list.
        [[nodiscard]] std::vector<std::string> Keys() const;
        [[nodiscard]] std::size_t Size() const noexcept { return m_values.size(); }
        [[nodiscard]] static std::size_t ColorTokenCount() noexcept;
        [[nodiscard]] static std::size_t MetricTokenCount() noexcept;

    private:
        std::unordered_map<std::string, Value> m_values;
    };
}
