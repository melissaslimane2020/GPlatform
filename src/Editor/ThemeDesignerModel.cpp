#include "GPlatform/Editor/ThemeDesignerModel.hpp"
#include "GPlatform/Editor/ThemeChangeDispatcher.hpp"
#include "GPlatform/Core/Guid.hpp"

#include <algorithm>
#include <array>
#include <sstream>
#include <utility>
#include <cctype>
#include <cwctype>

namespace GPlatform::Editor
{
    namespace
    {
        std::string ValueText(const ThemeDesignerValue& value)
        {
            std::ostringstream out;
            if (std::holds_alternative<COLORREF>(value))
            {
                out << '#';
                constexpr char digits[] = "0123456789ABCDEF";
                const auto color = std::get<COLORREF>(value);
                for (int shift : {16, 8, 0}) out << digits[(color >> (shift + 4)) & 0xF] << digits[(color >> shift) & 0xF];
            }
            else out << std::get<int>(value);
            return out.str();
        }

        bool SameStyle(const ThemeWidgetStyle& a, const ThemeWidgetStyle& b) noexcept
        {
            return a.background == b.background && a.foreground == b.foreground && a.border == b.border &&
                a.hover == b.hover && a.pressed == b.pressed && a.borderThickness == b.borderThickness &&
                a.cornerRadius == b.cornerRadius && a.fontPoints == b.fontPoints &&
                a.fontWeight == b.fontWeight && a.width == b.width && a.height == b.height &&
                a.fontFace == b.fontFace && a.enabled == b.enabled && a.visible == b.visible;
        }

        bool PublishCurrentTheme(ThemeManager& manager, ThemePreviewSession& session) noexcept
        {
            try
            {
                if (!session.IsActive() && !session.Begin()) return false;
                ThemeChangeSet changes;
                changes.hasTokens = manager.ExportTokens(changes.tokens);
                if (!changes.hasTokens) return false;
                // Widget style mutations are already applied by ThemeManager's
                // validated setters; publishing the token batch causes every
                // subscribed HWND tree to rebind those live styles without
                // clearing/rebuilding the style registry on every color edit.
                return session.ApplyPreview(changes);
            }
            catch (...) { return false; }
        }
    }

    ThemeDesignerModel::ThemeDesignerModel(ThemeManager& manager) noexcept : m_manager(&manager), m_previewSession(manager)
    {
        (void)Capture(m_current);
        m_saved = m_current;
        (void)m_previewSession.Begin();
    }

    std::vector<std::string> ThemeDesignerModel::AllTokenKeys()
    {
        ThemeTokenRegistry registry;
        const ThemePalette defaultsPalette{};
        const ThemeMetrics defaultsMetrics{};
        if (!registry.Import(defaultsPalette, defaultsMetrics)) return {};
        return registry.Keys();
    }

    ThemeDesignerCategory ThemeDesignerModel::CategoryFor(std::string_view key) noexcept
    {
        if (key.starts_with("color.timeline.") || key.starts_with("metric.timeline."))
            return ThemeDesignerCategory::Timeline;
        if (key.starts_with("color.")) return ThemeDesignerCategory::Colors;
        if (key.starts_with("typography.")) return ThemeDesignerCategory::Typography;
        return ThemeDesignerCategory::Spacing;
    }

    bool ThemeDesignerModel::Capture(Snapshot& snapshot) const noexcept
    {
        if (!m_manager) return false;
        try
        {
            Snapshot candidate;
            if (!m_manager->ExportTokens(candidate.tokens) || !candidate.tokens.Validate()) return false;
            candidate.widgetStyles = m_manager->WidgetStyles();
            candidate.widgetStates = m_manager->WidgetStateEntries();
            snapshot = std::move(candidate);
            return true;
        }
        catch (...) { return false; }
    }

    bool ThemeDesignerModel::Restore(const Snapshot& snapshot) noexcept
    {
        if (!m_manager || !snapshot.tokens.Validate()) return false;
        if (!m_manager->ImportTokens(snapshot.tokens)) return false;
        m_manager->ClearWidgetStyles();
        for (const auto& [key, style] : snapshot.widgetStyles)
            if (!m_manager->SetWidgetStyle(key, style)) return false;
        for (const auto& [key, entry] : snapshot.widgetStates)
        {
            for (std::size_t i = 0; i < entry.styles.size(); ++i)
            {
                const auto state = static_cast<WidgetVisualState>(i);
                if (!entry.styles[i].IsEmpty() && !m_manager->SetWidgetStateStyle(key, state, entry.styles[i]))
                    return false;
            }
            if (!m_manager->SetWidgetState(key, entry.active)) return false;
        }
        if (!Capture(m_current)) return false;
        return PublishCurrentTheme(*m_manager, m_previewSession);
    }

    bool ThemeDesignerModel::CommitMutation(const Snapshot& before) noexcept
    {
        try
        {
            Snapshot after;
            if (!Capture(after)) { (void)Restore(before); return false; }
            if (m_historyCursor < m_history.size())
                m_history.erase(m_history.begin() + static_cast<std::ptrdiff_t>(m_historyCursor), m_history.end());
            m_history.emplace_back(before, after);
            m_historyCursor = m_history.size();
            m_current = std::move(after);
            if (!PublishCurrentTheme(*m_manager, m_previewSession))
            {
                (void)Restore(before);
                return false;
            }
            return true;
        }
        catch (...)
        {
            (void)Restore(before);
            return false;
        }
    }

    bool ThemeDesignerModel::Load(const std::filesystem::path& path)
    {
        if (!m_manager || path.empty()) return false;
        if (m_previewSession.IsActive() && !m_previewSession.Cancel()) return false;
        if (!m_manager->Load(path)) return false;
        Snapshot loaded;
        if (!Capture(loaded)) return false;
        m_path = path;
        m_saved = loaded;
        m_current = std::move(loaded);
        m_history.clear();
        m_historyCursor = 0;
        m_loaded = true;
        m_selectedToken.clear();
        m_selectedWidget.clear();
        if (!m_previewSession.Begin()) return false;
        return PublishCurrentTheme(*m_manager, m_previewSession);
    }

    bool ThemeDesignerModel::Save(const std::filesystem::path& path)
    {
        if (!m_manager || path.empty() || !IsValid()) return false;
        m_previewSession.SetCommitPath(path);
        if (!m_previewSession.IsActive() && !m_previewSession.Begin()) return false;
        if (!m_previewSession.Commit()) return false;
        Snapshot saved;
        if (!Capture(saved)) return false;
        m_path = path;
        m_saved = saved;
        m_current = std::move(saved);
        m_history.clear();
        m_historyCursor = 0;
        m_loaded = true;
        (void)m_previewSession.Begin();
        return true;
    }

    bool ThemeDesignerModel::Export(const std::filesystem::path& path) const
    {
        return m_manager && !path.empty() && IsValid() && m_manager->Save(path);
    }

    bool ThemeDesignerModel::ApplyPreset(const std::filesystem::path& path)
    {
        if (!m_manager || path.empty()) return false;
        Snapshot before;
        if (!Capture(before)) return false;
        if (!m_manager->Load(path))
        {
            (void)Restore(before);
            return false;
        }
        Snapshot imported;
        if (!Capture(imported) || !imported.tokens.Validate())
        {
            (void)Restore(before);
            return false;
        }
        return CommitMutation(before);
    }

    std::vector<std::filesystem::path> ThemeDesignerModel::ListPresets(const std::filesystem::path& directory) const
    {
        std::vector<std::filesystem::path> result;
        if (directory.empty()) return result;
        std::error_code error;
        if (!std::filesystem::is_directory(directory, error) || error) return result;
        for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end; it.increment(error))
        {
            std::error_code itemError;
            if (!it->is_regular_file(itemError) || itemError) continue;
            auto extension = it->path().extension().wstring();
            std::transform(extension.begin(), extension.end(), extension.begin(),
                [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
            if (extension == L".gtheme") result.push_back(it->path());
        }
        std::sort(result.begin(), result.end());
        return result;
    }

    bool ThemeDesignerModel::ValidatePreset(const std::filesystem::path& path)
    {
        if (!m_manager || path.empty()) return false;
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error) || error) return false;
        auto extension = path.extension().wstring();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
        if (extension != L".gtheme") return false;

        // A model snapshot omits ThemeManager's persisted HWND-descriptor identity map.
        // Save/Load the complete theme document so validation cannot discard those mappings.
        const auto backupPath = std::filesystem::temp_directory_path() /
            (std::string("GPlatformThemeValidation-") + Core::NewGuid() + ".gtheme");
        if (!m_manager->Save(backupPath)) return false;
        const bool loaded = m_manager->Load(path);
        ThemeTokenRegistry candidate;
        const bool valid = loaded && m_manager->ExportTokens(candidate) && candidate.Validate();
        const bool restored = m_manager->Load(backupPath);
        if (restored) std::filesystem::remove(backupPath, error);
        // Keep the backup on disk if restoration fails; deleting the only recovery copy would be unsafe.
        return valid && restored;
    }

    bool ThemeDesignerModel::RenamePreset(const std::filesystem::path& directory, const std::filesystem::path& path, std::string_view newName) const
    {
        if (path.empty() || newName.empty() || newName.size() > 96) return false;
        if (directory.empty()) return false;
        const std::filesystem::path name{ std::string(newName) };
        if (name.has_parent_path() || name.filename() != name || name == L"." || name == L"..") return false;
        std::filesystem::path destination = name;
        if (destination.extension().empty()) destination += L".gtheme";
        auto extension = destination.extension().wstring();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
        if (extension != L".gtheme") return false;
        std::error_code error;
        const auto sourceParent = std::filesystem::weakly_canonical(path.parent_path(), error);
        if (error) return false;
        const auto allowedParent = std::filesystem::weakly_canonical(directory, error);
        if (error || sourceParent != allowedParent ||
            !std::filesystem::is_regular_file(path, error) || error) return false;
        const auto target = allowedParent / destination;
        if (std::filesystem::exists(target, error) || error) return false;
        std::filesystem::rename(path, target, error);
        return !error;
    }

    bool ThemeDesignerModel::DeletePreset(const std::filesystem::path& directory, const std::filesystem::path& path) const
    {
        if (directory.empty() || path.empty()) return false;
        auto extension = path.extension().wstring();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
        if (extension != L".gtheme") return false;
        std::error_code error;
        const auto sourceParent = std::filesystem::weakly_canonical(path.parent_path(), error);
        if (error) return false;
        const auto allowedParent = std::filesystem::weakly_canonical(directory, error);
        if (error || sourceParent != allowedParent ||
            !std::filesystem::is_regular_file(path, error) || error) return false;
        return std::filesystem::remove(path, error) && !error;
    }

    bool ThemeDesignerModel::CancelChanges()
    {
        if (m_previewSession.IsActive())
        {
            if (!m_previewSession.Cancel()) return false;
            if (!Capture(m_current)) return false;
        }
        else if (!Restore(m_saved)) return false;
        m_history.clear();
        m_historyCursor = 0;
        return true;
    }

    std::vector<ThemeDesignerToken> ThemeDesignerModel::Tokens(ThemeDesignerCategory category) const
    {
        std::vector<ThemeDesignerToken> result;
        if (!m_manager) return result;
        ThemeTokenRegistry registry;
        if (!m_manager->ExportTokens(registry)) return result;
        for (const auto& key : AllTokenKeys())
        {
            if (CategoryFor(key) != category) continue;
            ThemeDesignerToken token;
            token.key = key;
            token.category = category;
            if (key.starts_with("color."))
            {
                COLORREF value{};
                if (!registry.GetColor(key, value)) continue;
                token.value = value;
            }
            else
            {
                int value{};
                if (!registry.GetMetric(key, value)) continue;
                token.value = value;
            }
            ThemeTokenRegistry defaults;
            const ThemePalette defaultPalette{};
            const ThemeMetrics defaultMetrics{};
            if (defaults.Import(defaultPalette, defaultMetrics))
            {
                COLORREF defaultColor{};
                int defaultMetric{};
                if (std::holds_alternative<COLORREF>(token.value) &&
                    defaults.GetColor(key, defaultColor) && defaultColor == std::get<COLORREF>(token.value))
                    token.source = ThemeDesignerValueSource::Default;
                else if (std::holds_alternative<int>(token.value) &&
                    defaults.GetMetric(key, defaultMetric) && defaultMetric == std::get<int>(token.value))
                    token.source = ThemeDesignerValueSource::Default;
                else token.source = ThemeDesignerValueSource::Custom;
            }
            result.push_back(std::move(token));
        }
        return result;
    }

    bool ThemeDesignerModel::SelectToken(std::string_view key)
    {
        const auto keys = AllTokenKeys();
        if (std::find(keys.begin(), keys.end(), key) == keys.end()) return false;
        m_selectedToken.assign(key);
        return true;
    }

    bool ThemeDesignerModel::UpdateToken(std::string_view key, const ThemeDesignerValue& value)
    {
        if (!m_manager) return false;
        Snapshot before;
        if (!Capture(before)) return false;
        ThemeTokenRegistry candidate = before.tokens;
        bool accepted = false;
        if (std::holds_alternative<COLORREF>(value))
            accepted = candidate.SetColor(key, std::get<COLORREF>(value));
        else
            accepted = candidate.SetMetric(key, std::get<int>(value));
        if (!accepted || !candidate.Validate() || !m_manager->ImportTokens(candidate)) return false;
        if (!CommitMutation(before)) return false;
        m_selectedToken.assign(key);
        return true;
    }

    bool ThemeDesignerModel::ResetToken(std::string_view key)
    {
        if (!m_manager) return false;
        ThemeTokenRegistry defaults;
        // Defaults are obtained from the canonical ThemePalette/ThemeMetrics constructors.
        ThemePalette palette{};
        ThemeMetrics metrics{};
        if (!defaults.Import(palette, metrics)) return false;
        COLORREF color{};
        int metric{};
        if (defaults.GetColor(key, color)) return UpdateToken(key, ThemeDesignerValue{color});
        if (defaults.GetMetric(key, metric)) return UpdateToken(key, ThemeDesignerValue{metric});
        return false;
    }

    bool ThemeDesignerModel::SelectWidget(std::string_view stableKey)
    {
        if (stableKey.empty() || stableKey.size() > 1024) return false;
        m_selectedWidget.assign(stableKey);
        return true;
    }

    const ThemeWidgetStyle* ThemeDesignerModel::SelectedWidgetStyle() const noexcept
    {
        return m_manager && !m_selectedWidget.empty() ? m_manager->FindWidgetStyle(m_selectedWidget) : nullptr;
    }

    bool ThemeDesignerModel::UpdateWidgetStyle(const ThemeWidgetStyle& style)
    {
        if (!m_manager || m_selectedWidget.empty()) return false;
        Snapshot before;
        if (!Capture(before) || !m_manager->SetWidgetStyle(m_selectedWidget, style)) return false;
        return CommitMutation(before);
    }

    bool ThemeDesignerModel::UpdateWidgetStateStyle(WidgetVisualState state, const WidgetStylePatch& patch)
    {
        if (!m_manager || m_selectedWidget.empty() || state >= WidgetVisualState::Count) return false;
        Snapshot before;
        if (!Capture(before) || !m_manager->SetWidgetStateStyle(m_selectedWidget, state, patch)) return false;
        return CommitMutation(before);
    }

    bool ThemeDesignerModel::ResetSelectedWidget()
    {
        if (!m_manager || m_selectedWidget.empty()) return false;
        Snapshot before;
        if (!Capture(before) || !m_manager->RemoveWidgetStyle(m_selectedWidget)) return false;
        return CommitMutation(before);
    }

    bool ThemeDesignerModel::Undo()
    {
        if (!CanUndo()) return false;
        const auto& target = m_history[m_historyCursor - 1].first;
        if (!Restore(target)) return false;
        --m_historyCursor;
        return true;
    }

    bool ThemeDesignerModel::Redo()
    {
        if (!CanRedo()) return false;
        const auto& target = m_history[m_historyCursor].second;
        if (!Restore(target)) return false;
        ++m_historyCursor;
        return true;
    }

    bool ThemeDesignerModel::HasUnsavedChanges() const noexcept
    {
        Snapshot current;
        if (!Capture(current)) return true;
        if (current.widgetStyles.size() != m_saved.widgetStyles.size() ||
            current.widgetStates.size() != m_saved.widgetStates.size()) return true;
        for (const auto& [key, style] : current.widgetStyles)
        {
            const auto found = m_saved.widgetStyles.find(key);
            if (found == m_saved.widgetStyles.end() || !SameStyle(style, found->second)) return true;
        }
        const auto describeStateEntry = [](const WidgetStylingEngine::Entry& entry)
        {
            const auto color = [](COLORREF value)
            {
                return value == CLR_INVALID ? std::string("inherit") :
                    ValueText(ThemeDesignerValue{value});
            };
            std::ostringstream out;
            out << "active=" << static_cast<unsigned>(entry.active);
            for (std::size_t i = 0; i < entry.styles.size(); ++i)
            {
                const auto& patch = entry.styles[i];
                if (patch.IsEmpty()) continue;
                out << ";state[" << i << "]={bg:" << color(patch.background)
                    << ",fg:" << color(patch.foreground)
                    << ",border:" << color(patch.border)
                    << ",borderThickness:" << patch.borderThickness
                    << ",cornerRadius:" << patch.cornerRadius << "}";
            }
            return out.str();
        };
        for (const auto& [key, entry] : current.widgetStates)
        {
            const auto found = m_saved.widgetStates.find(key);
            if (found == m_saved.widgetStates.end() || entry.active != found->second.active) return true;
            for (std::size_t i = 0; i < entry.styles.size(); ++i)
            {
                const auto& x = entry.styles[i]; const auto& y = found->second.styles[i];
                if (x.background != y.background || x.foreground != y.foreground ||
                    x.border != y.border || x.borderThickness != y.borderThickness ||
                    x.cornerRadius != y.cornerRadius) return true;
            }
        }
        for (const auto& key : AllTokenKeys())
        {
            COLORREF xColor{}, yColor{}; int xMetric{}, yMetric{};
            if (current.tokens.GetColor(key, xColor))
            {
                if (!m_saved.tokens.GetColor(key, yColor) || xColor != yColor) return true;
            }
            else if (current.tokens.GetMetric(key, xMetric))
            {
                if (!m_saved.tokens.GetMetric(key, yMetric) || xMetric != yMetric) return true;
            }
        }
        return false;
    }

    bool ThemeDesignerModel::IsValid() const noexcept
    {
        ThemeTokenRegistry tokens;
        return m_manager && m_manager->ExportTokens(tokens) && tokens.Validate();
    }

    std::vector<ThemeDesignerDifference> ThemeDesignerModel::Compare() const
    {
        std::vector<ThemeDesignerDifference> differences;
        Snapshot current;
        if (!Capture(current)) return differences;
        for (const auto& key : AllTokenKeys())
        {
            COLORREF oldColor{}, newColor{}; int oldMetric{}, newMetric{};
            if (m_saved.tokens.GetColor(key, oldColor) && current.tokens.GetColor(key, newColor))
            {
                if (oldColor != newColor)
                    differences.push_back({key, CategoryFor(key), ValueText(ThemeDesignerValue{oldColor}), ValueText(ThemeDesignerValue{newColor})});
            }
            else if (m_saved.tokens.GetMetric(key, oldMetric) && current.tokens.GetMetric(key, newMetric))
            {
                if (oldMetric != newMetric)
                    differences.push_back({key, CategoryFor(key), ValueText(ThemeDesignerValue{oldMetric}), ValueText(ThemeDesignerValue{newMetric})});
            }
        }
        const auto describeStyle = [](const ThemeWidgetStyle& style)
        {
            std::ostringstream out;
            out << "bg=" << style.background << ";fg=" << style.foreground << ";border=" << style.border
                << ";hover=" << style.hover << ";pressed=" << style.pressed
                << ";borderThickness=" << style.borderThickness << ";radius=" << style.cornerRadius
                << ";fontPoints=" << style.fontPoints << ";fontWeight=" << style.fontWeight
                << ";width=" << style.width << ";height=" << style.height
                << ";fontFace=" << std::string(style.fontFace.begin(), style.fontFace.end())
                << ";enabled=" << style.enabled << ";visible=" << style.visible;
            return out.str();
        };
        for (const auto& [key, style] : current.widgetStyles)
        {
            const auto old = m_saved.widgetStyles.find(key);
            if (old == m_saved.widgetStyles.end() || !SameStyle(style, old->second))
                differences.push_back({"widget:" + key, ThemeDesignerCategory::Components,
                    old == m_saved.widgetStyles.end() ? "<inherited>" : describeStyle(old->second),
                    describeStyle(style)});
        }
        for (const auto& [key, style] : m_saved.widgetStyles)
            if (!current.widgetStyles.contains(key))
                differences.push_back({"widget:" + key, ThemeDesignerCategory::Components, describeStyle(style), "<inherited>"});
        for (const auto& [key, entry] : current.widgetStates)
        {
            const auto old = m_saved.widgetStates.find(key);
            bool changed = old == m_saved.widgetStates.end();
            if (!changed)
            {
                changed = entry.active != old->second.active;
                for (std::size_t i = 0; !changed && i < entry.styles.size(); ++i)
                {
                    const auto& x = entry.styles[i]; const auto& y = old->second.styles[i];
                    changed = x.background != y.background || x.foreground != y.foreground ||
                        x.border != y.border || x.borderThickness != y.borderThickness ||
                        x.cornerRadius != y.cornerRadius;
                }
            }
            if (changed)
                differences.push_back({"widget_states:" + key, ThemeDesignerCategory::States,
                    old == m_saved.widgetStates.end() ? "<default>" : describeStateEntry(old->second),
                    describeStateEntry(entry)});
        }
        for (const auto& [key, entry] : m_saved.widgetStates)
            if (!current.widgetStates.contains(key))
                differences.push_back({"widget_states:" + key, ThemeDesignerCategory::States,
                    describeStateEntry(entry), "<default>"});
        return differences;
    }
}
