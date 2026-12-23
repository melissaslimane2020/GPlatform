#include "GPlatform/Scene/ConditionalCommandProcessor.hpp"
#include "GPlatform/Scene/SceneCommandProcessor.hpp"

#include <cassert>
#include <cmath>

using namespace GPlatform::Scene;

int main()
{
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
        assert(report.rejectedCommands > 0);
        assert(!report.diagnostics.empty());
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
            L"IF (NOT entity.exists) OR (scene.entity_count >= 1)\n"
            L"IF transform.scale.x == 1\n"
            L"move x=6\n"
            L"ELSE\n"
            L"move x=8\n"
            L"ENDIF\n"
            L"ELSE\n"
            L"move x=99\n"
            L"ENDIF", scene, entity);
        assert(report.appliedCommands == 1);
        const auto* transform = scene.world.GetComponent<TransformComponent>(entity);
        assert(transform && std::abs(transform->position[0] - 6.0f) < 0.0001f);
    }


    {
        // Structural tokens must be validated even in a branch made inactive
        // by an earlier successful condition.
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("MalformedElse");
        scene.world.AddComponent<TransformComponent>(entity);
        const auto report = SceneCommandProcessor::Apply(
            L"IF entity.exists\n"
            L"rename name=Selected\n"
            L"ELSE unexpected\n"
            L"rename name=MustNotRun\n"
            L"ENDIF", scene, entity);
        assert(report.appliedCommands == 0);
        assert(report.rejectedCommands > 0);
        assert(!report.diagnostics.empty());
        assert(scene.world.FindEntity(entity)->name == "MalformedElse");
    }

    {
        // An empty nested IF is invalid even when its containing branch is inactive.
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("EmptyNestedIf");
        scene.world.AddComponent<TransformComponent>(entity);
        const auto report = SceneCommandProcessor::Apply(
            L"IF false\n"
            L"IF\n"
            L"rename name=MustNotRun\n"
            L"ENDIF\n"
            L"ENDIF", scene, entity);
        assert(report.appliedCommands == 0);
        assert(report.rejectedCommands > 0);
        assert(!report.diagnostics.empty());
        assert(scene.world.FindEntity(entity)->name == "EmptyNestedIf");
    }

    {
        // Delimiter tokens cannot carry ignored trailing text.
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("MalformedEndif");
        scene.world.AddComponent<TransformComponent>(entity);
        const auto report = SceneCommandProcessor::Apply(
            L"IF entity.exists\n"
            L"rename name=MustNotRun\n"
            L"ENDIF trailing", scene, entity);
        assert(report.appliedCommands == 0);
        assert(report.rejectedCommands > 0);
        assert(!report.diagnostics.empty());
        assert(scene.world.FindEntity(entity)->name == "MalformedEndif");
    }


    {
        // Numeric values are not implicitly converted to Boolean conditions.
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("NumericCondition");
        scene.world.AddComponent<TransformComponent>(entity);
        const auto report = SceneCommandProcessor::Apply(
            L"IF 1\n"
            L"rename name=MustNotRun\n"
            L"ELSE\n"
            L"rename name=MustNotRunEither\n"
            L"ENDIF", scene, entity);
        assert(report.appliedCommands == 0);
        assert(report.rejectedCommands > 0);
        assert(!report.diagnostics.empty());
        assert(scene.world.FindEntity(entity)->name == "NumericCondition");
    }


    {
        // An invalid command in an unselected branch still rejects the whole program.
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("InvalidUnselectedCommand");
        scene.world.AddComponent<TransformComponent>(entity);
        const auto report = SceneCommandProcessor::Apply(
            L"IF entity.exists\n"
            L"rename name=ValidSelectedBranch\n"
            L"ELSE\n"
            L"unknown-command\n"
            L"ENDIF", scene, entity);
        assert(report.appliedCommands == 0);
        assert(report.rejectedCommands > 0);
        assert(!report.diagnostics.empty());
        assert(scene.world.FindEntity(entity)->name == "InvalidUnselectedCommand");
    }


    {
        // Even an ELSEIF that cannot be reached must pass static reference/type validation.
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("InvalidUnselectedCondition");
        scene.world.AddComponent<TransformComponent>(entity);
        const auto report = SceneCommandProcessor::Apply(
            L"IF entity.exists\n"
            L"rename name=MustNotCommit\n"
            L"ELSEIF scene.entity_count\n"
            L"rename name=WrongBranch\n"
            L"ENDIF", scene, entity);
        assert(report.appliedCommands == 0);
        assert(report.rejectedCommands > 0);
        assert(!report.diagnostics.empty());
        assert(scene.world.FindEntity(entity)->name == "InvalidUnselectedCondition");
    }

    return 0;
}
