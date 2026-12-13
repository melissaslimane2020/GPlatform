#pragma once
#include <Windows.h>
#include <objbase.h>
#include <string>
#include <stdexcept>
#include <iterator>

namespace GPlatform::Core
{
    inline std::string NewGuid()
    {
        GUID guid{};
        if (FAILED(CoCreateGuid(&guid)))
            throw std::runtime_error("CoCreateGuid failed");

        wchar_t buffer[40]{};
        if (StringFromGUID2(guid, buffer, static_cast<int>(std::size(buffer))) == 0)
            throw std::runtime_error("StringFromGUID2 failed");

        std::string result;
        for (const wchar_t ch : std::wstring(buffer))
        {
            if (ch == L'\0') break;
            if (ch == L'{' || ch == L'}' || ch == L'-') continue;
            result.push_back(static_cast<char>(ch));
        }
        return result;
    }
}
