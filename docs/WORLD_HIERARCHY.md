# World Hierarchy Management

GPlatform stores scene hierarchy in the `World` parent and child indices. The
`WorldHierarchyManager` is an operational API over those indices; it does not
maintain a second graph or a UI-only copy.

## Runtime operations

- Reparent an entity, or detach it by using parent ID `0`. The underlying
  `World::SetParent` rejects missing entities, self-parenting, stale handles,
  and cycles, and updates both parent and child indices.
- Enumerate roots, direct children, descendants (pre-order), and ancestors
  (nearest-first); query ancestry and hierarchy depth.
- Enable or disable an entire subtree and query effective enabled state, which
  is false when the entity or any ancestor is disabled.
- Destroy a subtree through `World::DestroyEntity`; the World removes descendants
  child-first and invalidates their generation-checked handles.
- Validate parent/child index symmetry, duplicate or dangling links, cycles,
  and reachability of every live entity from a root.

The hierarchy is separate from ownership and dependency relationships managed
by `EntityRelationshipManager`. Parentage controls transform inheritance and
subtree lifetime in the World; ownership/dependency edges express other domain
relationships.

## Transform behavior

Each entity's `TransformComponent` is local-space. `World::GetWorldTransform`
walks the ancestor chain and composes local matrices from root to leaf. A missing
transform or invalid ancestor chain causes the query to fail rather than
returning a fabricated transform.

## Verification

`GPlatform.WorldHierarchy` exercises nested parentage, cycle rejection,
reparenting, traversal order, roots, depth, inherited enabled state, detach,
subtree destruction, stale handles, and graph validation. The test is registered
with CTest when `GPLATFORM_BUILD_TESTS` is enabled.
