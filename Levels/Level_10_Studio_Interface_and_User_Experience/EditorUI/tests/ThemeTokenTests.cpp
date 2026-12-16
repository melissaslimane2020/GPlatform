#include "GPlatform/Editor/Theme.hpp"
#include "GPlatform/Editor/ThemeTokens.hpp"

#include <cstdlib>

using namespace GPlatform::Editor;

int main()
{
    ThemePalette palette{};
    ThemeMetrics metrics{};
    ThemeTokenRegistry tokens;
    if (!tokens.Import(palette, metrics)) return 1;
    if (!tokens.Validate()) return 2;
    if (tokens.Size() != ThemeTokenRegistry::ColorTokenCount() + ThemeTokenRegistry::MetricTokenCount()) return 3;

    COLORREF color = CLR_INVALID;
    int metric = -1;
    if (!tokens.GetColor("color.window.background", color) || color != palette.windowBackground) return 4;
    if (!tokens.GetMetric("typography.body.points", metric) || metric != metrics.bodyFontPoints) return 5;

    if (!tokens.SetColor("color.accent", RGB(12, 34, 56))) return 6;
    if (!tokens.SetMetric("metric.margin", 16)) return 7;
    if (tokens.SetMetric("metric.margin", 1)) return 8;
    if (tokens.SetMetric("metric.margin", 49)) return 9;
    if (tokens.SetColor("color.not_registered", RGB(1, 2, 3))) return 10;
    if (tokens.SetMetric("metric.not_registered", 10)) return 11;
    if (tokens.SetColor("color.accent", static_cast<COLORREF>(0xFF000000u))) return 12;
    if (!tokens.Validate()) return 13;

    ThemePalette appliedPalette{};
    ThemeMetrics appliedMetrics{};
    if (!tokens.Apply(appliedPalette, appliedMetrics)) return 14;
    if (appliedPalette.accent != RGB(12, 34, 56) || appliedMetrics.margin != 16) return 15;
    if (appliedPalette.windowBackground != palette.windowBackground ||
        appliedMetrics.bodyFontPoints != metrics.bodyFontPoints) return 16;

    ThemeTokenRegistry roundTrip;
    if (!roundTrip.Import(appliedPalette, appliedMetrics) || !roundTrip.Validate()) return 17;
    if (!roundTrip.GetColor("color.accent", color) || color != RGB(12, 34, 56)) return 18;
    if (!roundTrip.GetMetric("metric.margin", metric) || metric != 16) return 19;

    ThemePalette untouchedPalette{};
    ThemeMetrics untouchedMetrics{};
    if (roundTrip.Apply(untouchedPalette, untouchedMetrics) == false) return 20;
    if (untouchedPalette.accent != RGB(12, 34, 56) || untouchedMetrics.margin != 16) return 21;
    return EXIT_SUCCESS;
}
