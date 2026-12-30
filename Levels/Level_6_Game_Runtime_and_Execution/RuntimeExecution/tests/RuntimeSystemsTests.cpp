#include "GPlatform/Scene/SystemScheduler.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Transform/TransformSystem.hpp"
#include "GPlatform/Input/InputSystem.hpp"
#include "GPlatform/Runtime/FixedTimestepLoop.hpp"
#include "GPlatform/Runtime/GameSessionController.hpp"
#include "GPlatform/Runtime/Internal/GameRuntime.hpp"
#include "GPlatform/Runtime/GameplaySystems.hpp"
#include "GPlatform/Project/ProjectManager.hpp"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cmath>
#include <limits>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <stdexcept>
#include <vector>

namespace { void Require(bool value) { if (!value) std::abort(); } }

int main()
{
    using namespace GPlatform::Scene;

    World world;
    const EntityId id = world.CreateEntity("Generation test");
    const EntityHandle oldHandle = world.GetHandle(id);
    Require(oldHandle && world.IsAlive(oldHandle));
    Require(world.DestroyEntity(id));
    Require(!world.IsAlive(oldHandle));
    Require(!world.GetHandle(id));
    const EntityId restoredId = world.CreateEntity("Loaded legacy ID", id);
    const EntityHandle newHandle = world.GetHandle(restoredId);
    Require(newHandle.id == oldHandle.id);
    Require(newHandle.generation > oldHandle.generation);
    Require(world.IsAlive(newHandle) && !world.IsAlive(oldHandle));
    World anotherWorld;
    const EntityId matchingId = anotherWorld.CreateEntity("Same numeric ID");
    Require(matchingId == newHandle.id);
    Require(!anotherWorld.IsAlive(newHandle));
    const EntityHandle foreignHandle = anotherWorld.GetHandle(matchingId);
    Require(world.IsAlive(newHandle) && !world.IsAlive(foreignHandle));

    World movedWorld(std::move(anotherWorld));
    Require(movedWorld.IsAlive(foreignHandle));
    const EntityId movedFromId = anotherWorld.CreateEntity("Moved-from world is reusable");
    Require(anotherWorld.IsAlive(anotherWorld.GetHandle(movedFromId)));
    Require(!anotherWorld.IsAlive(foreignHandle));

    SystemScheduler scheduler;
    std::vector<int> execution;
    const auto late = scheduler.RegisterSystem("Late", 20,
        [&](World&, float dt) { Require(dt == 0.25f); execution.push_back(3); });
    const auto early = scheduler.RegisterSystem("Early", -10,
        [&](World&, float) { execution.push_back(1); });
    const auto samePriority = scheduler.RegisterSystem("SamePriority", -10,
        [&](World&, float) { execution.push_back(2); });
    Require(early != 0);
    Require(scheduler.SystemCount() == 3);
    scheduler.Update(world, 0.25f);
    Require((execution == std::vector<int>{1, 2, 3}));

    execution.clear();
    Require(scheduler.SetEnabled(samePriority, false));
    scheduler.Update(world, 0.25f);
    Require((execution == std::vector<int>{1, 3}));
    Require(scheduler.UnregisterSystem(late));
    Require(!scheduler.UnregisterSystem(late));

    bool rejectedMutation = false;
    scheduler.RegisterSystem("MutationGuard", 100, [&](World&, float)
    {
        try { (void)scheduler.RegisterSystem("Illegal", 0, [](World&, float) {}); }
        catch (const std::logic_error&) { rejectedMutation = true; }
    });
    scheduler.Update(world, 0.0f);
    Require(rejectedMutation && !scheduler.IsUpdating());

    bool rejectedRecursiveUpdate = false;
    SystemScheduler recursive;
    recursive.RegisterSystem("Recursive", 0, [&](World& current, float)
    {
        try { recursive.Update(current, 0.0f); }
        catch (const std::logic_error&) { rejectedRecursiveUpdate = true; }
    });
    recursive.Update(world, 0.0f);
    Require(rejectedRecursiveUpdate && !recursive.IsUpdating());

    World hierarchy;
    const EntityId root = hierarchy.CreateEntity("Root");
    const EntityId child = hierarchy.CreateEntity("Child");
    const EntityId grandchild = hierarchy.CreateEntity("Grandchild");
    Require(hierarchy.SetParent(child, root));
    Require(hierarchy.SetParent(grandchild, child));
    Require(hierarchy.GetParent(child) == root);
    Require(hierarchy.GetChildren(root).size() == 1 && hierarchy.GetChildren(root)[0] == child);
    Require(!hierarchy.SetParent(root, grandchild)); // Reject ancestor cycle.
    Require(!hierarchy.SetParent(child, child));     // Reject self-parenting.
    Require(!hierarchy.SetParent(child, 999999));    // Reject missing parent.

    GPlatform::Transform::TransformSystem hierarchyTransforms(hierarchy);
    Require(hierarchyTransforms.Ensure(root) && hierarchyTransforms.Ensure(child) &&
        hierarchyTransforms.Ensure(grandchild));
    auto* rootTransform = hierarchy.GetComponent<GPlatform::Transform::TransformComponent>(root);
    auto* childTransform = hierarchy.GetComponent<GPlatform::Transform::TransformComponent>(child);
    auto* grandchildTransform = hierarchy.GetComponent<GPlatform::Transform::TransformComponent>(grandchild);
    Require(rootTransform && childTransform && grandchildTransform);
    rootTransform->position[0] = 10.0f;
    rootTransform->rotation[2] = 1.57079632679f; // 90 degrees around Z, in radians.
    rootTransform->scale[0] = 2.0f;
    childTransform->position[0] = 1.0f;
    childTransform->position[1] = 2.0f;
    grandchildTransform->position[2] = 3.0f;
    GPlatform::Transform::WorldTransform worldTransform;
    Require(hierarchyTransforms.GetWorld(grandchild, worldTransform));
    Require(std::fabs(worldTransform.matrix[3] - 8.0f) < 0.0001f);
    Require(std::fabs(worldTransform.matrix[7] - 2.0f) < 0.0001f);
    Require(std::fabs(worldTransform.matrix[11] - 3.0f) < 0.0001f);

    Require(hierarchy.SetParent(child, 0));
    Require(hierarchy.GetParent(child) == 0);
    Require(hierarchy.GetChildren(root).empty());
    Require(hierarchy.SetParent(child, root));
    const auto childHandle = hierarchy.GetHandle(child);
    const auto grandchildHandle = hierarchy.GetHandle(grandchild);
    Require(hierarchy.DestroyEntity(child));
    Require(!hierarchy.IsAlive(childHandle) && !hierarchy.IsAlive(grandchildHandle));
    Require(hierarchy.EntityCount() == 1);

    GPlatform::Scene::Scene serialized;
    serialized.id = "hierarchy-roundtrip";
    serialized.name = L"Hierarchy Round Trip";
    const EntityId savedRoot = serialized.world.CreateEntity("Saved Root");
    const EntityId savedChild = serialized.world.CreateEntity("Saved Child");
    serialized.world.GetComponent<GPlatform::Transform::TransformComponent>(savedRoot)->position[0] = 4.0f;
    serialized.world.GetComponent<GPlatform::Transform::TransformComponent>(savedChild)->position[1] = 5.0f;
    serialized.world.AddComponent<GPlatform::Scene::ActorKindComponent>(
        savedChild, GPlatform::Scene::ActorKindComponent{GPlatform::Scene::ActorKind::Animal});
    Require(serialized.world.SetParent(savedChild, savedRoot));
    const auto tempRoot = std::filesystem::temp_directory_path() / "GPlatformRuntimeTests";
    std::filesystem::create_directories(tempRoot);
    const auto scenePath = tempRoot / "hierarchy.gscene";
    Require(GPlatform::Scene::SceneSerializer::Save(serialized, scenePath));
    GPlatform::Scene::Scene loaded;
    Require(GPlatform::Scene::SceneSerializer::Load(loaded, scenePath));
    Require(loaded.world.GetParent(savedChild) == savedRoot);
    Require(loaded.world.GetChildren(savedRoot).size() == 1);
    const auto* loadedActorKind = loaded.world.GetComponent<GPlatform::Scene::ActorKindComponent>(savedChild);
    Require(loadedActorKind && loadedActorKind->kind == GPlatform::Scene::ActorKind::Animal);
    GPlatform::Transform::TransformSystem loadedTransforms(loaded.world);
    Require(loadedTransforms.Ensure(savedRoot) && loadedTransforms.Ensure(savedChild));
    Require(loadedTransforms.GetWorld(savedChild, worldTransform));
    Require(std::fabs(worldTransform.matrix[3] - 4.0f) < 0.0001f);
    Require(std::fabs(worldTransform.matrix[7] - 5.0f) < 0.0001f);

    // Version 2 files predate hierarchy records: all loaded entities remain roots.
    const auto legacyPath = tempRoot / "legacy-v2.gscene";
    {
        std::ofstream legacy(legacyPath, std::ios::binary | std::ios::trunc);
        legacy << "GPLATFORM_SCENE 2\n";
        legacy << "SCENE \"legacy\" \"Legacy Scene\"\n";
        legacy << "ENTITY 41 1 \"Legacy Parent\"\n";
        legacy << "ENTITY 42 1 \"Legacy Child\"\n";
        legacy << "TRANSFORM 42 1 2 3 0 0 0 1 1 1\n";
    }
    GPlatform::Scene::Scene legacyLoaded;
    Require(GPlatform::Scene::SceneSerializer::Load(legacyLoaded, legacyPath));
    Require(legacyLoaded.world.EntityCount() == 2);
    Require(legacyLoaded.world.GetParent(42) == 0);
    Require(legacyLoaded.world.GetComponent<GPlatform::Transform::TransformComponent>(42)->position[1] == 2.0f);
    // Version 1 files are also accepted and loaded without implicit parent links.
    const auto legacyV1Path = tempRoot / "legacy-v1.gscene";
    {
        std::ofstream legacy(legacyV1Path, std::ios::binary | std::ios::trunc);
        legacy << "GPLATFORM_SCENE 1\n";
        legacy << "SCENE \"legacy-v1\" \"Legacy V1\"\n";
        legacy << "ENTITY 7 1 \"Legacy Root\"\n";
    }
    GPlatform::Scene::Scene legacyV1Loaded;
    Require(GPlatform::Scene::SceneSerializer::Load(legacyV1Loaded, legacyV1Path));
    Require(legacyV1Loaded.world.EntityCount() == 1);
    Require(legacyV1Loaded.world.GetParent(7) == 0);

    // Cyclic hierarchy data must fail transactionally, leaving the target scene intact.
    const auto cyclicPath = tempRoot / "cyclic-v3.gscene";
    {
        std::ofstream cyclic(cyclicPath, std::ios::binary | std::ios::trunc);
        cyclic << "GPLATFORM_SCENE 3\n";
        cyclic << "SCENE \"cyclic\" \"Cyclic Scene\"\n";
        cyclic << "ENTITY 1 1 \"One\"\n";
        cyclic << "ENTITY 2 1 \"Two\"\n";
        cyclic << "PARENT 1 2\n";
        cyclic << "PARENT 2 1\n";
    }
    const EntityId preservedRoot = loaded.world.GetEntities().front().id;
    Require(!GPlatform::Scene::SceneSerializer::Load(loaded, cyclicPath));
    Require(loaded.world.FindEntity(preservedRoot) != nullptr);
    Require(loaded.world.GetParent(savedChild) == savedRoot);
    std::filesystem::remove_all(tempRoot);

    GPlatform::Input::InputSystem input;
    using GPlatform::Input::InputContext;
    using GPlatform::Input::InputDevice;
    using GPlatform::Input::InputBinding;
    Require(input.BindAction(InputContext::Editor, "MoveForward",
        InputBinding{InputDevice::Keyboard, static_cast<std::uint16_t>('W')}));
    Require(input.BindAction(InputContext::Editor, "MoveForward",
        InputBinding{InputDevice::Keyboard, VK_UP}));
    Require(!input.BindAction(InputContext::Editor, "", InputBinding{InputDevice::Keyboard, 'W'}));
    Require(!input.BindAction(InputContext::Editor, "Invalid",
        InputBinding{InputDevice::MouseButton, 99}));
    Require(input.BindAction(InputContext::Editor, "Fire",
        InputBinding{InputDevice::MouseButton, 0}));

    input.ProcessWin32Message(WM_KEYDOWN, 'W', 0);
    Require(input.IsKeyDown('W', InputContext::Editor));
    Require(input.WasKeyPressed('W', InputContext::Editor));
    auto moveAction = input.GetActionState(InputContext::Editor, "MoveForward");
    Require(moveAction.down && moveAction.pressed && !moveAction.released);
    // Auto-repeat must not produce another pressed edge.
    input.ProcessWin32Message(WM_KEYDOWN, 'W', static_cast<LPARAM>(1ULL << 30U));
    Require(input.WasKeyPressed('W', InputContext::Editor));
    input.EndFrame();
    Require(!input.WasKeyPressed('W', InputContext::Editor));
    Require(input.IsKeyDown('W', InputContext::Editor));
    input.ProcessWin32Message(WM_KEYUP, 'W', 0);
    Require(!input.IsKeyDown('W', InputContext::Editor));
    Require(input.WasKeyReleased('W', InputContext::Editor));
    moveAction = input.GetActionState(InputContext::Editor, "MoveForward");
    Require(!moveAction.down && moveAction.released);
    input.EndFrame();

    // An action remains held while any one of its alternative bindings is down.
    input.ProcessWin32Message(WM_KEYDOWN, 'W', 0);
    input.ProcessWin32Message(WM_KEYDOWN, VK_UP, 0);
    input.EndFrame();
    input.ProcessWin32Message(WM_KEYUP, 'W', 0);
    moveAction = input.GetActionState(InputContext::Editor, "MoveForward");
    Require(moveAction.down && !moveAction.released);
    input.ProcessWin32Message(WM_KEYUP, VK_UP, 0);
    moveAction = input.GetActionState(InputContext::Editor, "MoveForward");
    Require(!moveAction.down && moveAction.released);
    input.EndFrame();

    input.ProcessWin32Message(WM_LBUTTONDOWN, 0, 0);
    Require(input.IsMouseButtonDown(0, InputContext::Editor));
    Require(input.WasMouseButtonPressed(0, InputContext::Editor));
    auto fireAction = input.GetActionState(InputContext::Editor, "Fire");
    Require(fireAction.down && fireAction.pressed);
    input.ProcessWin32Message(WM_LBUTTONUP, 0, 0);
    Require(input.WasMouseButtonReleased(0, InputContext::Editor));
    fireAction = input.GetActionState(InputContext::Editor, "Fire");
    Require(!fireAction.down && fireAction.released);
    input.EndFrame();

    input.ProcessWin32Message(WM_MOUSEMOVE, 0, MAKELPARAM(10, 20));
    input.ProcessWin32Message(WM_MOUSEMOVE, 0, MAKELPARAM(16, 13));
    Require(input.GetMouseX(InputContext::Editor) == 16);
    Require(input.GetMouseY(InputContext::Editor) == 13);
    Require(input.GetMouseDeltaX(InputContext::Editor) == 6);
    Require(input.GetMouseDeltaY(InputContext::Editor) == -7);
    input.ProcessWin32Message(WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(WHEEL_DELTA)), 0);
    Require(input.GetWheelDelta(InputContext::Editor) == WHEEL_DELTA);
    input.EndFrame();
    Require(input.GetMouseDeltaX(InputContext::Editor) == 0);
    Require(input.GetWheelDelta(InputContext::Editor) == 0);

    input.ProcessWin32Message(WM_KEYDOWN, VK_SPACE, 0);
    input.SetActiveContext(InputContext::Game);
    Require(!input.IsKeyDown(VK_SPACE, InputContext::Editor));
    Require(input.WasKeyReleased(VK_SPACE, InputContext::Editor));
    input.ProcessWin32Message(WM_KEYDOWN, VK_RETURN, 0);
    Require(input.IsKeyDown(VK_RETURN, InputContext::Game));
    Require(!input.IsKeyDown(VK_RETURN, InputContext::Editor));
    input.ProcessWin32Message(WM_KILLFOCUS, 0, 0);
    Require(!input.IsKeyDown(VK_RETURN, InputContext::Game));
    Require(input.WasKeyReleased(VK_RETURN, InputContext::Game));
    input.EndFrame();

    input.ProcessWin32Message(WM_KEYDOWN, 'A', 0);
    input.ProcessWin32Message(WM_LBUTTONDOWN, 0, 0);
    input.ProcessWin32Message(WM_ACTIVATEAPP, FALSE, 0);
    Require(!input.IsKeyDown('A', InputContext::Game));
    Require(!input.IsMouseButtonDown(0, InputContext::Game));
    Require(input.WasKeyReleased('A', InputContext::Game));
    Require(input.WasMouseButtonReleased(0, InputContext::Game));


    // Fixed timestep accumulation, bounded catch-up, interpolation and input hand-off.
    {
        GPlatform::Runtime::FixedTimestepLoop loop({0.1, 0.5, 3});
        GPlatform::Input::InputSystem gameInput;
        gameInput.SetActiveContext(GPlatform::Input::InputContext::Game);
        Require(gameInput.BindAction(GPlatform::Input::InputContext::Game, "Jump",
            {GPlatform::Input::InputDevice::Keyboard, VK_SPACE}));
        gameInput.ProcessWin32Message(WM_KEYDOWN, VK_SPACE, 0);
        int fixedUpdates = 0;
        int renderCalls = 0;
        double renderedAlpha = -1.0;
        auto updateToken = scheduler.RegisterSystem("FixedLoopProbe", 50,
            [&](World&, float dt)
            {
                Require(std::fabs(dt - 0.1f) < 0.00001f);
                const auto* activeInput = scheduler.GetInputSystem();
                Require(activeInput != nullptr);
                const auto jump = activeInput->GetActionState(GPlatform::Input::InputContext::Game, "Jump");
                if (fixedUpdates == 0) Require(jump.down && jump.pressed);
                else Require(jump.down && !jump.pressed);
                ++fixedUpdates;
            });
        auto render = [&](double alpha) { ++renderCalls; renderedAlpha = alpha; };
        auto result = loop.Advance(0.05, world, scheduler, gameInput, render);
        Require(result.fixedSteps == 0 && std::fabs(result.interpolationAlpha - 0.5) < 1e-9);
        Require(renderCalls == 1 && fixedUpdates == 0);
        result = loop.Advance(0.05, world, scheduler, gameInput, render);
        Require(result.fixedSteps == 1 && std::fabs(result.interpolationAlpha) < 1e-9);
        Require(fixedUpdates == 1 && !gameInput.WasKeyPressed(VK_SPACE, GPlatform::Input::InputContext::Game));
        result = loop.Advance(0.25, world, scheduler, gameInput, render);
        Require(result.fixedSteps == 2 && fixedUpdates == 3);
        Require(result.interpolationAlpha >= 0.0 && result.interpolationAlpha < 1.0);
        result = loop.Advance(1.0, world, scheduler, gameInput, render);
        Require(result.fixedSteps == 3); // Catch-up is bounded.
        Require(result.droppedSeconds > 0.0);
        Require(result.interpolationAlpha >= 0.0 && result.interpolationAlpha < 1.0);
        const int beforeInvalid = fixedUpdates;
        result = loop.Advance(std::numeric_limits<double>::quiet_NaN(), world, scheduler, gameInput, render);
        Require(result.fixedSteps == 0 && fixedUpdates == beforeInvalid);
        result = loop.Advance(-1.0, world, scheduler, gameInput, render);
        Require(result.fixedSteps == 0);
        Require(renderCalls == 6 && renderedAlpha >= 0.0 && renderedAlpha < 1.0);
        Require(scheduler.UnregisterSystem(updateToken));
        loop.Reset();
        Require(loop.GetAccumulatorSeconds() == 0.0);
    }
    bool invalidLoopConfigRejected = false;
    try { GPlatform::Runtime::FixedTimestepLoop invalid({0.0, 0.25, 8}); }
    catch (const std::invalid_argument&) { invalidLoopConfigRejected = true; }
    Require(invalidLoopConfigRejected);


    // Play sessions run an isolated serialized scene copy and restore editor input on Stop.
    {
        GPlatform::Scene::Scene editorScene;
        editorScene.id = "editor-session";
        editorScene.name = L"Editor Session";
        const auto editorEntity = editorScene.world.CreateEntity("Editor Entity");
        editorScene.dirty = true;
        GPlatform::Input::InputSystem sessionInput;
        GPlatform::Core::EventBus sessionEvents;
        int runtimeEntityCreatedEvents = 0;
        sessionEvents.Subscribe<GPlatform::Scene::EntityCreatedEvent>(
            [&](const auto&) { ++runtimeEntityCreatedEvents; });
        GPlatform::Runtime::GameSessionController session({0.1, 0.5, 4});
        Require(!session.Start(nullptr, sessionInput));
        Require(session.Start(&editorScene, sessionInput, &sessionEvents));
        Require(session.IsPlaying());
        Require(sessionInput.GetActiveContext() == GPlatform::Input::InputContext::Game);
        Require(session.GetRuntimeScene() != nullptr);
        Require(session.GetRuntimeScene()->world.FindEntity(editorEntity) != nullptr);
        const auto runtimeEntity = session.GetRuntimeScene()->world.CreateEntity("Runtime Only");
        Require(session.GetRuntimeScene()->world.FindEntity(runtimeEntity) != nullptr);
        Require(runtimeEntityCreatedEvents == 1);
        Require(editorScene.world.FindEntity(runtimeEntity) == nullptr);
        int runtimeTicks = 0;
        session.Systems().RegisterSystem("SessionProbe", 0,
            [&](World& runtimeWorld, float)
            {
                Require(runtimeWorld.FindEntity(editorEntity) != nullptr);
                ++runtimeTicks;
            });
        auto sessionFrame = session.Advance(0.1, sessionInput, [](double) {});
        Require(sessionFrame.fixedSteps == 1 && runtimeTicks == 1);
        session.Stop(sessionInput);
        Require(!session.IsPlaying());
        Require(session.GetRuntimeScene() == nullptr);
        Require(sessionInput.GetActiveContext() == GPlatform::Input::InputContext::Editor);
        Require(editorScene.world.FindEntity(editorEntity) != nullptr);
        Require(editorScene.world.FindEntity(runtimeEntity) == nullptr);
        Require(editorScene.dirty);
        Require(!session.Start(nullptr, sessionInput));
    }


    // Core gameplay systems are attached to the session scheduler and only receive
    // the disposable runtime World; Stop must discard all simulated transforms.
    {
        GPlatform::Scene::Scene authored;
        authored.id = "gameplay-isolation";
        const auto actor = authored.world.CreateEntity("Authored Actor");
        auto* authoredTransform = authored.world.GetComponent<GPlatform::Transform::TransformComponent>(actor);
        authoredTransform->position[0] = 12.0f;
        authored.dirty = true;

        GPlatform::Input::InputSystem gameplayInput;
        Require(gameplayInput.BindAction(InputContext::Game, "MoveForward",
            {InputDevice::Keyboard, static_cast<std::uint16_t>('W')}));
        GPlatform::Runtime::GameSessionController gameplaySession({0.1, 0.5, 4});
        Require(gameplaySession.Start(&authored, gameplayInput));
        auto* runtime = gameplaySession.GetRuntimeScene();
        Require(runtime && runtime != &authored);
        auto* runtimeTransform = runtime->world.GetComponent<GPlatform::Transform::TransformComponent>(actor);
        Require(runtimeTransform && runtimeTransform->position[0] == 12.0f);
        auto& movement = runtime->world.AddComponent<GPlatform::Runtime::MovementComponent>(actor);
        movement.speed = 2.0f;
        gameplayInput.ProcessWin32Message(WM_KEYDOWN, 'W', 0);
        const auto moved = gameplaySession.Advance(0.1, gameplayInput, [](double) {});
        Require(moved.fixedSteps == 1);
        Require(runtimeTransform->position[2] < -0.19f);
        Require(authoredTransform->position[2] == 0.0f);
        const auto* runtimeCache = runtime->world.GetComponent<GPlatform::Runtime::RuntimeTransformComponent>(actor);
        Require(runtimeCache && runtimeCache->valid);

        const auto cameraParent = runtime->world.CreateEntity("Camera Rig");
        auto& parentTransform = *runtime->world.GetComponent<GPlatform::Transform::TransformComponent>(cameraParent);
        parentTransform.position[0] = 5.0f;
        parentTransform.position[1] = 2.0f;
        parentTransform.rotation[1] = 1.57079632679f;
        const auto cameraEntity = runtime->world.CreateEntity("Runtime Camera");
        auto& cameraLocal = *runtime->world.GetComponent<GPlatform::Transform::TransformComponent>(cameraEntity);
        cameraLocal.position[2] = 2.0f;
        Require(runtime->world.SetParent(cameraEntity, cameraParent));
        auto& camera = runtime->world.AddComponent<GPlatform::Runtime::CameraComponent>(cameraEntity);
        camera.isPrimary = true;
        camera.priority = 10;
        const auto secondaryId = runtime->world.CreateEntity("Secondary Camera");
        auto& secondary = runtime->world.AddComponent<GPlatform::Runtime::CameraComponent>(secondaryId);
        secondary.isPrimary = true;
        secondary.priority = 2;
        GPlatform::Runtime::TransformSystem{}.Update(runtime->world, 0.0f);
        GPlatform::Runtime::CameraSystem{}.Update(runtime->world, 0.0f);
        Require(camera.matricesValid && secondary.matricesValid);
        Require(std::fabs(camera.view[3]) < 0.001f);
        Require(std::fabs(camera.view[7] + 2.0f) < 0.001f);
        Require(std::fabs(camera.view[11] + 7.0f) < 0.001f);
        Require(std::fabs(camera.view[8] - 1.0f) < 0.001f);
        Require(camera.projection[0] > 0.0f && camera.projection[5] > 0.0f);
        Require(GPlatform::Runtime::SelectPrimaryCamera(runtime->world) == cameraEntity);
        secondary.priority = 10;
        Require(GPlatform::Runtime::SelectPrimaryCamera(runtime->world) == (std::min)(cameraEntity, secondaryId));
        camera.isPrimary = false;
        secondary.isPrimary = false;
        Require(GPlatform::Runtime::SelectPrimaryCamera(runtime->world) == 0);

        gameplaySession.Stop(gameplayInput);
        Require(authoredTransform->position[0] == 12.0f && authoredTransform->position[2] == 0.0f);
        Require(authored.dirty);
        Require(gameplayInput.GetActiveContext() == InputContext::Editor);
    }

    bool exceptionPropagated = false;
    SystemScheduler throwing;
    throwing.RegisterSystem("Throws", 0, [](World&, float) { throw std::runtime_error("expected"); });
    try { throwing.Update(world, 0.1f); }
    catch (const std::runtime_error&) { exceptionPropagated = true; }
    Require(exceptionPropagated && !throwing.IsUpdating());

    // Actor events are emitted by real World classification/destruction and the
    // fixed-step movement system, not by a test-only event publisher.
    {
        GPlatform::Core::EventBus actorEvents;
        GPlatform::Scene::World actorWorld;
        actorWorld.SetEventBus(&actorEvents);
        int classified = 0;
        int unclassified = 0;
        int destroyed = 0;
        int movementStarted = 0;
        int movementStopped = 0;
        int positionChanged = 0;
        actorEvents.Subscribe<GPlatform::Scene::ActorClassifiedEvent>(
            [&](const auto& event) { Require(event.entity != 0); ++classified; });
        actorEvents.Subscribe<GPlatform::Scene::ActorUnclassifiedEvent>(
            [&](const auto& event) { Require(event.entity != 0); ++unclassified; });
        actorEvents.Subscribe<GPlatform::Scene::ActorDestroyedEvent>(
            [&](const auto& event) { Require(event.entity != 0); ++destroyed; });
        actorEvents.Subscribe<GPlatform::Scene::ActorMovementStartedEvent>(
            [&](const auto& event) { Require(event.kind == GPlatform::Scene::ActorKind::Character); ++movementStarted; });
        actorEvents.Subscribe<GPlatform::Scene::ActorMovementStoppedEvent>(
            [&](const auto& event) { Require(event.kind == GPlatform::Scene::ActorKind::Character); ++movementStopped; });
        actorEvents.Subscribe<GPlatform::Scene::ActorPositionChangedEvent>(
            [&](const auto& event)
            {
                Require(event.position[0] > event.previousPosition[0]);
                ++positionChanged;
            });

        const auto actor = actorWorld.CreateEntity("Event Actor");
        actorWorld.AddComponent<GPlatform::Scene::ActorKindComponent>(
            actor, GPlatform::Scene::ActorKindComponent{GPlatform::Scene::ActorKind::Character});
        auto& actorMovement = actorWorld.AddComponent<GPlatform::Runtime::MovementComponent>(actor);
        actorMovement.useGameInput = false;
        actorMovement.velocity[0] = 2.0f;
        GPlatform::Runtime::MovementSystem movementSystem;
        movementSystem.Update(actorWorld, 0.5f, nullptr);
        Require(std::fabs(actorWorld.GetComponent<GPlatform::Transform::TransformComponent>(actor)->position[0] - 1.0f) < 0.0001f);
        actorMovement.velocity[0] = 0.0f;
        movementSystem.Update(actorWorld, 0.5f, nullptr);
        Require(classified == 1 && movementStarted == 1 && movementStopped == 1);
        Require(positionChanged == 1);
        Require(actorWorld.RemoveComponent<GPlatform::Scene::ActorKindComponent>(actor));
        Require(unclassified == 1);
        actorWorld.AddComponent<GPlatform::Scene::ActorKindComponent>(
            actor, GPlatform::Scene::ActorKindComponent{GPlatform::Scene::ActorKind::Vehicle});
        Require(actorWorld.DestroyEntity(actor));
        Require(destroyed == 1 && classified == 2);
    }

    const auto projectTestRoot = std::filesystem::temp_directory_path() / "gplatform-project-timeline-manifest";
    std::filesystem::create_directories(projectTestRoot);
    const auto legacyManifestPath = projectTestRoot / "Legacy.gproj";
    {
        std::ofstream legacy(legacyManifestPath, std::ios::binary | std::ios::trunc);
        legacy << "GPLATFORM_PROJECT 1\n";
        legacy << "id \"legacy-project\"\n";
        legacy << "name \"Legacy Project\"\n";
        legacy << "start_scene \"Scenes/Main.gscene\"\n";
        legacy << "asset_directory \"Assets\"\n";
    }
    GPlatform::Project::ProjectManager legacyProject;
    Require(legacyProject.Open(legacyManifestPath));
    Require(legacyProject.GetManifest()->startTimeline == L"Timelines/Main.gtimeline");
    Require(legacyProject.SetStartTimeline(std::filesystem::path(L"Timelines/Review.gtimeline")));
    Require(legacyProject.Save());
    GPlatform::Project::ProjectManager reopenedProject;
    Require(reopenedProject.Open(legacyManifestPath));
    Require(reopenedProject.GetManifest()->startTimeline == L"Timelines/Review.gtimeline");
    Require(!reopenedProject.SetStartTimeline(std::filesystem::path(L"../outside.gtimeline")));
    std::error_code projectCleanupError;
    std::filesystem::remove_all(projectTestRoot, projectCleanupError);

    // The standalone GameRuntime owns and drains its worker pool, and its
    // frame pipeline executes registered parallel work before simulation.
    {
        GPlatform::Runtime::GameRuntime runtime;
        Require(runtime.Initialize());
        Require(runtime.Jobs().IsRunning());
        Require(runtime.Jobs().WorkerCount() > 0);
        std::atomic<int> parallelTaskRuns{0};
        Require(runtime.Tasks().RegisterTask("runtime-frame-preparation", {},
            {{"runtime-frame-data", GPlatform::Core::RuntimeResourceAccessMode::Write}},
            [&] { parallelTaskRuns.fetch_add(1, std::memory_order_relaxed); }));

        GPlatform::Scene::Scene runtimeScene;
        runtimeScene.id = "multithreaded-runtime";
        runtimeScene.name = L"Multithreaded Runtime";
        (void)runtimeScene.world.CreateEntity("Runtime Entity");
        GPlatform::Input::InputSystem runtimeInput;
        Require(runtime.Start(&runtimeScene, runtimeInput));
        const auto coordinatedFrame = runtime.TickFrame(1.0 / 60.0,
            [](GPlatform::Input::InputSystem&) { return true; },
            [](double) {});
        Require(coordinatedFrame.completed);
        Require(coordinatedFrame.parallelTasks.completedTasks == 1);
        Require(parallelTaskRuns.load(std::memory_order_relaxed) == 1);
        runtime.Stop();
        runtime.Shutdown();
        Require(!runtime.Jobs().IsRunning());
    }

    return 0;
}
