#pragma once

#include <cerrno>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <string>
#include <string_view>
#include <utility>
#include <unordered_set>
#include <vector>

namespace GPlatform::Scene
{
    enum class CommandParameterType
    {
        String, Number, Length, Angle, Percentage, Boolean, Color
    };

    enum class CommandParameterUnit
    {
        None, Meter, Centimeter, Millimeter, Radian, Degree, Percent
    };

    struct CommandParameter
    {
        std::wstring name;
        std::wstring rawValue;
        CommandParameterType type = CommandParameterType::String;
        CommandParameterUnit unit = CommandParameterUnit::None;
        double numericValue = 0.0; // Length is normalized to meters; angle to radians.
        bool booleanValue = false;
        std::size_t column = 1;
    };

    struct CommandParameterDiagnostic
    {
        std::size_t column = 1;
        std::wstring message;
    };

    struct CommandParameterExtractionResult
    {
        std::vector<CommandParameter> parameters;
        std::vector<CommandParameterDiagnostic> diagnostics;
        [[nodiscard]] bool Succeeded() const noexcept { return diagnostics.empty(); }
        [[nodiscard]] const CommandParameter* Find(std::wstring_view name) const noexcept
        {
            for (const auto& parameter : parameters)
                if (parameter.name == name) return &parameter;
            return nullptr;
        }
    };

    // Extracts typed key=value parameters without executing or mutating a scene.
    // Accepted values: finite numbers, m/cm/mm, rad/deg, percentages, booleans,
    // quoted/unquoted strings, and #RRGGBB/#RRGGBBAA colors.
    class CommandParameterExtractor final
    {
    public:
        [[nodiscard]] static CommandParameterExtractionResult Extract(std::wstring_view input)
        {
            CommandParameterExtractionResult result;
            std::unordered_set<std::wstring> names;
            std::size_t cursor = 0;
            while (cursor < input.size())
            {
                while (cursor < input.size() &&
                    (std::iswspace(input[cursor]) || input[cursor] == L',')) ++cursor;
                if (cursor == input.size()) break;

                const std::size_t tokenColumn = cursor + 1;
                const std::size_t nameStart = cursor;
                while (cursor < input.size() &&
                    (std::iswalnum(input[cursor]) || input[cursor] == L'_' || input[cursor] == L'-')) ++cursor;
                if (cursor == nameStart || cursor >= input.size() || input[cursor] != L'=')
                {
                    result.diagnostics.push_back({tokenColumn, L"Expected parameter in name=value form."});
                    break;
                }

                std::wstring name(input.substr(nameStart, cursor - nameStart));
                ++cursor;
                if (!names.insert(name).second)
                {
                    result.diagnostics.push_back({tokenColumn, L"Duplicate parameter name."});
                    break;
                }

                std::wstring value;
                if (cursor < input.size() && (input[cursor] == L'"' || input[cursor] == L'\''))
                {
                    const wchar_t quote = input[cursor++];
                    bool closed = false;
                    while (cursor < input.size())
                    {
                        const wchar_t c = input[cursor++];
                        if (c == quote) { closed = true; break; }
                        if (c == L'\\' && cursor < input.size() &&
                            (input[cursor] == quote || input[cursor] == L'\\'))
                            value.push_back(input[cursor++]);
                        else value.push_back(c);
                    }
                    if (!closed)
                    {
                        result.diagnostics.push_back({tokenColumn, L"Unterminated quoted parameter value."});
                        break;
                    }
                }
                else
                {
                    const std::size_t valueStart = cursor;
                    while (cursor < input.size() && !std::iswspace(input[cursor]) && input[cursor] != L',') ++cursor;
                    value.assign(input.substr(valueStart, cursor - valueStart));
                }

                if (value.empty())
                {
                    result.diagnostics.push_back({tokenColumn, L"Parameter value cannot be empty."});
                    break;
                }

                CommandParameter parameter;
                parameter.name = std::move(name);
                parameter.rawValue = value;
                parameter.column = tokenColumn;
                if (value.front() == L'#' && (value.size() == 7 || value.size() == 9))
                {
                    bool valid = true;
                    for (std::size_t i = 1; i < value.size(); ++i)
                        valid = valid && std::iswxdigit(value[i]);
                    if (!valid)
                    {
                        result.diagnostics.push_back({tokenColumn, L"Color must use #RRGGBB or #RRGGBBAA hexadecimal notation."});
                        break;
                    }
                    parameter.type = CommandParameterType::Color;
                }
                else if (value == L"true" || value == L"false" ||
                    value == L"TRUE" || value == L"FALSE")
                {
                    parameter.type = CommandParameterType::Boolean;
                    parameter.booleanValue = value == L"true" || value == L"TRUE";
                }
                else
                {
                    std::wstring numericText = value;
                    CommandParameterUnit unit = CommandParameterUnit::None;
                    CommandParameterType type = CommandParameterType::Number;
                    const auto endsWith = [&numericText](std::wstring_view suffix)
                    {
                        return numericText.size() >= suffix.size() &&
                            numericText.compare(numericText.size() - suffix.size(), suffix.size(), suffix) == 0;
                    };
                    if (endsWith(L"cm")) { unit = CommandParameterUnit::Centimeter; type = CommandParameterType::Length; numericText.resize(numericText.size() - 2); }
                    else if (endsWith(L"mm")) { unit = CommandParameterUnit::Millimeter; type = CommandParameterType::Length; numericText.resize(numericText.size() - 2); }
                    else if (endsWith(L"m")) { unit = CommandParameterUnit::Meter; type = CommandParameterType::Length; numericText.pop_back(); }
                    else if (endsWith(L"deg")) { unit = CommandParameterUnit::Degree; type = CommandParameterType::Angle; numericText.resize(numericText.size() - 3); }
                    else if (endsWith(L"rad")) { unit = CommandParameterUnit::Radian; type = CommandParameterType::Angle; numericText.resize(numericText.size() - 3); }
                    else if (endsWith(L"%")) { unit = CommandParameterUnit::Percent; type = CommandParameterType::Percentage; numericText.pop_back(); }

                    wchar_t* end = nullptr;
                    errno = 0;
                    const double parsed = std::wcstod(numericText.c_str(), &end);
                    if (end != numericText.c_str() && *end == L'\0' && errno != ERANGE && std::isfinite(parsed))
                    {
                        parameter.type = type;
                        parameter.unit = unit;
                        parameter.numericValue = parsed;
                        if (unit == CommandParameterUnit::Centimeter) parameter.numericValue /= 100.0;
                        else if (unit == CommandParameterUnit::Millimeter) parameter.numericValue /= 1000.0;
                        else if (unit == CommandParameterUnit::Degree) parameter.numericValue *= 0.017453292519943295;
                    }
                    else if (unit != CommandParameterUnit::None)
                    {
                        result.diagnostics.push_back({tokenColumn, L"Numeric parameter contains an invalid or non-finite value."});
                        break;
                    }
                    else
                    {
                        parameter.type = CommandParameterType::String;
                    }
                }
                result.parameters.push_back(std::move(parameter));
            }
            return result;
        }
    };
}
