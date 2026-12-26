# Many copies of a mesh

An object can draw a few meshes at many places: a power line, a fence, a forest. It stays one object, with one id. The plan is
[Drawing many copies of one mesh](../plans/2026-12-25-draw-instances.md); its stages 1 to 3 are built: the
renderer, the extractor, and which copy is at a pixel. No kit has a block that gives copies yet, except those of tests. What a user sees is in
[Objects, UVs and scripted types](../rendering/surfaces.md#many-copies-in-one-object).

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

## From a document
`extract/instances.h` turns the lists that blocks give (coredcc's `RenderInstances`) into placements.
- **A list** becomes one `RenderPlacements`, which all objects with the block share. Its id is the block's handle.
  - `InstanceBuffers` reads and checks it, and asks only for the version while that stays the same.
- **A prototype** becomes one `RenderMesh` for each block type, prototype key and choice of UV sets. Blocks share it.
  - Its id has bit 62 set (`kPrototypeMeshBit`), so it is no block's handle and none of the cut view's meshes.
  - Its parts go by material number, not by name, because two prototypes can have one mesh and different names.
  - Its face numbers count down from the largest, so none is a face of the block's own mesh.
  - Prototypes without copies are never read.
- **The UV sets** are those that any object with the list asks for, together. Other sets change `meshVersion` and the
  groups' meshes, not the list. Sets nobody asks for any more stay until something else changes.
- **Materials:** the material of the copy, else the one its prototype gives for the number, is a name. It means what it means for
  a mesh ([materials.md](../materials.md)), for each object on its own.
- **What fails:**
  - a wrong list: the object's own mesh is still drawn;
  - a prototype that can't be read: its copies are left out, and it is asked for again when a list with it changes;
  - too many copies: the object is left out whole, before its meshes are read.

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

## Which copy is at a pixel
- **The prepass with face numbers has a fifth target, `copy`:** 1 + the place of the copy's transform in the scene's buffer of
  transforms, or 0 where no copy is. An object's own mesh has 0 too.
- **The renderer reads it back only if the scene has copies.** `FrameOutputs::copyRows` says which rows belong to which list, and
  `RenderPlacements::places` which place in the block's list a row has.
- **The host turns each number seen into the copy's key** when the result is made (`CopyKeys` in `host/render/document.cc`), so
  `instanceAt` stays right when the list changes later. coredcc's `pick` gives the same keys.
- **The number tells copies apart within one frame only.** Another version of a list can put a copy in another row.
- **Another copy counts as another object** for outlines, cavity and scattering:
  - a joint between two touching copies has an outline;
  - cavity isn't drawn across it;
  - light doesn't scatter across it.
- **What runs for it:** outlines always need the prepass with face numbers. Cavity and scattering need it only if the scene has copies.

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
- An object that would go over one is left out whole. The extractor says so by name for the copies, and
  `FrameOutputs::problems` for the slots and for worlds made by hand.
- Objects hidden for one render (`hide`, `isolate`) count too, so that showing one can't make another vanish. Objects hidden in
  the document don't: their lists aren't read.
- WARP pays for each copy: a forest needs a graphics card.

## Not built yet
- The cut view leaves copies out, and bounced light doesn't see them. Both say so in the result's problems.
- `faceAt` is "" on copies. The renderer has the copy and the number of its mesh's face at each pixel, but coredcc has no way to ask a block
  for the name of such a face. The [plan](../plans/2026-12-25-draw-instances.md#what-faceat-on-a-copy-needs) says what is missing.

## Tests and times
- `tests/render/placements/`: `ctest -R render_placements` needs no GPU, `ctest -R render_copies` draws copies against an object
  for each copy, on both adapters.
- `tests/render/instances/`: a test block with a list (`copies_block.h`). `ctest -R render_instances` needs no GPU, `ctest -R
  scene_instances` draws such a document against one with an object for each copy.
  - `ctest -R which_copy` checks the keys against coredcc's `pick`, comparing renders, and the outlines, cavity and scattering of
    touching boards against an object for each board.
- `forgedcc_copies_times` and `forgedcc_instances_times` measure it ([building.md](../building.md)).
