# Several materials in one object

Status: built (2026-12-25, section 13). Draft 2, pressure-tested (section 12). The owner approved it on 2026-12-24, with the three recommendations of section 11.
How to use it: [materials.md](../materials.md).
Written by `forge-planner`. coredcc's half is built: [mesh-materials.md](https://github.com/joeedh/coredcc/blob/master/docs/mesh-materials.md).

## 1. What this is for
- **Today an object has one material.** A generated building is one mesh with brick walls, glass panes and a tiled roof, so
  it can only be drawn in one color.
- **coredcc (from `172d291`) lets a mesh say more:** each triangle has a material number, and each number has a name, such
  as `brick`. What a name refers to is left to the host.
- **This plan has the two things that are left for forgedcc:** which material a name means, and drawing one object with
  several materials.

What it looks like in use:
```
render.material.new(name='brick' baseColor=[0.4, 0.12, 0.08])      found by its name: nothing to assign
render.material.assign(target='scene.objects["House"]' name='roof' material='materials["Old tiles"]')
```

### Not in this plan
- **Drawing instances** (coredcc's `RenderInstances`). That needs a plan of its own. Section 9 says which parts of the present plan
  are ready for instance drawing.
- **Writing the numbers.** Which block gives them is UberTopo's: the block that shows a graph's output
  (`forgedcc-procedural` plans it), and later a column of face materials for complexes modelled by hand.
- **Two-sided materials.** A sheet such as a fence is invisible from behind, because the main pass draws front faces only.
  It is a real gap, but independent of this plan: it changes pipelines and normals, not which triangles a material has.

## 2. What is there now
- **`render.MaterialSlot`** (`kits/renderkit/src/slot.cc`) is an attachment on an object or on its data. It has one
  `OptStrong` reference, `material`, and payload version 1. `assignedMaterial(lib, object, data)` takes the object's, and else
  the data's.
- **The extractor** (`render/extract/extract.cc`) converts each material once a frame, asks each mesh for the UV sets that its
  materials' shaders read, reads the meshes whose version changed, and makes one `RenderObject` for each object.
- **The cache** (`render/cache.cc`) gives each object id one slot: a `GpuObject` of 176 bytes with its matrices, its material
  and its id. A draw's instance index is the slot. Lists are by program, images and UV sets, so all materials without a
  network share one list.
- **Shadow maps** ignore materials.
- **Names of blocks aren't unique** in coredcc (`Library`: "Names aren't unique").

## 3. Which material a name means

### The rule
For a triangle whose number has the name `brick`, on an object with some data, the first of these that exists:
1. the material that the **object's** slot has for `brick`;
2. the material that the slot on **the object's data** has for `brick`;
3. the **material named `brick`** among the document's materials, when exactly one material has that name;
4. the object's single material, as today;
5. the data's single material, as today;
6. the default grey, as today.

- **A triangle without a name** (no numbers, no names, an empty name, or `kGeometryNoMaterial`) starts at 4. So every
  document of today draws as it does now.
- **Names are compared exactly:** `Brick` isn't `brick`.
- **Several materials with the name:** none is taken by step 3, and a warning says to assign one. Taking the first would let
  an unrelated edit change the picture. This can happen by accident: a duplicate of a material keeps its name, and a setup
  script that runs twice makes two. The house is then grey until one of them is renamed, deleted or assigned (section 11).
- **A material that is deleted** is skipped, as an empty slot is, and an undo brings it back.
- **A pair without a material** (its reference was cleared on the datapath) is skipped too.
- **Only the document's own render.Material blocks** count in step 3, and only Live ones.

### What follows from it
- **A generator can ship without materials.** It names `brick`, and any document that has a material called `brick` uses it.
  Renaming a material can therefore change a picture. A warning says when the result is grey. When the object has a
  single material, that one is used instead, without a warning, because that is what it is there for. `objectMaterials`
  (section 6) says which step each material came from.
- **The single material no longer paints a whole object** whose names are all found by steps 1 to 3. Someone who assigns
  `Red` to such a house sees no change, so the render says so (section 6).

### Where it is stored
```cpp
struct NamedMaterial {
  litestl::util::string name;
  coredcc::RefCell material{coredcc::RefKind::OptStrong};
};
struct MaterialSlot {
  coredcc::RefCell material{coredcc::RefKind::OptStrong};
  litestl::util::Vector<NamedMaterial> named;   /* by name, each once, none empty */
};
```
- **Payload version 2:** the single reference as in version 1, then the number of pairs, then each pair's name and reference.
  A version 1 payload reads as a slot without pairs.
- **An older forgedcc** that opens a new file keeps every slot unread, as coredcc does for any newer payload, and draws all
  assigned materials grey. The version belongs to the attachment's type, so this also holds for slots without pairs.
- **Kept in order of the names' bytes,** so that an undo puts a removed pair back in its place, and files don't depend on the order
  of the edits.
- **Read refuses** an empty name, a name twice and names out of order, as a damaged payload.

### Setting it
- **`render.material.assign` gets an optional input `name`.**
  - Without it, the command does what it does today.
  - With it, it sets the pair for that name. An empty `material` removes the pair.
  - An empty `name` is the same as none.
  - **It isn't remembered** (`PropAccess::NotRemembered`). coredcc fills a string input in from the last call otherwise, and
    assigning `Oak` to a table after `roof` to a house would make a pair `roof` on the table.
  - Removing a pair that isn't there does nothing, and attaches no slot.
  - It undoes and redoes in one step, with and without a slot on the target.
- **It takes any name,** also one that the mesh doesn't have at the moment: a generator's output can lose and regain names
  as its inputs change. The render warns (section 6).
- **References are reported to the library with their owner:** `initRef` and `noteRefAdded` for a new pair, `noteRefRemoved`
  for a removed one, and `writeRef(owner, ...)` for a changed one.
- **On the datapath:** `attachments["render.MaterialSlot"].named["brick"].material`, a collection keyed by name whose items
  have `name` (read only) and `material` (written and undone through its cell). Pairs are added and removed by the command.

### In the kit
`renderkit` has the rule, so that another host gets the same answer:
```cpp
/** The document's materials by name, built once for many questions. */
class MaterialsByName { explicit MaterialsByName(const Library &); BlockHandle find(std::string_view, bool *several) const; };
/** Where a material came from: the steps of the rule. */
enum class MaterialFrom { ObjectPair, DataPair, Name, Object, Data, None };
struct FoundMaterial { BlockHandle material; MaterialFrom from; bool several; };
FoundMaterial materialForName(const Library &, BlockHandle object, BlockHandle data, std::string_view name,
                              const MaterialsByName &);
```
`assignedMaterial` stays as it is: steps 4 and 5.

## 4. The render world
```cpp
struct MeshPart { uint32_t firstIndex = 0, indexCount = 0; };
struct RenderMesh { /* ... */ litestl::util::Vector<MeshPart> parts; };
struct RenderObject { /* ... */ int32_t partMaterials = -1; };   /* where its first is in the world's */
struct RenderWorld { /* ... */ litestl::util::Vector<RenderMaterial> partMaterials; };
```
- **`RenderMesh::parts`** is empty, or divides all the indices in order: each part starts where the last one ends, in whole
  triangles. A part may be empty (a cut leaves some without triangles).
- **`RenderObject::partMaterials`** is -1, or the place of its materials in the world's list, one for each of its mesh's parts.
  A list in each object would double the size of every `RenderObject`, as litestl's `Vector` keeps 4 items inline.
- **-1 means one draw with `material`,** also when the mesh has parts. An object whose parts all have the same material
  block goes this way, so it costs what it does today.
- **`material` with `partMaterials`** is the material that covers the largest area, all its parts together, in the mesh's own
  space. When two materials cover the same area, the one whose part comes
  first wins. Only the cut view may read it then (section 5):
  everything else goes through one function, `forEachMaterial(world, object, fn)`.
- **`validate()`** checks both, and each part's material as it checks `material`: its values, its shader, and that the mesh
  has the UV sets the shader reads.
- **At most 256 parts** (`kMaxMeshParts`). A mesh with more is drawn with the single material, with a warning. The extractor
  first joins neighbouring parts that end at the same name or at no name, so a mesh without names never gets there. Without a
  limit, a script that numbers every triangle would make 65,536 draws for each object.

## 5. The renderer

### The cache
- **A slot for each part drawn with a material of its own.** Slots are found by object id and part, and an object with
  `partMaterials` has one for each part that has triangles. Its matrices and its id are the same in each.
  - Its first part always has a slot, even without triangles: the shadow maps use it.
  - The id image, outlines, `faceAt`, `frameOn`, comparisons and the ids in results then need no change: all parts write the
    object's id.
  - Its cost is 176 bytes a part, and moving the object writes each of them.
- **The rows of fixed materials that scatter** (`fixedRows_`) become one for each such part.
- **A draw item gets its part's first index and count,** relative to the mesh's range. The turned indices of a mirrored object
  keep the triangles' order, so the same numbers fit them.
- **A list's signature covers them.** A repaint that moves a boundary between two parts keeps the mesh's index count and may
  keep its place in the pages, and the bundles must still be encoded again.
- **UV sets** are uploaded for every part's shader.
- **`objectsDrawn` and `scatterObjects`** go on counting objects: the different ones in the lists that were really drawn. A flag
  on an object's first part isn't enough, as that part may not scatter, or its program may still be compiling.
- **`objectsWritten`** counts slots, as it does now, and its comment says so: one for each part of an object that moved.
- **Slots are sorted with a real sort** before they are written. Today's insertion sort is quadratic at its worst, and parts
  multiply the slots.

### The passes
| Pass | With parts |
|---|---|
| Prepass, back faces, main, `scatter_light` | Each part in the list of its program, as an item |
| Sun, cube and environment shadow maps | The whole mesh in one draw, with the object's first slot: unchanged |
| AO, lines, sharpening, the scattering blur, tone map | Read images: unchanged |

- **Two checks read only `o.material` today:** `Renderer::worldScatters`, which says whether the frame scatters at all,
  and `scatterTooSmall`, which warns about scattering that is too small. Both have to ask every part, or a small wax part of a brick house would be
  drawn without its scattered light.
- **Two parts of one object that both scatter** blur into each other, since the blur compares ids. Blurring between the parts is
  correct for a face with two paints, and an object with one material blurs the same way today.
- **A border between two materials isn't an outline** unless the faces differ there.

### The cut view
- **`clipMesh` keeps the parts.** It goes through the triangles in order and writes them in order, so a part's triangles stay
  together, and it records where each part starts in the output. Parts without triangles stay, with a count of 0, so that they
  still match `partMaterials`.
- **A cut face has no parts,** so `addFace` sets `partMaterials` of the object that it copies to -1.
- **With `cut.colorFrom = "object"`,** the cut face has `material`'s base color: the material with the largest area. A house of
  brick with glass panes is filled in brick. The default color of cut faces doesn't come from the object.
- **Per wall** would be better for a building whose walls differ. It needs the material of each cut segment to go through
  `section.h`, `arrange.h` and `cells.h`, and two sides of one wall may disagree. Not in this plan.

## 6. The extractor

### In which order
1. **Names:** for each data block whose version changed, `geometryMaterialNames`. They are kept with the mesh's entry, as they
   belong to the version. A block without the slot costs a capability query, as now.
2. **Materials:** each object's names through the rule of section 3, and each material found is converted once a frame, as
   now. An object whose slot is absent shares its data's answers with the other objects of that data.
3. **UV sets:** for a mesh that has to be read, collect the UV sets that the networks of all the mesh's names read. For any
   other mesh, collect only the UV sets that are read by the names that its triangles use.
4. **Meshes:** `readMesh` takes `groupedIndices()` in place of `indices()`, and one part for each group. It also adds up each
   part's area. The mesh's entry keeps the areas, and which names have triangles.
5. **Objects:** `partMaterials` from the names that have triangles, or -1 when they are all the same material block. Only now
   do their shaders go into the world, and only their warnings are reported.

- **A name that no triangle has** (a generator that always names `trim`) has no effect: no warning, no program compiled, no
  image read. Only the UV sets of a mesh that is read may include some for it, as which names are used isn't known before.
  - For this, asking which UV sets a network reads is separated from adding its shader to the world (`Networks::of` does both
    today).
- **The entry is replaced by each read,** so the names go into the new one, and only when the read succeeded.
- **The names of the read are compared with those of step 1.** If they differ, the block gave two answers for one version, and
  its objects aren't drawn, with a warning. Drawing them could use a shader whose UV set was never asked for.
- **A script's `materialNames`** follows the rules of its `version` and `fill`: one that throws skips that object alone, and one
  that changes the document fails the frame.
- **What moves out of `extract.cc`** (22 KB): converting materials and the rule go to `extract/materials.{h,cc}`.

### Warnings
Each is one line, for all objects together, and names at most 8.
- **No material for a name:** `No material for 'trim', which 'House' and 11 more objects use, so it is drawn grey. Make a material
  called 'trim', or assign one with name='trim'.`
- **Several:** `3 materials are called 'brick', so none is taken by its name. Assign one, or rename the others.`
- **A pair that isn't used:** `'House' has a material for 'brik', but its mesh has no such name. It has 'brick', 'glass'.`
- **A single material that isn't used:** `'Red', assigned to 'House', isn't drawn: every part of its mesh has a material of its
  own. Assign it with a name to change a part.` Only for a material assigned to the object itself. It comes with each render,
  as other warnings do, until the material is taken off.
- **Too many parts** (section 4).

### What agents and scripts see
- **`forgedcc::objectMaterials(h, object)`** gives the names of an object's mesh, the material of each and which step of the rule
  it came from. It needs no GPU and reads no triangles.
  - A name that two numbers have is listed once.
  - A script's `materialNames` that throws makes it an error of that call. One that changes the document is refused.
- **`document.summary`** gives each object with names a list `materials: [{name, material, from}]`. An object without names has
  none, and one whose names fail has `materialsError` with the reason. The table of materials by name is made once for a list.
  - It lists the names the mesh states, also those that no triangle has, as it doesn't read the mesh.
- **The guides:** the rule and the command's `name` go into a new `docs/materials.md`. `rendering.md` (58 KB) and
  `headless.md` (31 KB) link to it, with one paragraph in the second, which the MCP guide reads.

## 7. What it costs
| What | Expected |
|---|---|
| A document without names | One capability query for each changed mesh. All dump files byte for byte the same |
| An object with *k* materials | *k* draws in the prepass and the main pass, *k* × 176 bytes, one draw in each shadow map |
| Moving it | *k* slots written |
| Repainting | The mesh read and uploaded again whole, as for any change today |
| Grouping | About 5 ms for a million triangles in mixed order (coredcc's measurement) |

**Limits that the build has to meet,** on WARP and the RTX 5050, RelWithDebInfo, 512²:
- 4,000 boxes without names: sync and frame within 3% of master.
- 4,000 boxes with 6 materials each: no slower than 24,000 separate objects with one material each, and shadow maps no slower
  than for 4,000 boxes.

## 8. Tests
- **Kit** (`tests/renderkit/`, in a bare coredcc Runtime):
  - each step of the rule against the next, two materials with one name, a deleted material and its undo;
  - two calls of `assign` in a row, the second without `name`, through `invoke`;
  - `assign` with `name`: a new slot, a new pair, a changed one, a removed one, each with undo and redo;
    `auditRelations()` after each;
  - version 1 files; version 2 written, read and refused when damaged; a duplicated object.
- **World and cache:** `validate()` on bad parts; a part in the middle; a mirrored object; a moved boundary with the same
  number of indices; a part that appears and goes; the number of objects counted. Counted rules (`test_rules`): a new color on
  one part writes one slot and encodes nothing.
- **Pictures against separate objects:** an object of 3 closed boxes with 3 materials against 3 objects of one box each, not
  rotated, for plain, network and image materials. Colors, depth, normals and shadows are the same bytes; only ids differ.
- **Scattering against `reference.cc`,** with only the smallest part scattering, and with a first part whose network is still
  compiling. Separate objects can't be compared here: the blur stops at another id.
- **Rotated, with one surface of 3 materials:** depth, normals and shadows against the same object in one material.
- **Cut:** the kept part as above, with the plane through all three parts, through one, and along a border. The cut face's
  shape against the same object in one material, and its color.
- **Extractor:** `mesh_block.h`'s block with numbers in mixed order; UV sets asked by one material only; a name without
  triangles, whose material has a network, an image and a missing UV set, changes nothing; names that change in
  the same version; each warning's text, and none for documents of today.
- **Node:** a script object type with `materialNames`, drawn in three colors; `document.summary`; save and load.
- **A picture for people:** a small house by script, with brick, glass and tiles, from outside and cut.
- **Before the first change:** all dump files, compared after each stage.

## 9. What it leaves ready for instances
- A mesh's parts are by number, and coredcc's `instanceMaterial(list, place, number)` answers by number too, so an instance
  gets `partMaterials` in the same way.
- **A slot has both matrices and material.** For 10,000 instances with 4 materials that is 7 MB, with the matrices 4 times. The
  instances' plan decides whether to separate the two. Doing it now would change every shader for no gain in what this plan
  draws.

## 10. Stages
Each is a pull request with its tests, for the owner to merge.

| Stage | What | Needs |
|---|---|---|
| 0 | The coredcc pin at `172d291` or later, which has material numbers and instances. UberTopo may stay: forgedcc only requires that its coredcc contains UberTopo's tag. The dcc tests of UberTopo run on it | — |
| 1 | The render world, the cache, the passes and the cut (sections 4 and 5), with worlds made by hand | — |
| 2 | The kit: slot, command, rule, datapath (section 3) | — |
| 3 | The extractor, warnings, `objectMaterials`, summary, guides, script tests and the picture (section 6) | 0, 1, 2 |

- **Stages 1 and 2 can be built at the same time.** They share no source file, only `tests/CMakeLists.txt` (32 KB), which lists
  every test. Stage 2 moves the kit's tests to a `tests/renderkit/CMakeLists.txt`, and puts its new tests in a file of their
  own, as `test_renderkit.cc` is at 34 KB.
- **Overlap:** `forgedcc-gi-planner` works on the renderer. If its plan reads `RenderObject::material` or the object slots, it
  has to know of `partMaterials`.

## 11. For the owner
1. **The order of section 3.** The document's material of the same name comes before a single material assigned to the object.
   Recommended, as agreed on 2026-12-24: one assigned material then serves as what is left over. The cost is that assigning `Red`
   to a house with named materials doesn't paint it red. The warning explains it.
2. **Several materials with the same name.** Recommended: none is taken, with a warning. A duplicated `brick` then turns the
   house grey until one of the two is renamed or assigned. Taking the older one instead would keep the picture, but which one
   counts would be hard to see.
3. **Two-sided materials** as a plan of their own, after this one.

## 12. The pressure test of draft 1
Done on 2026-12-24 by a fresh agent that had the plan and the code, by reading alone. The design held. Eight claims broke:

| What broke | What changed |
|---|---|
| Only the cut view reads `material`: `worldScatters` and `scatterTooSmall` do too, so a small scattering part would have lost its scattering without a word | Both ask every part, through one function (sections 4 and 5) |
| `assign` without `name` does what it does today: coredcc would have remembered the last `name` | The input isn't remembered (section 3) |
| Stages 1 and 2 share no file: both change `tests/CMakeLists.txt` | Said in section 10, with the kit's tests moved |
| One object with 3 materials gives the same bytes as 3 objects with a third each: not when cut, scattering or rotated | Other comparisons for these (section 8) |
| A flag on the first part keeps the counts right: that part may not scatter or not be ready | Different objects are counted (section 5) |
| All names count: false warnings and wasted compiling for names without triangles | Only names with triangles count (section 6) |
| `material` was the largest part's in one place and the largest area's in another | The largest area of a material (section 4) |
| Warnings show whenever a name finds nothing: not when a single material takes over | Said as an accepted case (section 3) |

**Smaller changes from it:** the example's path; older versions and slots without pairs; pairs without a material; no empty slot
from a removal; the size of `RenderObject`; the first part's slot; the limit of parts for meshes without names; errors in the
summary; a guide of its own.

**What survived, checked in the code:** stage 2 doesn't need stage 0; UberTopo's pin may stay; the use of coredcc's names,
groups and references; ids, `faceAt`, outlines, hiding and isolating work by object; clipping keeps triangles in order; turned
indices fit the parts; the lists' signature has to cover the parts; objects that share a mesh with different slots; failed and
pending networks; sheets.

**Not checked:** all times; whether forgedcc builds and passes its tests on coredcc `172d291`, which stage 0 finds out; that the
dump files stay the same.

## 13. As built
The rule, its order and what is stored are those of the plan. What differs, by stage:

**Stage 1, the render world, the cache, the passes and the cut** ([forgedcc#94](https://github.com/joeedh/forgedcc/pull/94)):
- **`forEachMaterial` takes the mesh too,** since an object doesn't know how many parts it has.
- **An object's first part keeps its slot even when it is empty.**
- **Moving the border between two parts needs a new version of the mesh.**

**Stage 2, the kit** ([forgedcc#93](https://github.com/joeedh/forgedcc/pull/93)):
- **The command keeps the materials that its undo and redo write,** so that a purge in between can't free them.
- **It notifies the `ChangeBus`,** as other edits of an attachment do.

**Stage 3, the extractor, scripts and the guides:**
- **`forgedcc::objectMaterials` takes a list of objects,** not one, so that `document.summary` makes the table of materials by name once for its list.
  `forgedcc-script` has it as `objectMaterials(ctx, objects)`.
- **`document.summary` lists at most 50 names an object,** and then says how many there are (`materialCount`). An entry has `several: true` when more
  than one material has the name.
- **The warnings are in a file of their own,** `extract/material_warnings.{h,cc}`. Each kind has at most 8 lines, and one that counts the rest.
  - Added: one for assignments to a mesh's data, and one for objects whose mesh names no parts at all.
  - "It isn't drawn" for a single material isn't said when some part is drawn with that material.
  - An assignment for a name that the mesh states, but no triangle has, gives no warning.
- **A mesh whose `materialNames` fails is asked once in an extract,** and one warning names all its objects.
- **`MaterialsByName::count`** was added to the kit, for the warning's number of materials with one name.
- **What reads `RenderObject::material` alone:** besides the cut view's color of cut faces, the CPU part of bounced light
  (`render/gather/material.cc`), which came to master at the same time and which no render uses yet. Its next stage has to ask for the material of a
  triangle's part.

**Tests that differ from section 8:**
- A document's object with parts is compared with an object for each part, whole and cut, on both adapters, in plain materials. Every pixel has the same
  color, depth and normal, but for the last bits of depth and normals on the cut faces, which are filled in other triangles. Networks and images on
  parts are compared on worlds made by hand (stage 1), and the extractor's tests cover their UV sets.
- The picture is of two houses from outside. It isn't cut.

**Measured:**
- All 104 files of `forgedcc_render_dump` on WARP are byte for byte the same before and after stage 3.
- Stage 1, medians at 512×512:

| What | RTX 5050 | WARP | Limit |
|---|---|---|---|
| 4,000 boxes without parts, before and after stage 1 | 10.06 and 10.07 ms | 249.2 and 247.2 ms | 3%: met |
| 4,000 boxes with 6 materials, against 24,000 objects | 15.5 against 23.9 ms | 338 against 349 ms | faster: met, but on WARP the lead is within the noise |
| The same with a shadowed sun | 17.1 against 34.4 ms | 403 against 667 ms | faster: met |
| The shadow map of the boxes with 6 materials, against 4,000 plain boxes | 1.6 to 1.9 against 1.0 to 1.7 ms | 64 to 65 against 71 to 77 ms | no slower: met on WARP, undecided on the RTX 5050 |

  The shadow map's times on the RTX 5050 are too noisy to decide. That needs a timer on the pass.
- Stage 3, a whole frame (extracting and rendering) of 4,000 boxes without names at 512×512, against master, in turns. Each number is the best frame of a
  run of 30 or 40, and a range is over several runs, on a machine that other builds were using:
  - **As first built,** the RTX 5050 took 30.1 to 31.2 ms against master's 28.4 to 29.4, about 6% more and over the limit of 3%. All of it was in the
    extractor. WARP took 260.3 against 259.4 ms, within the limit.
  - **After the commit "objects without names cost no more than before",** the RTX 5050 takes 25.1 to 26.9 ms against master's 27.9 to 28.6: met. These
    are the runs in which the machine wasn't fully loaded and the GPU ran at the same speed.
  - On WARP, the runs after that commit were too noisy to compare (master's own best frames were from 115 to 296 ms). The commit changes only the extractor.
