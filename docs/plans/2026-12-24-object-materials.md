# Several materials in one object

Status: draft 1, 2026-12-24, not pressure-tested yet. Nothing is built before the owner approves it.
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
render.material.assign(target='objects["House"]' name='roof' material='materials["Old tiles"]')
```

### Not in this plan
- **Drawing instances** (coredcc's `RenderInstances`). That needs a plan of its own. Section 9 says what this one leaves
  ready for it.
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
2. the material that the **data's** slot has for `brick`;
3. the document's **material called `brick`**, if exactly one is;
4. the object's single material, as today;
5. the data's single material, as today;
6. the default grey, as today.

- **A triangle without a name** (no numbers, no names, an empty name, or `kGeometryNoMaterial`) starts at 4. So every
  document of today draws as it does now.
- **Names are compared exactly:** `Brick` isn't `brick`.
- **Several materials with the name:** none is taken by step 3, and a warning says to assign one. Taking the first would let
  an unrelated edit change the picture.
- **A material that is deleted** is skipped, as an empty slot is, and an undo brings it back.
- **Only the document's own render.Material blocks** count in step 3, and only Live ones.

### What follows from it
- **A generator can ship without materials.** It names `brick`, and any document that has a material called `brick` uses it.
  Renaming a material can therefore change a picture. That is wanted, and section 6's warnings show when a name finds nothing.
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
- **An older forgedcc** that opens a new file keeps the slot unread, as coredcc does for any newer payload, and draws grey.
- **Kept in order of the names,** so that an undo puts a removed pair back in its place, and files don't depend on the order
  of the edits.
- **Read refuses** an empty name, a name twice and names out of order, as a damaged payload.

### Setting it
- **`render.material.assign` gets an optional input `name`.**
  - Without it, the command does what it does today.
  - With it, it sets the pair for that name. An empty `material` removes the pair.
  - An empty `name` is the same as none.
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
struct RenderObject { /* ... */ litestl::util::Vector<RenderMaterial> partMaterials; };
```
- **`RenderMesh::parts`** is empty, or divides all the indices in order: each part starts where the last one ends, in whole
  triangles. A part may be empty (a cut leaves some without triangles).
- **`RenderObject::partMaterials`** is empty, or has one for each of its mesh's parts.
- **Empty means one draw with `material`,** also when the mesh has parts. An object whose parts all have the same material
  goes this way, so it costs what it does today.
- **`material` with `partMaterials`** is the material of the part with the largest area. Only the cut view reads it
  (section 5).
- **`validate()`** checks both, and each part's material as it checks `material`: its values, its shader, and that the mesh
  has the UV sets the shader reads.
- **At most 256 parts** (`kMaxMeshParts`). A mesh with more is drawn with the single material, with a warning. Without a
  limit, a script that numbers every triangle would make 65,536 draws for each object.

## 5. The renderer

### The cache
- **A slot for each part drawn with a material of its own.** Slots are found by object id and part, and an object with
  `partMaterials` has one for each part that has triangles. Its matrices and its id are the same in each.
  - The id image, outlines, `faceAt`, `frameOn`, comparisons and the ids in results then need no change: all parts write the
    object's id.
  - Its cost is 176 bytes a part, and moving the object writes each of them.
- **The rows of fixed materials that scatter** (`fixedRows_`) become one for each such part.
- **A draw item gets its part's first index and count,** relative to the mesh's range. The turned indices of a mirrored object
  keep the triangles' order, so the same numbers fit them.
- **A list's signature covers them.** A repaint that moves a boundary between two parts keeps the mesh's index count and may
  keep its place in the pages, and the bundles must still be encoded again.
- **UV sets** are uploaded for every part's shader.
- **`objectsDrawn` and `scatterObjects`** go on counting objects. An item says whether it is its object's first in the count.
- **Slots are sorted with a real sort** before they are written. Today's insertion sort is quadratic in the slots that
  changed, and parts multiply those.

### The passes
| Pass | With parts |
|---|---|
| Prepass, back faces, main, `scatter_light` | Each part in the list of its program, as an item |
| Sun, cube and environment shadow maps | The whole mesh in one draw, with the object's first slot: unchanged |
| AO, lines, sharpening, the scattering blur, tone map | Read images: unchanged |

- **Two parts of one object that both scatter** blur into each other, since the blur compares ids. That is right for a face
  with two paints, and is what one object does today.
- **A border between two materials isn't an outline** unless the faces differ there.

### The cut view
- **`clipMesh` keeps the parts.** It goes through the triangles in order and writes them in order, so a part's triangles stay
  together, and it records where each part starts in the output. Parts without triangles stay, with a count of 0, so that they
  still match `partMaterials`.
- **A cut face has no parts,** so `addFace` empties `partMaterials` of the object that it copies.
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
3. **UV sets:** those that the shaders of all its materials read.
4. **Meshes:** `readMesh` takes `groupedIndices()` in place of `indices()`, and one part for each group. It also adds up each
   part's area.
5. **Objects:** `partMaterials` from the parts' numbers, or nothing when they are all the same material.

- **All names count for steps 2 and 3,** also one that no triangle has. A mesh has to be asked for its UV sets before it is
  read, so which names are used isn't known yet. Doing this only for changed meshes would make warnings differ between two
  renders of the same document.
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
  own. Assign it with a name to change a part.` Only for a material assigned to the object itself.
- **Too many parts** (section 4).

### What agents and scripts see
- **`forgedcc::objectMaterials(h, object)`** gives the names of an object's mesh, the material of each and which step of the rule
  it came from. It needs no GPU and reads no triangles.
- **`document.summary`** gives each object with names a list `materials: [{name, material, from}]`. An object without names has none.
- **The guides** `headless.md` and `rendering.md` get the rule and the command's `name`. The MCP guide reads the first.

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
  - `assign` with `name`: a new slot, a new pair, a changed one, a removed one, each with undo and redo;
    `auditRelations()` after each;
  - version 1 files; version 2 written, read and refused when damaged; a duplicated object.
- **World and cache:** `validate()` on bad parts; a part in the middle; a mirrored object; a moved boundary with the same
  number of indices; a part that appears and goes; the number of objects counted. Counted rules (`test_rules`): a new color on
  one part writes one slot and encodes nothing.
- **Pictures against `reference.cc`:** an object with 3 materials against 3 objects with a third of the triangles each, for
  plain, network, image and scattering materials. Colors, depth, normals and shadows are the same bytes; only ids differ.
- **Cut:** the same comparison with the plane through all three parts, through one, and along a border; the fill's color.
- **Extractor:** `mesh_block.h`'s block with numbers in mixed order; UV sets asked by one material only; names that change in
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

- Stages 1 and 2 touch no file in common, so they can be built at the same time.
- **Overlap:** `forgedcc-gi-planner` works on the renderer. If its plan reads `RenderObject::material` or the object slots, it
  has to know of `partMaterials`.

## 11. For the owner
1. **The order of section 3.** The document's material of the same name comes before a single material assigned to the object.
   Recommended, as agreed on 2026-12-24: one assigned material then serves as what is left over. The cost is that assigning `Red`
   to a house with named materials doesn't paint it red. The warning explains it.
2. **Several materials with the same name.** Recommended: none is taken, with a warning.
3. **Two-sided materials** as a plan of their own, after this one.
