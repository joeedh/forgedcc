# Drawing many copies of one mesh

Status: draft 2 (2026-12-25), pressure-tested (section 11), approved by the owner with both recommendations of section 10 (2026-12-25).
Stages 1 (2026-12-25), 2 (2026-12-26, branch `forgedcc/draw-instances-extractor`), 3 (2026-12-26, branch `forgedcc/draw-instances-picking`)
4 (2026-12-26, branch `forgedcc/cut-copies`) and 5 (2026-12-26, branch `forgedcc/bounced-copies`) are built. What they measured and changed is in
sections 12 to 14, for stage 4 in [Copies in the cut view](2026-12-26-copies-in-the-cut-view.md), and for stage 5 in
[Copies in bounced light](2026-12-26-copies-in-bounced-light.md). How it works is in [copies.md](../renderer/copies.md).
Written by `forge-planner`. coredcc's half is built: [render-instances.md](https://github.com/joeedh/coredcc/blob/master/docs/render-instances.md).

## 1. What this is for
- **A power line, a fence or a forest is a few meshes at many places.** UberTopo's generators make such lists from G2 on
  (barriers and power lines), and G4 (trees) will make many more.
- **The first user is the power line of G2.** `forgedcc-procedural` calculated its size from the graph: 1,000 poles give about 9,000 copies.
  - 5,000 are parts of poles, from 3 prototypes.
  - 4,000 are wires. On uneven ground nearly every span has wires of its own: 2,000 to 4,000 prototypes, each used 1 to 3 times.
  - A pole can also be one prototype with three materials. Some copies are mirrored.
  - Moving one pole changes that pole's parts and the wires of 2 spans.
- **coredcc has the way to say it:** a block with the capability `RenderInstances` gives *prototypes* (the meshes) and
  *instances* (a transform, a prototype, a key, and optionally a material). forgedcc skips such a block today, so nothing shows.
- **This plan makes forgedcc draw them,** with materials, shadows, the cut view, bounced light, and a way to ask which copy is at a pixel.

**Not in this plan**
- Making copies by script or in the interface. Only native blocks give instances, and coredcc doesn't let scripts do it.
- Drawing ordinary objects that share a mesh in one call. They stay one draw each
  ([measured](../research/2026-12-24-mesh-gpu-packing.md): almost no gain on WARP).
- Coarser meshes for distant copies, and leaving out copies that are outside the picture one by one.
- Values for each copy that a material can read, such as a color. coredcc has none yet.

## 2. What a user gets
- **An object whose block has instances is drawn,** together with the block's own triangles if it has some.
- **It stays one object:** one id, one entry in `legend()`, `hide` and `isolate`, and one row in the comparison of two renders.
- **Materials by name** follow the rule of [materials.md](../materials.md): the object's pair, the data's pair, the document's only material
  of that name, the object's single material, the data's, grey.
- **`result.instanceAt(x, y)`** gives the key of the copy at a pixel, as 32 hexadecimal digits, or "". coredcc's `pick` gives the same key.
  It needs `faces` on, as `faceAt` does.
- **`document.summary`** has `instances`, the number of copies, for such an object.
- **Warnings** name the object when its list or one of its prototypes can't be read, and say why.

## 3. How it is drawn

### One draw for up to 256 neighbouring copies
- An object's instances are sorted into **groups** with the same prototype, the same material of their own and the same handedness
  (mirrored or not). A transform that flattens the mesh counts as not mirrored.
- Each group is sorted along a space-filling curve and cut into **clumps** of at most 256 copies. A clump also ends where the next copy's
  middle would be further than a quarter of the whole list's longest side from another's, along an axis. Otherwise two wires at the two ends of a line would be one caster as large as
  the scene, which fits into no group of casters.
- **A clump is one draw** with an instance count (for each part of its mesh, if the mesh has several materials).
- **A clump has a slot** in the object buffer for each part, as a part of an object has today. So 100,000 copies of a mesh with one material
  take 391 slots and draws instead of 100,000.
- **Clumps are the units of the shadow maps too.** Each is a caster with its own bounds, so a point light's face draws only the clumps that
  it sees.
- **A prototype that is used once costs as much as an object with its own mesh.** Only repeated copies become cheaper.
- **The cache knows a clump by** its object, prototype key, handedness, own material and its number within the group. The place in the
  list isn't used: moving one pole would then encode 101 bundles again instead of 6.
- **Draw lists compare the instance count and the transform buffer's generation too.** Without them, a clump that shrinks from 256 to 200 copies
  would keep its old bundle.

### Where the transforms are
- **A second storage buffer** in bind group 2 (and in the shadow maps' group 1) holds each copy's transform: three rows of four floats, 48 bytes.
  - Each copy's transform is stored relative to **the centre of its clump**. The matrix of the clump's slot holds that centre. The error is then below
    0.002 mm at any distance. Relative to the list's origin it would reach 2 mm at 10 km.
  - Moving the camera or the object writes only the clumps' slots.
  - When any list changes, the buffer is written again as a whole. That is 432 KB for the power line, and keeping track of free ranges
    isn't worth its code.
- **The instance index says both the slot and the copy.** A draw passes `firstInstance = slot × 256`, so in the vertex shader
  `slot = index / 256` and `copy = index mod 256`. Every draw does this, also of an ordinary object, whose `copy` is 0.
- **`ObjectData.id.w`,** unused today, is 0 for an ordinary object, else 1 + the place of the clump's first transform.
  With 0 the vertex shader does what it does now.
- **The normal** of a copy goes through the cofactors of its transform's 3×3 and then through the clump's normal matrix.
  - The sign for mirrored copies is multiplied into the clump's normal matrix on the CPU, in doubles. The shader can't find it: in float, the
    determinant of a flat transform has the wrong sign in 15% of cases.
  - A normal whose length becomes 0 is replaced by a fixed direction, for copies only, so none is NaN.
- **`LOCAL_POSITION`,** which shader nodes read, stays the prototype's own space: every copy has the same pattern.
  - **`objectNormal` in `nodes.slang`** must match it: box projection chooses its side by this normal. It undoes the copy's transform after the
    object's, so the fragment stage reads the transform buffer too. An ordinary object's code path stays as it is.
- **Mirrored copies:** a clump is drawn with the turned indices if exactly one of the object's matrix and the copies' transforms mirrors.

### The render world
```cpp
struct RenderPlacements {
  uint64_t id;
  uint64_t version;               /* of the list: rows, places, groups and clumps */
  uint64_t meshVersion;           /* of the groups' meshes, which materials and UV sets can change alone */
  Vector<float> rows;             /* 12 for each copy, clump after clump, relative to the clump's centre */
  Vector<uint32_t> places;        /* for each copy, its place in the block's list */
  Vector<Group> groups;           /* a key that lasts from version to version, a mesh, mirrored, and where its materials start */
  Vector<Clump> clumps;           /* a group, first, count, number in the group, centre (double3, with the list's origin), box, smallest copy */
};
/* RenderObject: */
uint64_t placements = 0;          /* a RenderPlacements' id */
int32_t placementMaterials = -1;  /* into RenderWorld::partMaterials: for each group, one for each part of its mesh; -1: `material` */
```
- Two objects with the same data block share the placements, and can have different materials.
- An object may have `mesh`, `placements` or both. `mesh` 0 is allowed only with placements.
  - **Every reader of `mesh` is changed or guarded in stage 1,** or it fails: the world's validation and the cut return an error today, and bounced light
    would read a null pointer (`bounced_light.cc`, `gather/scene.cc`, `gather/tree.cc`). The id table, `drawnObjects` and `frameOn` would leave the object out.
- **`forEachPlaced(world, object, fn)`** goes through all that an object draws: its mesh with its matrix, and each clump with the matrix of the
  object and the clump's centre. It is to placements what `forEachMaterial` is to parts, and what asks for an object's
  bounds, triangles or materials goes through one of the two.

### The extractor
- It asks `instanceOwner` as well as the block's geometry. The two are independent, and can be different blocks.
- **One `InstanceBuffers` for each block** reads and checks the list. Rows and clumps are made again only when the list has another version.
- **One mesh for each combination** of block type, prototype key and UV sets asked for, as coredcc's guide says. It is shared by all blocks.
  - The UV sets are those that any object with the block asks for, together. When a material or the active UV set changes them, the groups get other
    meshes and `meshVersion` changes, though the list hasn't.
  Its id comes from a counter of its own with bit 62 set, so it can't be a block's handle or one of the cut view's meshes.
- **Its parts follow the material numbers** and not the names, since two prototypes can share a mesh and call its numbers differently. A mesh
  with more than 256 numbers is drawn with one material, with a warning, as today.
- A prototype that can't be read leaves its copies out, and the others are drawn.

### Which copy is at a pixel
- The prepass with face numbers gets a fifth target, a 32-bit number: the copy's place in `rows` plus 1, or 0. (Built with its place in the
  buffer of all lists' transforms instead, section 14.)
- When the result is made, each (object, number) seen is turned into its key, as `faceAt`'s paths are. A key stays right when the list
  changes later. A place doesn't.
- **The outlines read this target too.** Without it, copies that touch in one plane, such as the boards of a fence, have no line between them.
- **`faceAt`** is "" on a copy. The faces of a generated object do have paths since forgedcc#108: their keys are
  `PLACEMENT/FACE`, the placed part and the face in it. What is missing to name them on a copy is in section 14.
- **`compareRenders`** compares keys, so a copy that moved in the list but not in space is no change.

## 4. The other parts of the renderer

| Part | What it does with copies |
|---|---|
| Bounds, framing, fitting the shadow maps | Go through the clumps' boxes |
| Warning about coarse point light shadows | Uses the size of the smallest copy |
| Outline and cavity | Work on depth, normals and face numbers, which copies have. Another copy counts as another object |
| Subsurface scattering | Its pass draws the clumps whose material scatters. Light stays within a copy |
| Accumulated frames, sheets, transparent background | Nothing new |
| Cut view | Copies wholly on one side are kept or left out. Each copy that the plane crosses is cut as an object of its own is today (stage 4) |
| Bounced light | Changed on 2026-12-26: copies share one ray tree for their mesh, in a [plan of its own](2026-12-26-copies-in-bounced-light.md) (stage 5) |

- **Until stage 4** the cut view left an object's copies out, and until stage 5 bounced light didn't see them. Both are built.

## 5. Limits
- **1,048,576 copies in a document's scene,** 48 MB of transforms. A list that several objects share counts once, and an object hidden for one render counts too (one hidden in the document doesn't, section 13). WebGPU allows a storage buffer 128 MiB by default. An object that goes over it
  isn't drawn, and a warning gives the numbers.
- **524,288 slots,** because the object buffer doubles its size and a slot has 176 bytes. A clump takes a slot for each part, so 4,096 clumps of a mesh
  with 256 parts would go over it, and the frame would fail. The renderer counts first, leaves the object out and warns.
- **The cut view cuts at most 4,096 copies.** With more in the plane, the copies are left out, with a warning.
- **WARP pays for each copy.** 4,000 copies take about half as long as 4,000 objects (130 against 276 ms), but 100,000 take 1.7 s. A forest needs
  a graphics card, and headless mode uses WARP by default.

## 6. Stages
Each is a pull request by a fresh builder agent. The owner merges.

1. **Built (2026-12-25). The renderer, with worlds made by hand:** placements, clumps, the cache, shaders, shadow maps, scattering, bounds, the slot limit, and every
   reader of an object's `mesh`.
   - forgedcc#100 (bounced light, stage 2) and forgedcc#101 (generated buildings) are merged, so nothing else has to come first.
2. **Built (2026-12-26). The extractor:** lists, prototypes, materials by name, warnings, `document.summary`, and a guide.
3. **Built (2026-12-26). `instanceAt`,** comparing renders, and outlines between touching copies. Light no longer scatters from copy to copy.
4. **Built (2026-12-26). The cut view.** `forgedcc-gi-planner` has no work in its files.
5. **Built (2026-12-26). Bounced light,** split off from stage 4 by the owner: [its plan](2026-12-26-copies-in-bounced-light.md) began with a prototype that was measured.

After stage 2, UberTopo's block for generated objects can give its wires, poles and trees through `RenderInstances`. That is
`forgedcc-procedural`'s work, and needs nothing more from here.

## 7. Tests
- **Copies against objects:** the same scene once with placements and once with an object for each copy. Color, depth and normals agree (last
  bits of floats excepted), on WARP and hardware. Turned, uneven, sheared, mirrored and flat transforms; a mirrored object with mirrored copies; two
  materials; a list origin 100 km away; 1, 256 and 257 copies.
- **Box projection** on turned copies against objects.
- **Flat copies** have no NaN in color or normals. Comparing with objects can't show it, because flat objects have NaN normals today.
- **A clump that changes from 256 to 200 copies** and back, in the main pass and the shadow maps.
- **The power line** of section 1, made by hand: uneven ground, mirrored copies, poles with three materials.
- **Shadows** of the sun and of point lights against the same scene of objects, also the positions in the maps.
- **What is written:** an unchanged frame writes nothing; a moved camera writes the slots and no transforms; a changed list writes the
  transforms and the meshes that are new, and no others.
- **Other output stays unchanged.** All 104 files of `forgedcc_render_dump` must be byte-for-byte identical on WARP and on hardware.
- **The extractor,** with a test block: two blocks that share a prototype, another active UV set, two objects whose materials ask for
  different UV sets of one block, a changed list, a bad list, a prototype whose
  fill fails, materials by every step of the rule.
- **`instanceAt`** against coredcc's `pick` at the same pixels.
- **The cut and bounced light** against the same scene of objects.

## 8. Speed limits
At 512². Other sessions build on this machine, and medians moved up to five times between runs. Each speed limit below therefore applies to the **best** of at least 60 frames,
with the old and new programs taking turns. A stage that misses one stops and reports. "Measured" is the pressure test's prototype.

| What | Limit | Measured |
|---|---|---|
| 4,000 ordinary boxes, WARP and RTX 5050 | At most 3% slower than before, by GPU timestamps too | Unclear: 7.93 and 7.91 ms, but 8.0 and 10.7 in the last set |
| 100,000 copies of a box, unchanged frame, RTX 5050 | 12 ms | 8.1 (median 12.7 and 21.5) |
| The same with the camera moved | At most 3 ms more | 8.8 |
| The same with a shadowed sun | 15 ms | 9.4 |
| Making the placements of 100,000 copies after a change | 50 ms | 27 |
| 4,000 copies on WARP | No slower than 4,000 objects | 118 against 162 ms |
| Power line, unchanged, RTX 5050 and WARP | No slower than the same scene as objects | 21 and 21 ms; 19 and 29 with the sun; WARP 192 and 419 (medians) |
| Power line, one pole moved, from the change to the picture, RTX 5050 | 50 ms, without UberTopo's own time | 21 (median, sun) |
| Power line, first picture, shaders ready, RTX 5050 | 200 ms, without UberTopo's own time | 43 to 58 |

## 9. What the plan depends on
What the pressure test found is in section 11.
1. `ObjectData.id.w` is used by nothing.
2. `SV_InstanceID` contains `firstInstance` on both adapters, also for large values, in bundles, with an instance count over 1.
3. Every shader that takes the slot from the instance index is in `mesh_interface.slang`, `mesh.slang`, `cast.slang` or `programs.cc`. Also
   `nodes.slang` needs the copy's transform.
4. The extra step in the vertex shader leaves ordinary objects' pictures the same byte for byte, and costs at most 3%.
5. Depths of the prepass and the main pass agree for copies, as both use `placeVertex`; the shadow maps' `castVertex` gives the same positions.
6. Bind group 2 can take a second storage buffer in both stages within WebGPU's default limits.
7. The faces prepass can take a fifth target within WebGPU's default limits (32 bytes a sample).
8. 48 bytes in float, relative to the clump's centre, are precise enough at any distance.
9. `GeometryBuffers::update(ctx, instances, prototype)` gives what `readMesh` needs: grouped indices, normals, face numbers, UV sets.
10. Meshes with bit 62 set in their id meet no other id.
11. Groups of casters work with clumps as casters, with the identity and the size limit of section 3.
12. 100,000 boxes in 391 draws take under 12 ms on an RTX 5050.

## 10. For the owner (both answered yes, 2026-12-25)
1. **Is one object the right answer for a whole list?** Hiding, comparing and the legend then work on the whole power line, and only `instanceAt`
   tells copies apart. I recommend it: with 100,000 rows in those lists nobody could read them.
2. **May the cut view and bounced light come last?** I recommend it. A power line is visible after stage 2, and neither is needed to look at it.

## 11. The pressure test (2026-12-25)
A fresh agent tried to prove draft 1 wrong. It built a throwaway prototype of the drawing on `42b6f8d`, before forgedcc#100, and read the rest, also on master after #100.

**Held**
- 1, 6, 7 and 10 (6 and 7 by counting WebGPU's limits), and 12 by its best times.
- 2: right for all 256 copies, directly and in bundles, with `firstInstance` up to 2³² − 256, on WARP and the RTX 5050.
- 5 for the passes from the camera: depths within 0.00013 of separate objects. The shadow maps' positions weren't compared.
- 9: normals, faces and grouped indices. UV sets weren't run.

**Broke, or needed a change**

| Claim | Finding | Change in draft 2 |
|---|---|---|
| 3 | Box projection was wrong on turned copies: 22,835 of 38,675 pixels differed | `objectNormal` undoes the copy's transform |
| 8 | Off by up to 0.16 mm at 1 km and 2 mm at 10 km | Transforms are relative to the clump's centre |
| 11 | Clumps by place encoded 101 bundles after one pole moved; clumps of distant copies filled groups alone (1,127 groups for 3,020 casters) | A clump's identity, and clumps limited in size |
| 4 | 84 of 104 dump files were the same on each adapter. The other 20 had nothing to compare with. The 3% wasn't settled | Stage 1 has to show both |

**Missing in draft 1**
- Objects without a mesh of their own make renders fail, and bounced light crash. Stage 1 now changes or guards every reader.
- One mesh for each group didn't allow for objects whose materials ask for different UV sets.
- Bundles kept an old instance count.
- Touching copies in one plane have no outline between them.
- Flat copies get NaN normals.
- Slots run out before copies do.
- Writing only the changed transforms needs code that keeps track of free ranges. Draft 2 writes them all.

**Not checked:** shadows of point lights, scattering and the cut view with copies; the fifth target in a real pass; a real extractor; UberTopo's
own times; mirrored copies and poles with three materials in the power line; the prototype on top of forgedcc#100. The changes of draft 2 weren't tested again,
so stage 1 begins with the tests of section 7 that cover them.

## 12. Stage 1, built (2026-12-25)

**Speed,** by `forgedcc_copies_times`: the best of 60 frames at 512² (20 for a moved pole and a first picture), in milliseconds

| What | Limit | Reached |
|---|---|---|
| 100,000 copies of a box, unchanged, RTX 5050 | 12 | 6.0 |
| The same with the camera moved | 3 more | 6.5, so 0.5 more |
| The same with a shadowed sun | 15 | 7.1 |
| Making the placements of 100,000 copies | 50 | 24.6 |
| 4,000 copies on WARP, camera moved | as 4,000 objects | 110 against 126; 173 against 244 with the sun |
| Power line, unchanged, RTX 5050 | as objects | 11.6 against 15.4; 14.0 against 19.3 with the sun |
| The same on WARP | as objects | 289 against 305; 535 against 622 with the sun |
| The same with whole poles in three materials, RTX 5050 | as objects | 14.3 against 17.2; 16.1 against 19.4 with the sun |
| One pole moved, RTX 5050 | 50 | 16.1; 17.7 with the sun |
| First picture, shaders ready, RTX 5050 | 200 | 33.4; 34.4 with the sun |

**4,000 ordinary boxes, at most 3% slower:** the old program, the new one and a copy of the old one took turns. GPU timestamps came from
a temporary change to both programs, which isn't committed. The copy shows how much of a difference is noise.
- **WARP,** best of 64 frames, on 3 cores, for the four cases (camera still or moved, with and without the sun):
  - For the whole frame, the new program differed from the old one by −0.4%, +0.5%, +2.2% and +0.2%. The copy of the old one differed by +0.2%, +0.4%, +3.0% and +0.7%.
  - GPU time: −0.1%, +0.5%, +2.3% and +0.7%. The copy: +0.4%, +0.6%, +2.7% and +0.9%.
  - An earlier run on a busier machine, without the copy, differed by −4 to +20% and settled nothing.
- **RTX 5050,** 120 frames: the plain best can't be used, because the card changes its clock between runs. The old program's first run had the full
  clock and no later one did. By that number the new program is 5 to 30% slower, and the copy of the old one 17 to 37%.
  - Among the frames at the clock that all three had most (88 to 120 each), the GPU times differ by at most 0.1%, and the best whole
    frames by −4.2 to +2.5% (the copy: −3.7 to +9.1%).

**Pictures**
- The 104 files of `forgedcc_render_dump` are the same byte for byte as on master `f3c096b`, on WARP and the RTX 5050.
- Copies agree with an object for each copy in every case of section 7, but for a few pixels on edges.

**What differs from draft 2**
- **A clump's limit is measured between the middles of its copies' boxes,** not around the boxes. With the boxes, large copies in a small list
  broke clumps up early. Groups of casters stay full: 3,197 casters in 201 groups for the power line.
- **A group has a key of its own,** which the caller keeps from version to version. A clump is found by it and its number.
- **Light scatters between copies of one object** that touch, as within one mesh, because the blur stops only at another id. Separate
  objects don't do that. Keeping copies apart would need a number for each copy at a pixel, which stage 3 brings. (Stage 3 stopped it.)
- **Transforms use a buffer only when a scene has copies.** Without any, the binding holds the object buffer, and nothing more is made.
- **The messages of bounced light and the cut view** are among the result's problems and warnings, until stage 4.

## 13. Stage 2, built (2026-12-26)

**Speed,** by `forgedcc_instances_times` on an RTX 5050: a block's list to a picture at 512² with a shadowed sun, best and median of 15, in milliseconds

| What | Limit | Reached |
|---|---|---|
| 100,000 copies of a box after a change: the list read and checked, and the placements made | 50 for the placements alone | 30.6 (35.4) |
| The same, to the picture | none | 44.3 (47.4) |
| The extract with an unchanged list of 100,000 | none | 0.003 (0.008) |
| Power line of 1,000 poles (8,996 copies of 3,000 meshes), one pole moved, to the picture | 50 | 22.4 (30.5); the extract 4.1 (5.4) |
| The same, first picture, shaders ready | 200 | 74.5 (78.6); the extract 30.2 (31.6) |
| The extract with the unchanged power line | none | 0.28 (0.45) |

- With whole poles in three materials: 21.2 for a moved pole and 66.8 for the first picture.
- **Scenes without copies are as fast as before:** `forgedcc_render_times 4000 hardware 512 --repeat 40`, the old and the new program in turns, 5 runs each.
  The best whole frame was 27.7 to 31.0 ms before and 27.4 to 31.8 ms now (one run of the new program had 14.5, at a higher GPU clock).
- **All 104 files that `forgedcc_render_dump` writes on this branch** match, byte for byte, those from master `b58b744`, on both WARP and the RTX 5050.

**Pictures:** five copies, turned, mirrored, scaled and one with a material of its own, against an object for each. No pixel's color, depth or
normal differs by more than the tests allow, on WARP and the RTX 5050.

**What differs from draft 2**
- **UV sets that nobody asks for any more are kept** until the list or the wanted sets change, so that hiding an object reads nothing again.
- **The face numbers of a copy count down from the largest one.** A copy has the id of its object, and an object can have a mesh of its own too. With
  numbers from 0, `faceAt` would name a face of that mesh.
- **The extractor checks the limit of 1,048,576 copies first,** and its warning names the objects. The renderer's own check stays, for the slots
  and for worlds made by hand.
- **Only objects hidden for one render count towards that limit** (`hide` and `isolate`). An object that is hidden in the document doesn't: its list isn't
  read at all, as its mesh isn't. So hiding objects in the document helps against the limit.
- **A mesh that can't be read is asked for again** only when a list with it changes, since the block could fail for each frame otherwise.
- **An object whose own mesh can't be read isn't drawn,** and its copies aren't either. If the list is wrong, the object's own mesh is still drawn.
- **`objectMaterials` knows the names in lists,** and says how many copies an object has. `document.summary` shows that as `instances`.

**Not tested:** `instances` in `document.summary` from the headless mode, because no kit that it can load has a block with copies. The C++ part, which gives the
number, is tested.

### For UberTopo's session: what `RenderInstances` needs for generated objects
- **Nothing has to change in forgedcc.** A block type that registers `RenderInstances` is drawn. coredcc's
  [render-instances.md](https://github.com/joeedh/coredcc/blob/master/docs/render-instances.md) is the guide.
- **A prototype's key has to stand for the mesh with its material numbers,** and nothing else may have it, in any block of the type. forgedcc keeps
  one mesh for a key, and doesn't read it again when only the list changes. A hash of what the mesh is made from is right.
- **`instancesVersion` has to change with the list,** and should stay the same when only the block's own mesh changes. Making the list
  again costs far more than asking for its version.
- **Material names** are looked up like those of the block's own mesh (`materialNames`), so `brick` can mean the same in both.
- **Keep the keys of copies and prototypes from version to version.** Prototype keys decide what is written to the GPU again.
  `instanceAt` shows the copies' keys.
- **Copies are in bounced light since stage 5** (2026-12-26). So poles can move from the block's own mesh into the list without disappearing there.
- **`faceAt` is "" on copies,** also where `pickKey` gives a face. Section 14 says what it needs.

## 14. Stage 3, built (2026-12-26)

**What the fifth target costs scenes without copies: nothing that can be measured.** A temporary switch, which isn't committed, let one program draw blocks of 13
frames with four and with five targets in turns, so both had the same GPU clock. The first 3 frames of a block weren't counted. For each of 40 pairs of blocks, the median frame time with
five targets was divided by the median with four. The table gives those ratios:

| Scene | Lower quartile | Median | Upper quartile |
|---|---|---|---|
| 4,000 boxes at 512², faces, RTX 5050 | 0.912 | 0.998 | 1.082 |
| 4,000 boxes at 512², outlines, RTX 5050 | 0.945 | 0.990 | 1.036 |
| 100 boxes at 1024², faces, RTX 5050 | 0.921 | 0.998 | 1.041 |
| 1,000 boxes at 512², faces, WARP | 0.991 | 1.007 | 1.030 |
| 100 boxes at 1024², faces, WARP | 0.957 | 0.995 | 1.049 |

- So the target is always there, and a scene without copies doesn't need a version of the pass of its own.
- **Running the old and the new program in turns** can't measure the cost of the fifth target. Best times on the RTX 5050 differed by −19 to +27% from one case to the next, because the card changes its clock.
  Over 8 rounds of 200 frames, the medians of the best times differed by −1.7% (100 boxes, faces) and +1.5% (4,000 boxes, outlines).

**Section 8's limits still hold.** The best times of the old and the new program at 512² on the RTX 5050, in milliseconds. One run of each, and the card's clock was lower
than for section 12. WARP was measured with the new program only:

| What | Limit | Before | Now |
|---|---|---|---|
| 100,000 copies, unchanged | 12 | 7.7 | 8.0 |
| The same with the camera moved | 3 more | 7.5 | 7.9 |
| The same with a shadowed sun | 15 | 8.2 | 8.5 |
| Making the placements of 100,000 copies | 50 | 26.7 | 25.4 |
| Power line, unchanged; as objects | as objects | 12.0; 16.0 | 12.0; 15.4 |
| The same with a shadowed sun | as objects | 13.7; 20.4 | 14.4; 19.6 |
| One pole moved, with a shadowed sun | 50 | 17.8 | 19.5 |
| First picture, with a shadowed sun | 200 | 41.5 | 41.7 |
| 4,000 copies on WARP, unchanged; as objects | as objects | | 108; 130 |
| The same with a shadowed sun | as objects | | 168; 235 |
| Power line on WARP, unchanged; as objects (best of 24) | as objects | | 294; 340 |
| The same with a shadowed sun | as objects | | 471; 546 |

- **Turning the copies at the pixels into keys** takes 25 ms for a picture that shows 100,000 different copies, 0.25 µs a copy. That happens only with `faces`.
- 4,000 ordinary boxes without faces, lines or scattering run the same passes and shaders as before.
- **All 104 files that `forgedcc_render_dump` writes after stage 3** match, byte for byte, those from master `9fa248f`, on both WARP and the RTX 5050.

**Tested,** on WARP and the RTX 5050 (`ctest -R which_copy`)
- **`instanceAt` against coredcc's `pick`** at 10,800 pixels of two objects that share a list and a mesh of their own: the object and the key agree at each one, and
  the face number at all but one, which is on an edge. The copies are turned, mirrored and scaled.
- A sheet's tiles have the keys of the views rendered alone. A result keeps its keys when the list is reordered or emptied.
- **`compareRenders`:** another order of the list is no change, and another key changes exactly that copy's pixels.
- **A fence of touching boards** against an object for each board: no pixel differs with outlines, with cavity or with scattering.

**What differs from draft 2**
- **For a copy, the prepass writes the copy's row in the scene's buffer of transforms to the pixel,** instead of the copy's place in the object's list. The shader already has the row, and
  copies in different lists get different rows. `FrameOutputs::copyRows` says which rows are whose, and the CPU makes the place and the key from it.
- **The renderer reads those numbers back from the GPU only when the scene has copies.**
- **Cavity and scattering need the prepass with face numbers when the scene has copies,** so that they can tell copies apart.
- **Light doesn't scatter between copies any more.** The blur skips samples on another copy. That is one more texture read a sample.

**Not tested:** `instanceAt` from a script on a copy, since no kit that the headless mode can load has a block with copies. A script's result has the method, and it gives "" on
an ordinary object (`forgedcc_smoke`).

### What `faceAt` on a copy needs
`faceAt` stays "" on copies. forgedcc knows the copy and the number of its mesh's face at each pixel. It can't turn them into a pointer for any block, because a
block's own code names its faces: `pickKey` calls `ubertopo::dcc::generated_hit_ref`, which knows only `ubertopo.Generated`.
- **In coredcc:** an optional capability of a block that turns a hit (a domain, an element, an instance and the version it was seen in) into a
  `StableRef`. `pick`, `pickKey` and `faceAt` could then name a face of any block in one way.
- **In UberTopo:** `Generated` has to give `RenderInstances` (stage 5 of its plan) and that capability.
  - An instance has to be the place in `PlacedMesh::placements`, or the block has to know which placement it stands for.
  - The prototype's face numbers have to be the rows that `generated_hit_ref` takes as its element.
- **In forgedcc, after that:** `nameFaces` names each pair of a copy and a face that a picture shows. The face's number is `kMaxFaceNumber` less the number at the pixel.

### For stage 4: the cut view
Built since: [Copies in the cut view](2026-12-26-copies-in-the-cut-view.md).
- **A copy that is cut needs its number too.** If its cut mesh is drawn as an ordinary object, `ObjectData.id.w` is 0. Then `instanceAt` is "", and
  outlines and scattering no longer tell it from its neighbours. Drawing it as a list of one copy keeps the number.
- **The filled face of a cut copy** needs the number as well, or touching boards have no line between them on the cut.
- **A list that the cut makes** needs a way back to the block's list. `CopyKeys` (`host/render/document.cc`) looks a key up by `RenderPlacements::id`, which is the block's
  handle, and by `places`, the place in the block's list.
- **`compareRenders` already compares the copy and the cut together** (`surfaceCodes`).
- **Bounced light** (stage 5) doesn't read the new target. It gathers from the world after the cut, so copies that a cut leaves out have to be gone from the
  world, and a list that the cut shortens needs an id or a version of its own.
- **The test block** (`tests/render/instances/copies_block.h`) can be picked now, so a cut can be checked against `pick` on the side that is kept.
