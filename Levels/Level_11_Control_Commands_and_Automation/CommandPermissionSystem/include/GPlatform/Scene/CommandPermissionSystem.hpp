#pragma once

#include "GPlatform/Scene/SceneCommandProcessor.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace GPlatform::Scene
{
    enum class CommandRole : std::uint8_t { Viewer, Editor, Builder, Administrator };

    enum class CommandPermission : std::uint32_t
    {
        None = 0,
        RenameEntity = 1u << 0,
        TransformEntity = 1u << 1,
        CreateEntity = 1u << 2,
        All = (1u << 0) | (1u << 1) | (1u << 2)
    };

    constexpr CommandPermission operator|(CommandPermission left, CommandPermission right) noexcept
    {
        return static_cast<CommandPermission>(static_cast<std::uint32_t>(left) |
            static_cast<std::uint32_t>(right));
    }

    constexpr CommandPermission operator&(CommandPermission left, CommandPermission right) noexcept
    {
        return static_cast<CommandPermission>(static_cast<std::uint32_t>(left) &
            static_cast<std::uint32_t>(right));
    }

    struct CommandPermissionContext
    {
        // Populate this identity and role only from the application's trusted
        // authentication/session layer; never from command text or UI input.
        std::string subjectId;
        CommandRole role = CommandRole::Viewer;
        CommandPermission granted = CommandPermission::None;
        CommandPermission denied = CommandPermission::None;
        std::vector<EntityId> allowedEntityIds;
        bool restrictEntityScope = true;
    };

    struct CommandPermissionDecision
    {
        bool allowed = false;
        std::size_t commandIndex = 0;
        std::wstring reason;
    };

    class CommandPermissionEvaluator final
    {
    public:
        [[nodiscard]] static CommandPermissionDecision Authorize(
            const std::vector<SceneCommand>& commands,
            const CommandPermissionContext& context,
            EntityId selectedEntity)
        {
            if (!IsValidRole(context.role))
                return {false, 0, L"Command execution denied: the subject role is unknown."};

            constexpr auto knownPermissions = static_cast<std::uint32_t>(CommandPermission::All);
            const auto grantedBits = static_cast<std::uint32_t>(context.granted);
            const auto deniedBits = static_cast<std::uint32_t>(context.denied);
            if (((grantedBits | deniedBits) & ~knownPermissions) != 0)
                return {false, 0, L"Command execution denied: the permission context contains unknown permission bits."};

            if (context.subjectId.empty())
                return {false, 0, L"Command execution denied: authenticated subject identity is missing."};
            if (commands.empty())
                return {false, 0, L"Command execution denied: there are no commands to authorize."};

            EntityId activeEntity = selectedEntity;
            bool createdInBatch = false;
            for (std::size_t index = 0; index < commands.size(); ++index)
            {
                const auto& command = commands[index];
                CommandPermission required = CommandPermission::None;
                switch (command.kind)
                {
                case SceneCommandKind::CreateEntity:
                    required = CommandPermission::CreateEntity;
                    break;
                case SceneCommandKind::RenameEntity:
                    required = CommandPermission::RenameEntity;
                    break;
                case SceneCommandKind::SetPosition:
                case SceneCommandKind::Translate:
                case SceneCommandKind::SetRotation:
                case SceneCommandKind::SetScale:
                case SceneCommandKind::ResetTransform:
                    required = CommandPermission::TransformEntity;
                    break;
                default:
                    return {false, index, L"Command execution denied: unknown operation type."};
                }

                const auto bit = static_cast<std::uint32_t>(required);
                const auto denied = static_cast<std::uint32_t>(context.denied);
                const auto granted = static_cast<std::uint32_t>(context.granted);
                const auto role = RolePermissions(context.role);
                if ((denied & bit) != 0 || ((granted | role) & bit) == 0)
                    return {false, index, L"Command execution denied: the user's role or explicit grants do not permit this operation."};

                if (command.kind == SceneCommandKind::CreateEntity)
                {
                    activeEntity = 0;
                    createdInBatch = true;
                    continue;
                }

                if (!createdInBatch && context.restrictEntityScope &&
                    (activeEntity == 0 || !Contains(context.allowedEntityIds, activeEntity)))
                    return {false, index, L"Command execution denied: the target entity is outside the user's permitted scope."};
            }

            return {true, commands.size(), L"All commands are authorized for this user and target scope."};
        }

    private:
        [[nodiscard]] static constexpr bool IsValidRole(CommandRole role) noexcept
        {
            switch (role)
            {
            case CommandRole::Viewer:
            case CommandRole::Editor:
            case CommandRole::Builder:
            case CommandRole::Administrator:
                return true;
            }
            return false;
        }

        [[nodiscard]] static constexpr std::uint32_t RolePermissions(CommandRole role) noexcept
        {
            switch (role)
            {
            case CommandRole::Viewer: return 0;
            case CommandRole::Editor:
                return static_cast<std::uint32_t>(CommandPermission::RenameEntity) |
                    static_cast<std::uint32_t>(CommandPermission::TransformEntity);
            case CommandRole::Builder:
                return static_cast<std::uint32_t>(CommandPermission::RenameEntity) |
                    static_cast<std::uint32_t>(CommandPermission::TransformEntity) |
                    static_cast<std::uint32_t>(CommandPermission::CreateEntity);
            case CommandRole::Administrator:
                return static_cast<std::uint32_t>(CommandPermission::All);
            }
            return 0;
        }

        [[nodiscard]] static bool Contains(const std::vector<EntityId>& ids, EntityId id) noexcept
        {
            for (const auto candidate : ids) if (candidate == id) return true;
            return false;
        }
    };
}
