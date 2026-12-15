#include "GPlatform/Scene/SceneCommandProcessor.hpp"

#include <cassert>
#include <cmath>

using namespace GPlatform::Scene;

int main()
{
    {
        const auto parsed = SceneCommandParser::Parse(
            L"create entity name=\"Guard Alpha\"; move x=1.25 y=-2 z=3\n"
            L"translate 1 2 3\n"
            L"rotate x=0 y=1.5708 z=0\n"
            L"scale x=1 y=2 z=1\n"
            L"rename name=\"Guard Prime\"\n"
            L"reset transform\n"
            L"set position x=9");
        assert(parsed.Succeeded());
        assert(parsed.commands.size() == 8);
        assert(parsed.commands[0].kind == SceneCommandKind::CreateEntity);
        assert(parsed.commands[0].text == L"Guard Alpha");
        assert(parsed.commands[1].kind == SceneCommandKind::SetPosition);
        assert(parsed.commands[1].specified[0] && parsed.commands[1].specified[1] && parsed.commands[1].specified[2]);
        assert(std::abs(parsed.commands[1].values[0] - 1.25f) < 0.0001f);
        assert(parsed.commands[2].kind == SceneCommandKind::Translate);
        assert(parsed.commands[3].kind == SceneCommandKind::SetRotation);
        assert(parsed.commands[4].kind == SceneCommandKind::SetScale);
        assert(parsed.commands[5].kind == SceneCommandKind::RenameEntity);
        assert(parsed.commands[5].text == L"Guard Prime");
        assert(parsed.commands[6].kind == SceneCommandKind::ResetTransform);
        assert(parsed.commands[7].kind == SceneCommandKind::SetPosition);
        assert(parsed.commands[7].specified[0] && parsed.commands[7].values[0] == 9.0f);
    }

    {
        const auto parsed = SceneCommandParser::Parse(
            L"أنشئ كائن name=\"حارس\"; حرك x=1");
        assert(parsed.Succeeded());
        assert(parsed.commands.size() == 2);
        assert(parsed.commands[0].text == L"حارس");
        assert(parsed.commands[1].kind == SceneCommandKind::SetPosition);
    }

    {
        const auto parsed = SceneCommandParser::Parse(
            L"move x=nan\nmove x=1 x=2\nteleport x=4\ncreate entity\nrename name=\"unfinished");
        assert(!parsed.Succeeded());
        assert(parsed.commands.empty());
        assert(parsed.diagnostics.size() == 5);
        assert(parsed.diagnostics[0].line == 1);
        assert(parsed.diagnostics[1].line == 2);
        assert(parsed.diagnostics[2].message == L"Unknown command verb.");
        assert(parsed.diagnostics[4].line == 5);
    }

    {
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("Existing");
        scene.world.AddComponent<TransformComponent>(entity);
        const auto report = SceneCommandProcessor::Apply(
            L"move x=1 y=2 z=3\ntranslate 2 0 -1", scene, entity);
        assert(report.parsedCommands == 2);
        assert(report.appliedCommands == 2);
        assert(report.rejectedCommands == 0);
        const auto* transform = scene.world.GetComponent<TransformComponent>(entity);
        assert(transform != nullptr);
        assert(std::abs(transform->position[0] - 3.0f) < 0.0001f);
        assert(std::abs(transform->position[1] - 2.0f) < 0.0001f);
        assert(std::abs(transform->position[2] - 2.0f) < 0.0001f);
        assert(scene.dirty);
    }

    return 0;
}
