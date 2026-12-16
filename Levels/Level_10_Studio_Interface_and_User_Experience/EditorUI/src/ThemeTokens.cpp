#include "GPlatform/Editor/ThemeTokens.hpp"
#include "GPlatform/Editor/Theme.hpp"

#include <array>
#include <algorithm>
#include <limits>
#include <utility>

namespace GPlatform::Editor
{
    namespace
    {
        struct ColorBinding { const char* key; COLORREF ThemePalette::* member; };
        struct MetricBinding { const char* key; int ThemeMetrics::* member; int minimum; int maximum; };

        constexpr std::array ColorBindings{
            ColorBinding{"color.window.background", &ThemePalette::windowBackground},
            ColorBinding{"color.panel.background", &ThemePalette::panelBackground},
            ColorBinding{"color.panel.header", &ThemePalette::panelHeader},
            ColorBinding{"color.menu.background", &ThemePalette::menuBackground},
            ColorBinding{"color.control.background", &ThemePalette::controlBackground},
            ColorBinding{"color.button.background", &ThemePalette::buttonBackground},
            ColorBinding{"color.button.hover", &ThemePalette::buttonHover},
            ColorBinding{"color.button.pressed", &ThemePalette::buttonPressed},
            ColorBinding{"color.text.primary", &ThemePalette::textPrimary},
            ColorBinding{"color.text.secondary", &ThemePalette::textSecondary},
            ColorBinding{"color.accent", &ThemePalette::accent},
            ColorBinding{"color.border", &ThemePalette::border},
            ColorBinding{"color.selection.background", &ThemePalette::selectionBackground},
            ColorBinding{"color.selection.text", &ThemePalette::selectionText},
            ColorBinding{"color.timeline.background", &ThemePalette::timelineBackground},
            ColorBinding{"color.timeline.grid", &ThemePalette::timelineGrid},
            ColorBinding{"color.timeline.video_clip", &ThemePalette::videoClip},
            ColorBinding{"color.timeline.audio_clip", &ThemePalette::audioClip},
            ColorBinding{"color.status.warning", &ThemePalette::warning},
            ColorBinding{"color.status.error", &ThemePalette::error}
        };

        constexpr std::array MetricBindings{
            MetricBinding{"metric.margin", &ThemeMetrics::margin, 2, 48},
            MetricBinding{"metric.panel_spacing", &ThemeMetrics::panelSpacing, 2, 48},
            MetricBinding{"metric.sponsor_height", &ThemeMetrics::sponsorHeight, 24, 120},
            MetricBinding{"metric.prompt_height", &ThemeMetrics::promptHeight, 80, 320},
            MetricBinding{"metric.showcase_height", &ThemeMetrics::showcaseHeight, 40, 180},
            MetricBinding{"metric.hierarchy_width", &ThemeMetrics::hierarchyWidth, 180, 520},
            MetricBinding{"metric.runtime_width", &ThemeMetrics::runtimeWidth, 150, 420},
            MetricBinding{"metric.inspector_width", &ThemeMetrics::inspectorWidth, 200, 520},
            MetricBinding{"metric.control_height", &ThemeMetrics::controlHeight, 18, 64},
            MetricBinding{"metric.button_height", &ThemeMetrics::buttonHeight, 20, 72},
            MetricBinding{"typography.title.points", &ThemeMetrics::titleFontPoints, 7, 24},
            MetricBinding{"typography.body.points", &ThemeMetrics::bodyFontPoints, 7, 20},
            MetricBinding{"metric.timeline.ruler_height", &ThemeMetrics::timelineRulerHeight, 20, 64},
            MetricBinding{"metric.timeline.track_height", &ThemeMetrics::timelineTrackHeight, 28, 100},
            MetricBinding{"metric.timeline.label_width", &ThemeMetrics::timelineLabelWidth, 90, 300},
            MetricBinding{"metric.button.corner_radius", &ThemeMetrics::buttonCornerRadius, 1, 24},
            MetricBinding{"metric.border.thickness", &ThemeMetrics::borderThickness, 1, 4}
        };

        bool ValidKey(std::string_view key) noexcept
        {
            if (key.empty() || key.size() > 128) return false;
            for (const unsigned char ch : key)
                if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '_'))
                    return false;
            return true;
        }
    }

    std::vector<std::string> ThemeTokenRegistry::Keys() const
    {
        std::vector<std::string> keys;
        keys.reserve(m_values.size());
        for (const auto& [key, value] : m_values)
        {
            (void)value;
            keys.push_back(key);
        }
        std::sort(keys.begin(), keys.end());
        return keys;
    }

    std::size_t ThemeTokenRegistry::ColorTokenCount() noexcept { return ColorBindings.size(); }
    std::size_t ThemeTokenRegistry::MetricTokenCount() noexcept { return MetricBindings.size(); }

    bool ThemeTokenRegistry::Import(const ThemePalette& palette, const ThemeMetrics& metrics) noexcept
    {
        try
        {
            std::unordered_map<std::string, Value> candidate;
            candidate.reserve(ColorBindings.size() + MetricBindings.size());
            for (const auto& binding : ColorBindings)
                candidate.emplace(binding.key, palette.*(binding.member));
            for (const auto& binding : MetricBindings)
                candidate.emplace(binding.key, metrics.*(binding.member));
            m_values.swap(candidate);
            return Validate();
        }
        catch (...) { return false; }
    }

    bool ThemeTokenRegistry::Apply(ThemePalette& palette, ThemeMetrics& metrics) const noexcept
    {
        if (!Validate()) return false;
        for (const auto& binding : ColorBindings)
        {
            const auto found = m_values.find(binding.key);
            palette.*(binding.member) = std::get<COLORREF>(found->second);
        }
        for (const auto& binding : MetricBindings)
        {
            const auto found = m_values.find(binding.key);
            metrics.*(binding.member) = std::get<int>(found->second);
        }
        return true;
    }

    bool ThemeTokenRegistry::SetColor(std::string_view key, COLORREF value) noexcept
    {
        if (!ValidKey(key) || (value & 0xFF000000u) != 0) return false;
        for (const auto& binding : ColorBindings)
            if (key == binding.key)
            {
                try { m_values.insert_or_assign(std::string(key), value); return true; }
                catch (...) { return false; }
            }
        return false;
    }

    bool ThemeTokenRegistry::SetMetric(std::string_view key, int value) noexcept
    {
        if (!ValidKey(key)) return false;
        for (const auto& binding : MetricBindings)
            if (key == binding.key)
            {
                if (value < binding.minimum || value > binding.maximum) return false;
                try { m_values.insert_or_assign(std::string(key), value); return true; }
                catch (...) { return false; }
            }
        return false;
    }

    bool ThemeTokenRegistry::GetColor(std::string_view key, COLORREF& value) const noexcept
    {
        try
        {
            const auto found = m_values.find(std::string(key));
            if (found == m_values.end() || !std::holds_alternative<COLORREF>(found->second)) return false;
            value = std::get<COLORREF>(found->second);
            return true;
        }
        catch (...) { return false; }
    }

    bool ThemeTokenRegistry::GetMetric(std::string_view key, int& value) const noexcept
    {
        try
        {
            const auto found = m_values.find(std::string(key));
            if (found == m_values.end() || !std::holds_alternative<int>(found->second)) return false;
            value = std::get<int>(found->second);
            return true;
        }
        catch (...) { return false; }
    }

    bool ThemeTokenRegistry::Validate() const noexcept
    {
        try
        {
            if (m_values.size() != ColorBindings.size() + MetricBindings.size()) return false;
            for (const auto& binding : ColorBindings)
            {
                const auto found = m_values.find(binding.key);
                if (found == m_values.end() || !std::holds_alternative<COLORREF>(found->second) ||
                    (std::get<COLORREF>(found->second) & 0xFF000000u) != 0) return false;
            }
            for (const auto& binding : MetricBindings)
            {
                const auto found = m_values.find(binding.key);
                if (found == m_values.end() || !std::holds_alternative<int>(found->second)) return false;
                const int value = std::get<int>(found->second);
                if (value < binding.minimum || value > binding.maximum) return false;
            }
            return true;
        }
        catch (...) { return false; }
    }
}
