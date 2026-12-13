# Scene Commands

GPlatform currently includes a deterministic local command processor. It applies a deliberately small, explicit set of scene operations; it is not an LLM and does not yet interpret unrestricted game descriptions.

Enter one operation per line in **Describe Your Game**, then choose **Apply Instructions**.

## Supported operations

Create a cube entity:

```text
create cube
create a cube name=Player
add cube name=Floor
أنشئ مكعب
أضف مكعب
```

Create a generic entity (the current viewport represents renderable entities with the built-in cube mesh):

```text
create entity name=Enemy
create object name=CameraMarker
أنشئ كائن name=خصم
```

Move the currently selected entity (or the last entity created in the same submission):

```text
move x=2 y=0 z=-4
set position x=0 y=1.5 z=0
حرك x=1 y=0 z=2
```

Rotate and scale:

```text
rotate x=0 y=1.57 z=0
scale x=2 y=1 z=2
```

Rename and reset:

```text
rename name=MainCharacter
reset transform
```

Only axes explicitly supplied are changed. Rotation values are in radians. Scale values are multiplicative factors. The processor reports applied and rejected lines; unsupported instructions are not silently treated as successful.

## Current boundaries

- Commands operate on the active scene and its ECS entities.
- The Direct3D 11 viewport draws the active entities using their Transform position, rotation, and scale.
- The built-in geometry is currently a colored cube mesh; mesh import, materials, lights, cameras, terrain, animation, physics, and unrestricted natural-language game generation are not implemented by this command processor.
- The AI-provider integration is a later layer. It should translate user requests into validated scene commands rather than writing arbitrary project files.
