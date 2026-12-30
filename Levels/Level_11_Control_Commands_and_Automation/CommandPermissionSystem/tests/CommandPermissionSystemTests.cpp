#include "GPlatform/Scene/CommandPermissionSystem.hpp"
#include "GPlatform/Scene/DependencyGraphPermissionAdapter.hpp"
#include "GPlatform/Scene/SceneCommandProcessor.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"

#include <cassert>
#include <string>

using namespace GPlatform::Scene;

int main()
{
    {
        CommandPermissionContext viewer;viewer.subjectId="user.viewer";viewer.role=CommandRole::Viewer;
        const auto principal=DependencyGraphPermissionAdapter::Resolve(viewer);
        assert(principal.Has(GPlatform::DependencyGraph::GraphPermission::Read));
        assert(!principal.Has(GPlatform::DependencyGraph::GraphPermission::Modify));
        assert(!principal.Has(GPlatform::DependencyGraph::GraphPermission::Approve));
    }
    {
        CommandPermissionContext editor;editor.subjectId="user.editor";editor.role=CommandRole::Editor;
        const auto principal=DependencyGraphPermissionAdapter::Resolve(editor);
        assert(principal.Has(GPlatform::DependencyGraph::GraphPermission::Read));
        assert(principal.Has(GPlatform::DependencyGraph::GraphPermission::Modify));
        assert(!principal.Has(GPlatform::DependencyGraph::GraphPermission::Ingest));
    }
    {
        CommandPermissionContext builder;builder.subjectId="user.builder";builder.role=CommandRole::Builder;
        const auto principal=DependencyGraphPermissionAdapter::Resolve(builder);
        assert(principal.Has(GPlatform::DependencyGraph::GraphPermission::Ingest));
        assert(principal.Has(GPlatform::DependencyGraph::GraphPermission::Modify));
        assert(!principal.Has(GPlatform::DependencyGraph::GraphPermission::Approve));
    }
    {
        CommandPermissionContext admin;admin.subjectId="user.admin";admin.role=CommandRole::Administrator;
        const auto principal=DependencyGraphPermissionAdapter::Resolve(admin);
        assert(principal.Has(GPlatform::DependencyGraph::GraphPermission::Approve));
        assert(principal.Has(GPlatform::DependencyGraph::GraphPermission::Export));
        admin.denied=CommandPermission::All;
        const auto denied=DependencyGraphPermissionAdapter::Resolve(admin);
        assert(!denied.Has(GPlatform::DependencyGraph::GraphPermission::Ingest));
        assert(!denied.Has(GPlatform::DependencyGraph::GraphPermission::Modify));
        assert(!denied.Has(GPlatform::DependencyGraph::GraphPermission::Approve));
    }
    {
        CommandPermissionContext missing;missing.role=CommandRole::Administrator;
        assert(DependencyGraphPermissionAdapter::Resolve(missing).permissions.empty());
    }
    {
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("Protected");
        scene.dirty = false;

        CommandPermissionContext viewer;
        viewer.subjectId = "user.viewer";
        viewer.role = CommandRole::Viewer;
        viewer.allowedEntityIds = {entity};

        const auto denied = SceneCommandProcessor::ApplyAuthorized(
            L"rename name=Compromised", scene, entity, viewer);
        assert(denied.appliedCommands == 0);
        assert(denied.rejectedCommands == 1);
        assert(scene.world.FindEntity(entity)->name == "Protected");
        assert(!scene.dirty);
    }

    {
        Scene scene;
        const EntityId owned = scene.world.CreateEntity("Owned");
        const EntityId foreign = scene.world.CreateEntity("Foreign");

        CommandPermissionContext editor;
        editor.subjectId = "user.editor";
        editor.role = CommandRole::Editor;
        editor.allowedEntityIds = {owned};

        const auto allowed = SceneCommandProcessor::ApplyAuthorized(
            L"move x=3", scene, owned, editor);
        assert(allowed.appliedCommands == 1);
        assert(scene.world.GetComponent<TransformComponent>(owned)->position[0] == 3.0f);

        const auto outOfScope = SceneCommandProcessor::ApplyAuthorized(
            L"rename name=Stolen", scene, foreign, editor);
        assert(outOfScope.appliedCommands == 0);
        assert(scene.world.FindEntity(foreign)->name == "Foreign");
    }

    {
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("AdminTarget");
        CommandPermissionContext admin;
        admin.subjectId = "user.admin";
        admin.role = CommandRole::Administrator;
        admin.allowedEntityIds = {entity};
        admin.denied = CommandPermission::RenameEntity; // explicit deny overrides role

        const auto denied = SceneCommandProcessor::ApplyAuthorized(
            L"rename name=MustNotApply", scene, entity, admin);
        assert(denied.appliedCommands == 0);
        assert(scene.world.FindEntity(entity)->name == "AdminTarget");
    }

    {
        Scene scene;
        CommandPermissionContext builder;
        builder.subjectId = "user.builder";
        builder.role = CommandRole::Builder;
        builder.restrictEntityScope = true;

        const auto created = SceneCommandProcessor::ApplyAuthorized(
            L"create entity name=NewEntity\nmove x=7", scene, EntityId{0}, builder);
        assert(created.appliedCommands == 2);
        assert(created.selectedEntity != 0);
        assert(scene.world.FindEntity(created.selectedEntity)->name == "NewEntity");
        assert(scene.world.GetComponent<TransformComponent>(created.selectedEntity)->position[0] == 7.0f);
    }

    {
        CommandPermissionContext missingIdentity;
        missingIdentity.role = CommandRole::Administrator;
        const auto parsed = SceneCommandParser::Parse(L"create entity name=NoIdentity");
        const auto decision = CommandPermissionEvaluator::Authorize(
            parsed.commands, missingIdentity, EntityId{0});
        assert(!decision.allowed);
    }

    {
        Scene scene;
        const EntityId entity = scene.world.CreateEntity("KnownRoleOnly");
        auto invalidRole = CommandPermissionContext{};
        invalidRole.subjectId = "user.invalid-role";
        invalidRole.role = static_cast<CommandRole>(0xff);
        invalidRole.granted = CommandPermission::All;
        invalidRole.allowedEntityIds = {entity};
        const auto parsed = SceneCommandParser::Parse(L"rename name=MustRemain");
        const auto decision = CommandPermissionEvaluator::Authorize(
            parsed.commands, invalidRole, entity);
        assert(!decision.allowed);
        assert(decision.commandIndex == 0);
        assert(scene.world.FindEntity(entity)->name == "KnownRoleOnly");
    }

    {
        CommandPermissionContext unknownBits;
        unknownBits.subjectId = "user.unknown-permission";
        unknownBits.role = CommandRole::Viewer;
        unknownBits.granted = static_cast<CommandPermission>(1u << 31);
        const auto parsed = SceneCommandParser::Parse(L"rename name=MustRemain");
        const auto decision = CommandPermissionEvaluator::Authorize(
            parsed.commands, unknownBits, EntityId{1});
        assert(!decision.allowed);
    }

    return 0;
}
