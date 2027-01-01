# Many copies of a mesh

An object can draw a few meshes at many places: a power line, a fence, a forest. It stays one object, with one id. The plan is
[Drawing many copies of one mesh](../plans/2026-12-25-draw-instances.md); it is built: the renderer, the extractor, which copy is
at a pixel, the cut view, and bounced light. UberTopo's generated blocks give their wires and their
repeated detailed bodies as copies. What a user sees is in
[Objects, UVs and scripted types](../rendering/surfaces.md#many-copies-in-one-object).

## The render world
- `RenderPlacements` (`world.h`) is a list of copies, and `RenderObject::placements` names it. An object can have a mesh, a
  list, or both. Objects can share a list and give it different materials (`placementMaterials`).
- `makePlacements` (`placements.h`) makes one from arrays like those of coredcc's `InstanceList`:
  - A **group** contains all the copies of one mesh that have the same material of their own. Mirrored copies and unmirrored copies go into separate groups.
  - A **clump** is up to 256 neighbouring copies of a group. Their middles lie within a quarter of the whole list's longest
    side. Without that limit, two wires at the two ends of a line would be one caster as large as the scene.
- **Give a group the same `key` from version to version.** The key and the clump's number in its group find what the GPU has. With
  other keys, moving one pole encodes nearly every bundle again.
- **Ask `forEachPlaced` for what an object draws where,** and `forEachPlacedMaterial` for its materials too. A loop that reads
  only `RenderObject::mesh` misses the copies, and `mesh` can be 0.

## From a document
`extract/instances.h` turns the lists that blocks give (coredcc's `RenderInstances`) into placements.
- **A list** becomes one `RenderPlacements`, which all objects with the block share. Its id is the block's handle.
  - An object with a mesh of its own and a list without copies is an ordinary object: its `placements` is 0. Generated buildings are such objects.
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
  - A group with `objectSpace` has the object's space instead, as if its copies were in the object's own mesh. Its clumps say so in the last
    column of `ObjectData.normalMatrix`, which directions don't use: the clump's centre, and 1 (`copiesInObjectSpace` in `frame.slang`).

## Which copy is at a pixel
- **The prepass with face numbers has a fifth target, `copy`:** 1 + the place of the copy's transform in the scene's buffer of
  transforms, or 0 where no copy is. An object's own mesh has 0 too.
- **The renderer reads it back only if the scene has copies.** `FrameOutputs::copyRows` says which rows belong to which list, and
  `RenderPlacements::places` which place in the block's list a row has.
- **The host turns each number seen into the copy's key** when the result is made (`host/render/name_pixels.h`), so
  `instanceAt` stays right when the list changes later. coredcc's `pick` gives the same keys.
- **The number tells copies apart within one frame only.** Another version of a list can put a copy in another row.
- **Another copy counts as another object** for outlines, cavity and scattering:
  - a joint between two touching copies has an outline;
  - cavity isn't drawn across it;
  - light doesn't scatter across it.
- **What runs for it:** outlines always need the prepass with face numbers. Cavity and scattering need it only if the scene has copies.

## Bodies of a generated block
UberTopo's generated blocks can list two kinds of copies: wires, and bodies that the graph places often, such as the insulators of a power
line. A body that is a copy has to look and act as if it were in the block's own mesh, since an edit can move it from one to the other.
- **Which bodies:** UberTopo decides ([its guide](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-generated-block.md)). Bodies of one
  kind become copies when there are 8 or more of them, each has 100 triangles or more, and none of their space is marked as empty. forgedcc asks for it in
  every document (`Generators::set_list_bodies`, in `host/host.cc`), before the first update.
- **To compare both ways,** tests and measurements call `forgedcc::listGeneratedBodies(ctx, false)`. The next update then puts all bodies into the mesh.
  Users have no reason to call it.
- **Which copies are bodies:** `copyIsBody` in `extract/complex_facts.h` asks UberTopo (`generated_copy`). Only the extractor and the host know it.
- **Faces:** the pixels of a body have the numbers of its prototype's faces. `namePixels` (`host/render/name_pixels.h`) gives them the numbers
  that the faces have in the block's whole picture, before anything reads them. So `faceAt`, the comparison of renders and a face's name are
  the same in both cases. It asks for each body in the picture once (`firstFaceOfCopy`), and keeps nothing for the next frame.
- **Patterns:** the groups of bodies have `objectSpace`, so noise, box images and bumps run through them as they do through the mesh. Groups of
  wires don't have it: each wire has the pattern of its own mesh. The cut's lists keep the mark.
- **Keys:** `instanceAt` gives a body's key. `RenderResult::instanceIsBody` says which keys are bodies'.
  `compareRenders` leaves these out, because the same body has a key when it is a copy and none when it is in the mesh. Its face tells which body it is.
- **What still differs** when a kind of bodies becomes copies, or stops being copies:
  - **The object's box** can grow. For a turned body that is drawn as a copy, the renderer takes the box around the turned bounding box of the body's mesh. An automatically framed camera
    moves a little then, and the sun's shadow map is fitted a little differently, which moves the edges of shadows. In a close picture of a pole, 1,895
    of 102,400 pixels had another color; without shadows none had. `useCameraOf` keeps the camera.
  - **Cavity** isn't drawn across the gap between two bodies that are copies.
  - **Far from the origin** patterns differ a little, because floats are coarse there: 40 km away, in about 15 % of the bodies' pixels.
  - **Triangles' edges:** a few pixels along them can show the neighbouring face, because the corners are rounded differently.
- **Rooms:** a body with a room inside stays in the mesh, because `RenderInstances` can't say which spaces of a copy are empty. `kindsWithRooms` counts the
  kinds that this keeps out.

## In the cut view
`render/cut/copies.h` sorts an object's copies by the plane, and `WorldCut` (`cut.h`) cuts those that it crosses, each as an object of its own is
cut. For the frame, the object is drawn with lists that the cut makes (`CutLists`):
- **One list instead of the block's,** if the cut leaves out or cuts any copy. It has the clumps with the copies that are kept, in their order, and then
  each cut copy with its cut mesh, as a group and a clump of its own.
- **One list with the cut faces** of the object's copies, and one with the faces that overlaps share. They are drawn by further objects with the
  same id and the cut's bits, as the cut face of an ordinary object is.

What that means for other code:
- **`RenderPlacements::source` is the id of the block's list,** and `places` counts in that list. So a cut copy and its face have the copy's key.
  `source` is 0 for a block's own list.
- **The lists of the cut have ids and versions of their own.** An id stays from cut to cut. `version` changes only with the copies, and
  `meshVersion` with the cut meshes and the boxes: a plane that moves without reaching another copy changes only `meshVersion`.
- **`Clump::number` can have gaps** in such a list, because the clumps that are left keep their numbers. That is how the renderer finds their
  bundles again.
- **After the frame the world is as before.** `SceneCut::restore` takes out the lists, objects, meshes and materials that the cut added.
  `SceneCut::lists()` still has the lists then, for the keys.
- **A list that several objects share** becomes a list for each of them in a cut, since the plane is somewhere else for each. All of them count
  towards `kMaxCopies`.
- **Overlaps:** copies are compared with each other and with all other cut objects. What counts as touching allows for the float transforms of the
  list (`placeError`). Otherwise, touching copies far from the list's origin would be reported as overlaps.
  - **A part of the plane that several pieces of an object fill** counts once in the object's area, and once in its overlap with another object. It
    belongs to the first piece, which also draws it: the object's own mesh, and then the copies by their `places`. The order of the list's rows
    doesn't matter, since any copy that comes or goes can change it.
  - **When cut faces can't be compared** (`overlapsUnknown`), the areas are sums over the pieces, and what they share counts for each.
  - **Many copies in nearly one spot** would need more time and memory than there is. So a group of faces that meet is given up on when it has more
    than 1 million splits of segments in one round or 4 million walls (`arrange.h`), 32 million objects in cells (`cells.h`), 8 million pairs of
    objects, or 1 billion pairs in cells (`overlap.h`). Each is counted before the memory is taken. Of boxes 1.2 mm apart, 450 are still
    compared; the time until the cut gives up is at most about 15 s, with 720. 2,000 take 0.2 s.
- **`RenderPlacements::attached`** marks a list whose copies are fastened to their object's own mesh, as wires and insulators are to a power line. The cut does not count the volume that such a copy
  shares with that mesh (or with another copy of the object) as an overlap. The faces are still triangulated together, so that no two of them lie in
  one plane. The extractor sets the mark for UberTopo's generated blocks (`copiesAreAttached` in `extract/complex_facts.h`).
- **At most 20,480 copies are cut** (`kMaxCutCopies`), and no more once their pieces have 8 million triangles (`kMaxCutTriangles`). A piece is a kept
  part with its filled face; copies that are cut alike share it, and it counts once. Objects' own meshes don't count.
  - They are counted object after object, and in an object by `places`. From the first that is too many on, all copies in the plane are left out.
  - An object with copies left out has the area 0 and no line in `cutAreas()`. Its overlaps are those of the copies that are cut.
  - `WorldCut::limits` sets lower limits for tests.
  - The number is the highest, in steps of 2,048, whose first picture takes at most 10 s on both adapters. Measured on 2026-12-27 at 1024 × 1024
    with upright posts of 100 triangles, or turned ones, each of which is cut differently. The time is the whole first picture's, with the cut and
    without running the graph, and the memory is the process's largest. The times on WARP are those of a machine with little else to do; with
    other work on it they doubled.

    | Copies in the plane | Graphics card | WARP |
    |---|---|---|
    | 16,384 upright | 2.2 s, 0.4 GB | 4.2 s, 1.4 GB |
    | 16,384 turned | 5.0 s, 1.2 GB | 7.4 s, 2.2 GB |
    | 20,480 turned | 5.7 s, 1.0 GB | 8.9 to 9.5 s, 2.6 GB |
    | 22,528 turned | not measured | 10.3 s, 2.9 GB |
    | 24,576 turned | 7.0 s, 1.6 GB | 10.2 to 10.6 s, 2.9 GB |
    | 65,536 upright | 3.5 s, 0.9 GB | 13.9 s, 4.0 GB |
    | 65,536 turned, of which 52,632 are cut (8 million triangles) | 12.0 s, 3.2 GB | 20.7 s, 5.9 GB |
    | 20,480 that overlap their neighbours, upright | 15.4 s, 0.7 GB | 18.1 s, 2.1 GB |
    | 20,480 that overlap their neighbours, turned | 17.8 s, 1.1 GB | 23.2 s, 2.6 GB |
    | 20,480 in nearly one spot, which aren't compared | 7.6 to 9.1 s, 1.1 GB | 24 s, 5.2 GB |
    | 65,536 that overlap their neighbours, upright | 79 s, 1.6 GB | 82 s, 5.2 GB |

    In the mesh of their object, 16,384 turned posts take 16 s on the graphics card and 12 s on WARP, and 65,536 take 35 and 44 s.
- **The cut faces' colors with `colorFrom` "object"** are a matte material for each group of the block's list, made when that group has a cut copy.

## What is written when

| Change | Slots | Transforms | Bundles |
|---|---|---|---|
| None | 0 | 0 | 0 |
| The camera or the object moved | the object's | 0 | 0 |
| A copy moved, within its clump's box or not | the clumps whose centre changed | its list | 0, if the clumps keep their sizes |
| A clump with another number of copies | the clumps whose centre changed | its list and those after it in the buffer | those that draw it |
| The transform buffer grew | those that changed | all lists | all |

- **The cut view:** a list of the cut takes the place of the block's list in the buffer. When the plane moves, only the lists whose copies changed are
  written, and those that they push to another place.
- **Cut and uncut frames in turn:** the uncut frame uploads no mesh, and writes the transforms of the lists that the cut had shortened. The cut
  frame uploads its cut meshes again each time, as it does for ordinary objects.

## Limits
- 1,048,576 copies in all the lists that the scene uses, each list counted once, and 524,288 slots (`kMaxCopies`, `kMaxSlots`).
- An object that would go over one is left out whole. The extractor says so by name for the copies, and
  `FrameOutputs::problems` for the slots and for worlds made by hand.
- Objects hidden for one render (`hide`, `isolate`) count too, so that showing one can't make another vanish. Objects hidden in
  the document don't: their lists aren't read.
- WARP pays for each copy: a forest needs a graphics card.

## Bounced light
Copies block light, get it and give it, as objects do. They share one ray tree for their mesh:
[Copies](bounced-light.md#copies) in the guide to bounced light.

## Not built yet
- A block can't say which spaces of a copied mesh are solid or empty. The cut view uses `RenderMesh::spaces` of such a mesh, but coredcc's
  `RenderInstances` has no place for them, so the extractor never fills them in.
- `faceAt` is "" on copies that aren't a generated block's bodies. The renderer has the copy and the number of its mesh's face at each pixel, but coredcc has no way to ask a block
  for the name of such a face. The [plan](../plans/2026-12-25-draw-instances.md#what-faceat-on-a-copy-needs) says what is missing.

## Tests and times
- `tests/render/placements/`: `ctest -R render_placements` needs no GPU, `ctest -R render_copies` draws copies against an object
  for each copy, on both adapters.
- `tests/render/instances/`: a test block with a list (`copies_block.h`). `ctest -R render_instances` needs no GPU, `ctest -R
  scene_instances` draws such a document against one with an object for each copy.
  - `ctest -R cut_instances` cuts such documents: keys against `pick`, comparing renders, lines and scattering on the cut, and cut and uncut
    frames in turn. `scene_instances_cut` compares pictures, areas and overlaps with an object for each copy.
  - `ctest -R which_copy` checks the keys against coredcc's `pick`, comparing renders, and the outlines, cavity and scattering of
    touching boards against an object for each board.
- `ctest -R scene_generated_bodies` draws a power line with its insulators as copies and in the mesh, whole and cut. `tests/node/bodies.test.ts`
  (`ctest -R forgedcc_procedural`) does it with rows of posts: faces, sheets, comparing renders while a kind becomes copies, and patterns.
  `tests/node/stand.test.ts`, in the same test, has a small wood with plants of many sizes, whole and cut, against an object for each plant.
- `ctest -R render_cut_copies` tests the cut of lists without a GPU, against the same copies as objects.
- `forgedcc_copies_times`, `forgedcc_instances_times` and `forgedcc_cut_copies_times` measure it ([building.md](../building.md)).
