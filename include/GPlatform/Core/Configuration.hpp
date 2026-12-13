#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>

namespace GPlatform::Core
{
    class Configuration final
    {
    public:
        [[nodiscard]] bool Load(const std::filesystem::path& path);
        [[nodiscard]] bool Save(const std::filesystem::path& path) const;
        void Set(std::string key, std::string value);
        [[nodiscard]] std::string Get(std::string_view key, std::string fallback = {}) const;
        [[nodiscard]] int GetInt(std::string_view key, int fallback) const;
        [[nodiscard]] bool GetBool(std::string_view key, bool fallback) const;
        [[nodiscard]] bool Contains(std::string_view key) const;
        void Clear() noexcept { m_values.clear(); }
        [[nodiscard]] std::size_t Count() const noexcept { return m_values.size(); }

    private:
        std::unordered_map<std::string, std::string> m_values;
    };
}
