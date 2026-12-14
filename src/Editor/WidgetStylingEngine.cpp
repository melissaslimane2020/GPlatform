#include "GPlatform/Editor/WidgetStylingEngine.hpp"
#include <stdexcept>

namespace GPlatform::Editor
{
    namespace
    {
        bool ValidState(WidgetVisualState state) noexcept
        {
            return static_cast<unsigned>(state) < static_cast<unsigned>(WidgetVisualState::Count);
        }
    }

    bool WidgetStylingEngine::SetBaseStyle(const std::string& key, const ThemeWidgetStyle& style) noexcept
    {
        if (key.empty()) return false;
        try { m_baseStyles[key] = style; return true; }
        catch (...) { return false; }
    }

    ThemeWidgetStyle& WidgetStylingEngine::EditBaseStyle(const std::string& key)
    {
        if (key.empty()) throw std::invalid_argument("Widget key cannot be empty.");
        return m_baseStyles[key];
    }

    const ThemeWidgetStyle* WidgetStylingEngine::FindBaseStyle(const std::string& key) const noexcept
    {
        const auto found = m_baseStyles.find(key);
        return found == m_baseStyles.end() ? nullptr : &found->second;
    }

    bool WidgetStylingEngine::SetStateStyle(const std::string& key, WidgetVisualState state,
        const WidgetStylePatch& patch) noexcept
    {
        if (key.empty() || !ValidState(state) || patch.borderThickness < -1 || patch.borderThickness > 8 ||
            patch.cornerRadius < -1 || patch.cornerRadius > 32 ||
            (patch.background != CLR_INVALID && (patch.background & 0xFF000000u) != 0) ||
            (patch.foreground != CLR_INVALID && (patch.foreground & 0xFF000000u) != 0) ||
            (patch.border != CLR_INVALID && (patch.border & 0xFF000000u) != 0)) return false;
        try { m_entries[key].styles[static_cast<std::size_t>(state)] = patch; return true; }
        catch (...) { return false; }
    }

    const WidgetStylePatch* WidgetStylingEngine::FindStateStyle(const std::string& key, WidgetVisualState state) const noexcept
    {
        if (key.empty() || !ValidState(state)) return nullptr;
        const auto found = m_entries.find(key);
        if (found == m_entries.end()) return nullptr;
        const auto& patch = found->second.styles[static_cast<std::size_t>(state)];
        return patch.IsEmpty() ? nullptr : &patch;
    }

    bool WidgetStylingEngine::RemoveStateStyle(const std::string& key, WidgetVisualState state) noexcept
    {
        if (key.empty() || !ValidState(state)) return false;
        const auto found = m_entries.find(key);
        if (found == m_entries.end()) return false;
        found->second.styles[static_cast<std::size_t>(state)] = {};
        if (found->second.active == state) found->second.active = WidgetVisualState::Normal;
        return true;
    }

    bool WidgetStylingEngine::SetState(const std::string& key, WidgetVisualState state) noexcept
    {
        if (key.empty() || !ValidState(state)) return false;
        try { m_entries[key].active = state; return true; }
        catch (...) { return false; }
    }

    WidgetVisualState WidgetStylingEngine::GetState(const std::string& key) const noexcept
    {
        const auto found = m_entries.find(key);
        return found == m_entries.end() ? WidgetVisualState::Normal : found->second.active;
    }

    ResolvedWidgetStyle WidgetStylingEngine::Resolve(const std::string& key,
        const ThemeWidgetStyle& base) const
    {
        return ResolveForState(key, base, GetState(key));
    }

    ResolvedWidgetStyle WidgetStylingEngine::ResolveForState(const std::string& key,
        const ThemeWidgetStyle& base, WidgetVisualState state) const
    {
        ResolvedWidgetStyle result{base.background, base.foreground, base.border, base.hover,
            base.pressed, base.borderThickness, base.cornerRadius};
        if (!ValidState(state)) return result;
        const auto found = m_entries.find(key);
        if (found == m_entries.end()) return result;
        const auto& patch = found->second.styles[static_cast<std::size_t>(state)];
        if (patch.background != CLR_INVALID) result.background = patch.background;
        if (patch.foreground != CLR_INVALID) result.foreground = patch.foreground;
        if (patch.border != CLR_INVALID) result.border = patch.border;
        if (patch.borderThickness >= 0) result.borderThickness = patch.borderThickness;
        if (patch.cornerRadius >= 0) result.cornerRadius = patch.cornerRadius;
        return result;
    }

    bool WidgetStylingEngine::RemoveWidget(const std::string& key) noexcept
    {
        if (key.empty()) return false;
        const bool stateRemoved = m_entries.erase(key) != 0;
        const bool baseRemoved = m_baseStyles.erase(key) != 0;
        return stateRemoved || baseRemoved;
    }
    void WidgetStylingEngine::Clear() noexcept { m_entries.clear(); m_baseStyles.clear(); }
}
