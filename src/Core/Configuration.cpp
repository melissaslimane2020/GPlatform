#include "GPlatform/Core/Configuration.hpp"

#include <charconv>
#include <cctype>
#include <fstream>
#include <string>
#include <utility>

namespace GPlatform::Core
{
    namespace
    {
        std::string Trim(std::string value)
        {
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) return {};
            const auto last = value.find_last_not_of(" \t\r\n");
            return value.substr(first, last - first + 1);
        }
    }

    bool Configuration::Load(const std::filesystem::path& path)
    {
        std::ifstream input(path);
        if (!input) return false;
        std::unordered_map<std::string, std::string> parsed;
        std::string line;
        while (std::getline(input, line))
        {
            line = Trim(std::move(line));
            if (line.empty() || line.front() == '#' || line.front() == ';') continue;
            const auto separator = line.find('=');
            if (separator == std::string::npos) return false;
            auto key = Trim(line.substr(0, separator));
            auto value = Trim(line.substr(separator + 1));
            if (key.empty()) return false;
            parsed.insert_or_assign(std::move(key), std::move(value));
        }
        if (input.bad()) return false;
        for (auto& [key, value] : parsed)
            m_values.insert_or_assign(std::move(key), std::move(value));
        return true;
    }

    bool Configuration::Save(const std::filesystem::path& path) const
    {
        std::ofstream output(path, std::ios::trunc);
        if (!output) return false;
        for (const auto& [key, value] : m_values)
            output << key << " = " << value << '\n';
        output.flush();
        return static_cast<bool>(output);
    }

    void Configuration::Set(std::string key, std::string value)
    {
        if (!key.empty()) m_values.insert_or_assign(std::move(key), std::move(value));
    }

    std::string Configuration::Get(std::string_view key, std::string fallback) const
    {
        const auto found = m_values.find(std::string(key));
        return found == m_values.end() ? std::move(fallback) : found->second;
    }

    int Configuration::GetInt(std::string_view key, int fallback) const
    {
        const auto found = m_values.find(std::string(key));
        if (found == m_values.end()) return fallback;
        int value = 0;
        const auto* begin = found->second.data();
        const auto* end = begin + found->second.size();
        const auto result = std::from_chars(begin, end, value);
        return result.ec == std::errc{} && result.ptr == end ? value : fallback;
    }

    bool Configuration::GetBool(std::string_view key, bool fallback) const
    {
        const auto found = m_values.find(std::string(key));
        if (found == m_values.end()) return fallback;
        std::string value = found->second;
        for (auto& character : value)
            character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
        if (value == "true" || value == "1" || value == "yes" || value == "on") return true;
        if (value == "false" || value == "0" || value == "no" || value == "off") return false;
        return fallback;
    }

    bool Configuration::Contains(std::string_view key) const
    {
        return m_values.contains(std::string(key));
    }
}
