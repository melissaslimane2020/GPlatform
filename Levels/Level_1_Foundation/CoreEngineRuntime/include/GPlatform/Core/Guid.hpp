#pragma once

#include <array>
#include <cstddef>
#include <random>
#include <string>

namespace GPlatform::Core
{
    // Creates a canonical RFC 4122 version-4 UUID string for persistent project
    // and asset identities. This identifier is not a secret or an auth token.
    [[nodiscard]] inline std::string NewGuid()
    {
        std::array<unsigned char, 16> bytes{};
        std::random_device random;
        for (auto& value : bytes)
            value = static_cast<unsigned char>(random() & 0xffu);

        bytes[6] = static_cast<unsigned char>((bytes[6] & 0x0fu) | 0x40u);
        bytes[8] = static_cast<unsigned char>((bytes[8] & 0x3fu) | 0x80u);

        constexpr char digits[] = "0123456789abcdef";
        std::string result;
        result.reserve(36);
        for (std::size_t i = 0; i < bytes.size(); ++i)
        {
            if (i == 4 || i == 6 || i == 8 || i == 10)
                result.push_back('-');
            result.push_back(digits[(bytes[i] >> 4u) & 0x0fu]);
            result.push_back(digits[bytes[i] & 0x0fu]);
        }
        return result;
    }
}
