# GPlatform 3D Modeling Studio — Geometry Core

The first Modeling Studio increment introduces a renderer-independent polygon mesh core in `GPlatform::Modeling`.

## Implemented

- Mesh vertices, polygon faces, derived unique edges, triangulated index buffer, and face/vertex normals.
- Topology validation with actionable error messages.
- Vertex, edge, and face selection sets, including additive selection and select-all.
- Selected-element translation, Euler rotation (radians), and scale.
- Procedural primitives: cube, plane, circle, UV sphere, cylinder, cone, torus, and capsule.
- Bounded undo/redo snapshot history with redo-branch invalidation and configurable capacity.
- Initial polygon operations: face extrusion, face inset, quad loop cut, and constrained manifold-edge bevel.
- Versioned native `.gpmesh` binary format with topology validation, bounded input sizes, and save/load round-trip.
- Initial interactive viewport modeling session: add a cube, choose vertex/edge/face selection, click or Shift-click components, drag the selection with Move/Rotate/Scale tools, right-drag to orbit, and use the mouse wheel to zoom.
- A three-axis selection gizmo is drawn for the active component selection. Dragging a visible X/Y/Z handle constrains Move, Rotate, or Scale to that world axis; Ctrl+Z/Ctrl+Y undo and redo viewport transform drags.

## Design

Geometry data is independent of Direct3D 11. The renderer can consume `Mesh::vertices` and `Mesh::indices`, while modeling operations edit polygon topology without GPU dependencies. Edge and triangle lists are derived from polygon faces through `RebuildTopology()`.

## Current limitations

This is an initial interactive modeling viewport, not a complete modeling UI. Face click picking uses projected triangle containment and interpolated depth; box face selection uses projected triangle/rectangle intersections and nearest-surface depth samples, but clipping and highly concave polygon edge cases still need dedicated tests. Axis-constrained handles use screen-projected axis distance for drag input and a perspective-derived world scale approximation. Sculpt brushes, UVs, modifiers, and a dedicated Modeling Studio workspace are not implemented yet. Bevel currently accepts only selected manifold edges whose incident faces are quads; it rejects unsupported topology without applying the operation. Extrude and inset operate on selected faces independently, so adjacent multi-face regions still need shared-boundary cleanup.

## Validation

Geometry tests are included in `GPlatformCoreSystemsTests`. Build and run them manually on Windows with MSVC using the commands in [BUILDING.md](BUILDING.md).

## Viewport interaction follow-up

The modeling toolbar now exposes Extrude, Inset, Bevel, and Loop Cut using the existing geometry operations. The initial UI uses conservative fixed parameters (Extrude 0.25, Inset 0.10, Bevel 0.08, Loop Cut 0.5); operations still depend on the topology constraints documented above. Save Mesh and Load Mesh open native file dialogs for the versioned `.gpmesh` serializer. Loading refreshes the editable viewport preview.

Face click selection now tests projected face triangles and chooses the nearest interpolated depth instead of selecting by face centroid. Dragging on empty viewport space starts a marquee selection: vertices are selected by projected position, edges when both endpoints fall inside the rectangle, and faces when a projected face triangle intersects the rectangle at a visible depth sample. Shift adds to the current selection. When a project is open, Save Mesh defaults to `Assets/Models`, requires the saved file to remain inside the project's configured asset directory, and rescans the Asset Registry so the `.gpmesh` receives a persistent GUID and the `Native Mesh` asset type. Loading an external `.gpmesh` copies it into the project's `Assets/Models` folder (using a unique filename if needed) before loading and registering it.

Remaining viewport work: improve perspective-accurate axis drag scaling, add robust clipping-aware polygon selection tests, and provide direct asset-browser selection/opening for native `.gpmesh` assets. These are known follow-up items, not claims of full DCC parity.
