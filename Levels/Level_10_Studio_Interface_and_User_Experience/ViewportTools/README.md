# ViewportTools

ViewportTools owns editor interaction controllers for viewport authoring. The first
controller, `TransformGizmoController`, coordinates translate, rotate, and scale
gestures against the Level 3 `TransformSystem` contract and records accepted edits
through the Level 10 `SceneChangeHistory` command gate.

## Ownership and data flow

- Level 3 `Scene::World` owns entity identity, generations, and component storage.
- Level 3 `TransformSystem` owns local/world transform operations.
- Level 10 `SceneChangeHistory` owns reversible edit history.
- Level 10 `ViewportTools` owns gesture state, axis constraints, and transient preview
  hand-off to the viewport host.
- Level 5 Renderer consumes the scene/preview state for display only. It is not a
  mutation API and is never called by the gizmo controller.
- Level 4 geometry editing continues to own mesh topology and mesh-data operations.
  Object gizmos edit an entity's TransformComponent; they do not rewrite mesh vertices
  or bypass GeometryUndoRedo.

## Gesture contract

1. `Begin` validates the full EntityHandle (world identity and generation) and
   snapshots the current local transform.
2. `Update` accepts cumulative parent-local translation, Euler rotation in radians,
   or positive multiplicative scale factors. Axis/plane constraints are applied to
   the selected components.
3. During dragging, the controller publishes an immutable preview value through the
   supplied PreviewSink. The live World is not changed during preview.
4. `Commit` submits one SceneChangeCommand. The command writer revalidates the
   EntityHandle and writes through TransformSystem::SetLocal. Undo and Redo therefore
   update the real scene component, not a renderer-side copy.
5. `Cancel` clears the preview without changing the scene or history.

The viewport host is responsible for converting pointer/ray interaction into
parent-local cumulative deltas and for displaying the supplied preview overlay.
This separation keeps camera projection, hit testing, drawing, and input-device
policy outside the scene mutation path. The history belongs to the same editing
context as its World and TransformSystem and must be cleared or destroyed before
that context releases either object, because reversible commands retain the
context-owned writer adapter.

## Build and tests

The target is `GPlatform::ViewportTools`. Its tests cover axis constraints,
preview isolation, command commit, Undo/Redo against the live scene, rotation,
scale cancellation, invalid scale factors, and stale entity handles.
