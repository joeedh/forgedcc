# Many copies of a mesh

An object can draw a few meshes at many places: a power line, a fence, a forest. It stays one object, with one id. The plan is
[Drawing many copies of one mesh](../plans/2026-12-25-draw-instances.md); only its stage 1, the renderer, is built, so a
document's scene has no copies yet.

## The render world
- `RenderPlacements` (`world.h`) is a list of copies, and `RenderObject::placements` names it. An object can have a mesh, a
  list, or both. Objects can share a list and give it different materials (`placementMaterials`).
- `makePlacements` (`placements.h`) makes one from arrays like those of coredcc's `InstanceList`:
  - A **group** is the copies of one mesh with the same material of their own that are all mirrored or all not.
  - A **clump** is up to 256 neighbouring copies of a group. Their middles lie within a quarter of the whole list's longest
    side. Without that limit, two wires at the two ends of a line would be one caster as large as the scene.
- **Give a group the same `key` from version to version.** The key and the clump's number in its group find what the GPU has. With
  other keys, moving one pole encodes nearly every bundle again.
- **Ask `forEachPlaced` for what an object draws where,** and `forEachPlacedMaterial` for its materials too. A loop that reads
  only `RenderObject::mesh` misses the copies, and `mesh` can be 0.

## How it is drawn
- A clump is one draw with an instance count, for each part of its mesh. It has a slot in the object buffer for each part, and
  is one caster with bounds of its own (`cache/units.cc`).
- `firstInstance` is the slot × 256 in every draw, so the instance index holds both the slot and the copy. For an ordinary object
  the copy is 0.
- The copies' transforms are a second storage buffer, 48 bytes each, relative to their clump's centre. The centre is in the
  matrix of the clump's slot. `ObjectData.id.w` is 0 for an ordinary object, else 1 + the clump's first transform.
- **Normals:** a copy's normal goes through the cofactors of its transform, then through the clump's normal matrix. The CPU puts
  the sign for mirrored copies into that matrix, because in float a flat transform's determinant often has the wrong sign. If
  the length becomes 0, the normal is a fixed direction.
- **`LOCAL_POSITION`** is the mesh's own space, so every copy has the same pattern. `objectNormal` (`nodes.slang`) undoes the copy's
  transform as well as the object's.
- **Light scatters between copies of one object** that touch or nearly touch, as it does within a mesh, because the blur stops only
  at another id. Objects of their own don't pass light on.

## What is written when

| Change | Slots | Transforms | Bundles |
|---|---|---|---|
| None | 0 | 0 | 0 |
| The camera or the object moved | the object's | 0 | 0 |
| A copy moved, within its clump's box or not | the clumps whose centre changed | all lists | 0, if the clumps keep their sizes |
| A clump with another number of copies | the clumps whose centre changed | all lists | those that draw it |
| The transform buffer grew | those that changed | all lists | all |

## Limits
- 1,048,576 copies in all the lists that the scene uses, each list counted once, and 524,288 slots (`kMaxCopies`, `kMaxSlots`).
- An object that would go over one is left out whole, and `FrameOutputs::problems` says so with the numbers. Hidden objects
  count too, so that showing one can't make another vanish.
- WARP pays for each copy: a forest needs a graphics card.

## Not built yet
- The cut view leaves copies out, and bounced light doesn't see them. Both say so in the result's problems.
- Nothing says which copy is at a pixel, and touching copies in one plane have no outline between them.

## Tests and times
- `tests/render/placements/`: `ctest -R render_placements` needs no GPU, `ctest -R render_copies` draws copies against an object
  for each copy, on both adapters.
- `forgedcc_copies_times` measures it ([building.md](../building.md)).
