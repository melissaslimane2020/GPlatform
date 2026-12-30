#pragma once

#include "Engine/Memory/LinearArena.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/EntityTargetResolver.hpp"

#include <atomic>
#include <cstddef>
#include <string>
#include <vector>

namespace GPlatform::Scene
{
    struct CommandPermissionContext;
    enum class SceneCommandKind
    {
        CreateEntity,
        RenameEntity,
        SetPosition,
        Translate,
        SetRotation,
        SetScale,
        ResetTransform
    };

    struct SceneCommand
    {
        SceneCommandKind kind = SceneCommandKind::SetPosition;
        std::wstring text;
        float values[3]{};
        bool specified[3]{};
        std::size_t line = 1;
        std::size_t column = 1;
    };

    struct SceneCommandDiagnostic
    {
        std::size_t line = 1;
        std::size_t column = 1;
        std::wstring message;
    };

    struct SceneCommandParseResult
    {
        std::vector<SceneCommand> commands;
        std::vector<SceneCommandDiagnostic> diagnostics;
        [[nodiscard]] bool Succeeded() const noexcept { return diagnostics.empty(); }
    };

    // Parses natural-language command lines into a validated, typed command AST.
    // Parsing is side-effect free: no scene/world mutation occurs here.
    class SceneCommandParser final
    {
    public:
        [[nodiscard]] static SceneCommandParseResult Parse(const std::wstring& instructions);
    };

    struct SceneCommandReport
    {
        std::size_t appliedCommands = 0;
        std::size_t rejectedCommands = 0;
        std::size_t parsedCommands = 0;
        EntityId selectedEntity = 0;
        std::vector<SceneCommandDiagnostic> diagnostics;
        std::wstring summary;
    };

    // Calls targeting the same Scene are serialized. An optional cancellation
    // flag may be set from another thread; when observed before commit, the
    // active transaction is rolled back and the report identifies cancellation.
    class SceneCommandProcessor final
    {
    public:
        // Security-enforced entry point. The context must come from trusted authentication.
        [[nodiscard]] static SceneCommandReport ApplyAuthorized(
            const std::wstring& instructions,
            Scene& scene,
            EntityId selectedEntity,
            const CommandPermissionContext& permission,
            Engine::LinearArena* scratchMemory = nullptr,
            const std::atomic_bool* cancellation = nullptr);

        // Privileged internal path. User-originated commands must use ApplyAuthorized.
        [[nodiscard]] static SceneCommandReport Apply(
            const std::wstring& instructions,
            Scene& scene,
            EntityId selectedEntity,
            Engine::LinearArena* scratchMemory = nullptr,
            const std::atomic_bool* cancellation = nullptr);

        [[nodiscard]] static SceneCommandReport Apply(
            const std::wstring& instructions,
            Scene& scene,
            const EntityTargetQuery& target,
            Engine::LinearArena* scratchMemory = nullptr,
            const std::atomic_bool* cancellation = nullptr);
    };
}
