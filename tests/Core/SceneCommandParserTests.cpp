#include "GPlatform/Scene/SceneCommandProcessor.hpp"
#include "GPlatform/Scene/SceneCommandExecutionTransaction.hpp"
#include "GPlatform/Scene/CommandParameterExtractor.hpp"
#include "GPlatform/Scene/SceneCommandValidation.hpp"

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

    {
        const auto parsed = SceneCommandParser::Parse(
            L"move x=180cm y=-25mm\\nrotate z=90deg");
        assert(parsed.Succeeded());
        assert(parsed.commands.size() == 2);
        assert(std::abs(parsed.commands[0].values[0] - 1.8f) < 0.0001f);
        assert(std::abs(parsed.commands[0].values[1] + 0.025f) < 0.0001f);
        assert(std::abs(parsed.commands[1].values[2] - 1.5707963f) < 0.0001f);
    }
    {
        const auto parsed = CommandParameterExtractor::Extract(
            L"height=180cm noseWidth=12mm rotation=90deg scale=1.25 strength=15% enabled=true label=\"Guard Alpha\" tint=#AABBCC");
        assert(parsed.Succeeded());
        assert(parsed.parameters.size() == 8);
        assert(parsed.Find(L"height")->type == CommandParameterType::Length);
        assert(std::abs(parsed.Find(L"height")->numericValue - 1.8) < 0.000001);
        assert(std::abs(parsed.Find(L"noseWidth")->numericValue - 0.012) < 0.000001);
        assert(std::abs(parsed.Find(L"rotation")->numericValue - 1.57079632679) < 0.000001);
        assert(parsed.Find(L"strength")->type == CommandParameterType::Percentage);
        assert(parsed.Find(L"enabled")->booleanValue);
        assert(parsed.Find(L"label")->rawValue == L"Guard Alpha");
        assert(parsed.Find(L"tint")->type == CommandParameterType::Color);
    }
    {
        const auto parsed = CommandParameterExtractor::Extract(L"x=1 x=2");
        assert(!parsed.Succeeded());
        assert(parsed.parameters.size() == 1);
    }
    {
        const auto parsed = CommandParameterExtractor::Extract(L"height=nan");
        assert(parsed.Succeeded());
        assert(parsed.Find(L"height")->type == CommandParameterType::String);
    }
    {
        const auto parsed = CommandParameterExtractor::Extract(L"height=180cm invalid=12qq");
        assert(parsed.Succeeded());
        assert(parsed.Find(L"invalid")->type == CommandParameterType::String);
    }
    {
        const auto parsed = CommandParameterExtractor::Extract(L"color=#12XZ89");
        assert(!parsed.Succeeded());
    }
    {
        const auto parsed = CommandParameterExtractor::Extract(L"name=\"unterminated");
        assert(!parsed.Succeeded());
    }
    {
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("ValidatorTarget");
        const auto valid = SceneCommandParser::Parse(
            L"move x=10 y=-2; rotate z=90deg; scale x=1.5");
        assert(valid.Succeeded());
        const auto accepted = SceneCommandValidator::Validate(valid.commands, scene, entity);
        assert(accepted.Succeeded());

        const auto invalidScale = SceneCommandParser::Parse(L"scale x=0");
        assert(invalidScale.Succeeded());
        const auto rejected = SceneCommandValidator::Validate(invalidScale.commands, scene, entity);
        assert(!rejected.Succeeded());
        assert(!rejected.diagnostics.empty());
    }

    {
        Scene scene;
        const std::size_t initialEntityCount = scene.world.EntityCount();
        // The first statement is valid, but the second is semantically invalid.
        // The preflight must reject the complete batch before CreateEntity runs.
        const auto report = SceneCommandProcessor::Apply(
            L"create entity name=Temporary\nscale x=0", scene, EntityId{0});
        assert(report.appliedCommands == 0);
        assert(report.rejectedCommands == 2);
        assert(!report.diagnostics.empty());
        assert(scene.world.EntityCount() == initialEntityCount);
        assert(!scene.dirty);
    }

    {
        Scene scene;
        const std::size_t initialEntityCount = scene.world.EntityCount();
        // A parse error after a valid statement must also prevent partial execution.
        const auto report = SceneCommandProcessor::Apply(
            L"create entity name=MustNotExist\nunknown-command", scene, EntityId{0});
        assert(report.appliedCommands == 0);
        assert(report.rejectedCommands >= 2);
        assert(scene.world.EntityCount() == initialEntityCount);
        assert(!scene.dirty);
    }

    {
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("OverflowTarget");
        auto* transform = scene.world.GetComponent<TransformComponent>(entity);
        assert(transform != nullptr);
        transform->position[0] = 999999.0f;
        const auto parsed = SceneCommandParser::Parse(L"translate x=2");
        const auto validation = SceneCommandValidator::Validate(parsed.commands, scene, entity);
        assert(!validation.Succeeded());
    }

    {
        Scene scene;
        const auto parsed = SceneCommandParser::Parse(L"move x=1");
        const auto validation = SceneCommandValidator::Validate(parsed.commands, scene, EntityId{0});
        assert(!validation.Succeeded());
    }

    {
        Scene scene;
        const EntityId target = scene.world.CreateEntity("Before");
        auto* transform = scene.world.GetComponent<TransformComponent>(target);
        assert(transform != nullptr);
        transform->position[0] = 4.0f;
        scene.dirty = false;

        EntityId transient = 0;
        {
            SceneCommandExecutionTransaction transaction(scene, target);
            scene.world.FindEntity(target)->name = "After";
            scene.world.GetComponent<TransformComponent>(target)->position[0] = 99.0f;
            transient = scene.world.CreateEntity("Transient");
            transaction.TrackCreated(transient);
            scene.dirty = true;
            transaction.Rollback();
        }

        assert(scene.world.FindEntity(target) != nullptr);
        assert(scene.world.FindEntity(target)->name == "Before");
        assert(std::abs(scene.world.GetComponent<TransformComponent>(target)->position[0] - 4.0f) < 0.0001f);
        assert(scene.world.FindEntity(transient) == nullptr);
        assert(!scene.dirty);
    }

    {
        Scene scene;
        const EntityId target = scene.world.CreateEntity("Committed");
        {
            SceneCommandExecutionTransaction transaction(scene, target);
            scene.world.FindEntity(target)->name = "Committed Rename";
            transaction.Commit();
        }
        assert(scene.world.FindEntity(target)->name == "Committed Rename");
    }

    {
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("ConditionalTarget");
        scene.world.AddComponent<TransformComponent>(entity);
        const auto report = SceneCommandProcessor::Apply(
            L"IF entity.exists AND transform.position.x == 0\n"
            L"move x=4\n"
            L"ELSE\n"
            L"move x=9\n"
            L"ENDIF", scene, entity);
        assert(report.appliedCommands == 1);
        assert(report.rejectedCommands == 0);
        const auto* transform = scene.world.GetComponent<TransformComponent>(entity);
        assert(transform && std::abs(transform->position[0] - 4.0f) < 0.0001f);
    }

    {
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("BranchTarget");
        scene.world.AddComponent<TransformComponent>(entity);
        const auto report = SceneCommandProcessor::Apply(
            L"IF transform.position.x > 10\n"
            L"rename name=WrongFirst\n"
            L"ELSEIF scene.entity_count >= 1\n"
            L"rename name=CorrectBranch\n"
            L"ELSE\n"
            L"rename name=WrongElse\n"
            L"ENDIF", scene, entity);
        assert(report.appliedCommands == 1);
        assert(scene.world.FindEntity(entity)->name == "CorrectBranch");
    }

    {
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("NoBranch");
        scene.world.AddComponent<TransformComponent>(entity);
        const auto report = SceneCommandProcessor::Apply(
            L"IF entity.exists == false\n"
            L"unknown-command\n"
            L"ENDIF", scene, entity);
        assert(report.appliedCommands == 0);
        assert(report.rejectedCommands == 0);
        assert(scene.world.FindEntity(entity)->name == "NoBranch");
    }

    {
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("InvalidCondition");
        scene.world.AddComponent<TransformComponent>(entity);
        const auto report = SceneCommandProcessor::Apply(
            L"IF transform.position.missing > 0\n"
            L"rename name=MustNotApply\n"
            L"ENDIF", scene, entity);
        assert(report.appliedCommands == 0);
        assert(!report.diagnostics.empty());
        assert(scene.world.FindEntity(entity)->name == "InvalidCondition");
    }

    {
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("UnclosedCondition");
        scene.world.AddComponent<TransformComponent>(entity);
        const auto report = SceneCommandProcessor::Apply(
            L"IF entity.exists\nrename name=MustNotApply", scene, entity);
        assert(report.appliedCommands == 0);
        assert(!report.diagnostics.empty());
        assert(scene.world.FindEntity(entity)->name == "UnclosedCondition");
    }


    {
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("NestedBranch");
        scene.world.AddComponent<TransformComponent>(entity);
        const auto report = SceneCommandProcessor::Apply(
            L"IF (NOT entity.exists) OR (scene.entity_count >= 1)\\n"
            L"IF transform.scale.x == 1\\n"
            L"move x=6\\n"
            L"ELSE\\n"
            L"move x=8\\n"
            L"ENDIF\\n"
            L"ELSE\\n"
            L"move x=99\\n"
            L"ENDIF", scene, entity);
        assert(report.appliedCommands == 1);
        const auto* transform = scene.world.GetComponent<TransformComponent>(entity);
        assert(transform && std::abs(transform->position[0] - 6.0f) < 0.0001f);
    }

    return 0;
}
