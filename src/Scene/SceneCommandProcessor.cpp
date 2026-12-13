#include "GPlatform/Scene/SceneCommandProcessor.hpp"

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <optional>
#include <memory>
#include <sstream>
#include <string_view>
#include <utility>

namespace GPlatform::Scene
{
    namespace
    {
        std::string EncodeUtf8(const std::wstring& value, Core::LinearArena& scratch)
        {
            const int required = WideCharToMultiByte(CP_UTF8, 0, value.data(),
                static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
            if (required <= 0) return {};
            auto* buffer = static_cast<char*>(scratch.Allocate(static_cast<std::size_t>(required) + 1, alignof(char)));
            if (WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                buffer, required, nullptr, nullptr) != required) return {};
            buffer[required] = '\0';
            return std::string(buffer, static_cast<std::size_t>(required));
        }

        std::wstring Lowercase(std::wstring value)
        {
            std::transform(value.begin(), value.end(), value.begin(),
                [](const wchar_t character) { return static_cast<wchar_t>(std::towlower(character)); });
            return value;
        }

        std::optional<float> ReadAxis(const std::wstring& line, const wchar_t axis)
        {
            const std::wstring key{axis, L'='};
            const auto position = line.find(key);
            if (position == std::wstring::npos) return std::nullopt;

            const wchar_t* start = line.c_str() + position + key.size();
            wchar_t* end = nullptr;
            const float value = std::wcstof(start, &end);
            if (end == start || !std::isfinite(value)) return std::nullopt;
            return value;
        }

        std::wstring ReadName(const std::wstring& line, const std::wstring_view loweredLine)
        {
            const auto position = loweredLine.find(L"name=");
            if (position == std::wstring_view::npos) return {};
            std::wstring name = line.substr(position + 5);
            const auto first = name.find_first_not_of(L" \t\r");
            if (first == std::wstring::npos) return {};
            const auto last = name.find_last_not_of(L" \t\r");
            return name.substr(first, last - first + 1);
        }

        bool ContainsAny(const std::wstring& line, const std::wstring_view first,
            const std::wstring_view second, const std::wstring_view third = {})
        {
            return line.find(first) != std::wstring::npos ||
                line.find(second) != std::wstring::npos ||
                (!third.empty() && line.find(third) != std::wstring::npos);
        }

        bool ApplyVector(const std::wstring& line, float (&target)[3])
        {
            bool changed = false;
            constexpr wchar_t axes[]{L'x', L'y', L'z'};
            for (int i = 0; i < 3; ++i)
            {
                const auto value = ReadAxis(line, axes[i]);
                if (!value) continue;
                target[i] = *value;
                changed = true;
            }
            return changed;
        }
    }

    SceneCommandReport SceneCommandProcessor::Apply(
        const std::wstring& instructions, Scene& scene, const EntityId selectedEntity,
        Core::LinearArena* scratchMemory)
    {
        std::unique_ptr<Core::LinearArena> ownedScratch;
        if (!scratchMemory) ownedScratch = std::make_unique<Core::LinearArena>(64 * 1024);
        Core::LinearArena& scratch = scratchMemory ? *scratchMemory : *ownedScratch;
        SceneCommandReport report{};
        report.selectedEntity = selectedEntity;
        std::wistringstream lines(instructions);
        std::wstring line;

        while (std::getline(lines, line))
        {
            const auto first = line.find_first_not_of(L" \t\r");
            if (first == std::wstring::npos) continue;
            line.erase(0, first);
            const auto lowered = Lowercase(line);

            const bool createCube = ContainsAny(lowered, L"create cube", L"create a cube", L"add cube") ||
                ContainsAny(lowered, L"add a cube", L"أنشئ مكعب", L"انشئ مكعب") ||
                ContainsAny(lowered, L"أضف مكعب", L"اضف مكعب", L"اصنع مكعب");
            const bool createEntity = ContainsAny(lowered, L"create entity", L"add entity", L"create object") ||
                ContainsAny(lowered, L"add object", L"أنشئ كائن", L"انشئ كائن") ||
                ContainsAny(lowered, L"إنشاء كائن", L"انشاء كائن", L"أنشئ مجسم");

            if (createCube || createEntity)
            {
                std::wstring name = ReadName(line, lowered);
                if (name.empty()) name = createCube ? L"Cube" : L"Entity";
                report.selectedEntity = scene.world.CreateEntity(EncodeUtf8(name, scratch));
                ++report.appliedCommands;
                continue;
            }

            auto* entity = scene.world.FindEntity(report.selectedEntity);
            auto* transform = scene.world.GetComponent<TransformComponent>(report.selectedEntity);
            if (lowered.find(L"rename") != std::wstring::npos ||
                lowered.find(L"إعادة تسمية") != std::wstring::npos)
            {
                const auto name = ReadName(line, lowered);
                if (entity && !name.empty())
                {
                    entity->name = EncodeUtf8(name, scratch);
                    ++report.appliedCommands;
                }
                else ++report.rejectedCommands;
                continue;
            }

            if (lowered.find(L"reset transform") != std::wstring::npos ||
                lowered.find(L"إعادة التحويل") != std::wstring::npos)
            {
                if (transform)
                {
                    *transform = TransformComponent{};
                    ++report.appliedCommands;
                }
                else ++report.rejectedCommands;
                continue;
            }

            if (lowered.find(L"move") != std::wstring::npos ||
                lowered.find(L"position") != std::wstring::npos ||
                lowered.find(L"حرك") != std::wstring::npos ||
                lowered.find(L"تحريك") != std::wstring::npos)
            {
                if (transform && ApplyVector(line, transform->position)) ++report.appliedCommands;
                else ++report.rejectedCommands;
                continue;
            }

            if (lowered.find(L"rotate") != std::wstring::npos ||
                lowered.find(L"rotation") != std::wstring::npos ||
                lowered.find(L"دوران") != std::wstring::npos ||
                lowered.find(L"تدوير") != std::wstring::npos)
            {
                if (transform && ApplyVector(line, transform->rotation)) ++report.appliedCommands;
                else ++report.rejectedCommands;
                continue;
            }

            if (lowered.find(L"scale") != std::wstring::npos ||
                lowered.find(L"حجم") != std::wstring::npos ||
                lowered.find(L"تحجيم") != std::wstring::npos)
            {
                if (transform && ApplyVector(line, transform->scale)) ++report.appliedCommands;
                else ++report.rejectedCommands;
                continue;
            }

            ++report.rejectedCommands;
        }

        if (report.appliedCommands > 0)
        {
            scene.dirty = true;
            scene.world.NotifyEntityChanged(report.selectedEntity);
            scene.world.NotifyComponentChanged<TransformComponent>(report.selectedEntity);
        }
        report.summary = std::to_wstring(report.appliedCommands) + L" command(s) applied; " +
            std::to_wstring(report.rejectedCommands) + L" unsupported or invalid command(s).";
        return report;
    }
}
