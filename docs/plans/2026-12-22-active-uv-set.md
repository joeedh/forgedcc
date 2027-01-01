# The active UV set

Item 1 of [the open items](2026-12-22-open-items.md). The owner approved starting it on 2026-12-22. A UV Map node with no
set name, and an Image Texture node that projects `FLAT` with nothing linked to Vector, read the model's active UV set.
Today both are refused with a message that says to name a set.

## What it gives
- **A material made for one model works on another** whose set has another name. That model's own active set is used.
- **It matches what users know from Blender:** the UV Map node's empty set, and an unlinked Vector, mean the active
  set there too.
- **Changing the active set changes the picture without a compile:** `<data>.activeAttributes.uvSet`, or
  `core.attribute.setActive`, both with undo.

## What exists
- **coredcc keeps the name per data block:** `activeAttribute(lib, block, GeometryRole::Uv)`, saved, undone and
  reachable by path (`docs/render-geometry.md` in coredcc, "Active attributes"). Changing it doesn't move the block's
  version.
- **UberTopo keeps the active name in step** when a layout is renamed or deleted (`complex_layouts.h`).
  `ubertopo.complex.unwrap` doesn't make the set it creates active.
- **forgedcc's flow of set names:**
  - The compiler numbers the names that UV Map nodes give (`network/layout.cc`, `layOutUvMap`) into
    `CompiledNetwork::uvSets`, and the program reads set `i` through its own variable.
  - The extractor gathers, for each data block, the names its objects' materials ask for (`Asked::names`), and
    `readMesh` reads `uv:<name>` for each.
  - The cache binds a program's set `i` to the mesh's set of the same name (`cache.cc`).

## The design
- **The active set is the empty name.** A UV Map whose `set` is empty, and an unlinked `FLAT`, put `""` in
  `CompiledNetwork::uvSets`. After that, the program treats `""` like any named set. A set can't be named `""` today,
  since an empty name is refused, so nothing collides.
  - **A UV Map:** `layOutUvMap` drops its refusal.
  - **An unlinked `FLAT`:** it is refused in the emitter (`image()`), which doesn't see the set list. So `layOut` also
    looks at Image Texture nodes that project `FLAT`, have an image, and have Vector unlinked. It numbers `""` for
    each and keeps the index in a new `Layout::imageUvAt`, which `image()` reads. A node without an image draws
    magenta and asks for no set.
  - **The limit of four sets** (`kMaxUvSets`) counts `""` separately from the named sets, even when `""` resolves to
    one of those names for a mesh. The limit is a program's, and a program is shared by meshes with different active sets.
- **A mesh that is asked for `""` carries a set named `""`** holding the UVs of its block's active set. Its objects'
  programs bind to it by name, as to any set. Meshes with different active sets can share one program.
- **The extractor resolves the name** for each data block whose mesh has `""`, whether a material asks for it this
  frame or the mesh kept it from an earlier one (`kKeptUvSets`):
  - It calls `activeAttribute(lib, data, Uv)` each frame, and keeps the answer in the mesh's entry
    (`MeshEntry::active`). Every read whose sets include `""` stores the answer.
  - **An answer that differs from the kept one reads the mesh again,** with a new version. The block's version
    doesn't move when the active set changes, so this comparison is what notices it (coredcc's guide, "What a
    renderer does with them"). It comes before the shortcut for an unchanged version, and after the one for a block
    that failed, since a failure doesn't depend on UVs.
  - **Each set name resolves to a layout name** once, before reading. `""` becomes the active name, or, with none,
    the bare role `uv`, which only a block with one unnamed set answers. A complex, whose sets all have names, doesn't.
    The resolved names go both to `GeometryBuffers` (`uv:<name>`) and to `readFaceFacts`, whose counts of faces
    without UVs need a layout's name, not `""`.
  - **When two of the asked-for or kept sets resolve to the same name,** that name is read only once, because
    `GeometryBuffers::init` refuses a duplicate name. A map from each set to its attribute then fills both sets. This also covers an active name with a
    colon, which coredcc allows.
- **Warnings,** as the named sets' are, kept with the mesh:
  - No active set: "'Box' has no active UV set, so images placed by it show one color. Set its data's
    activeAttributes.uvSet, or name a set in the UV Map node." A complex adds "It has 'UVMap'."
  - An active name the block doesn't have: "'Box''s active UV set 'old' doesn't exist, so images placed by it show one
    color." A complex adds the names it has. Other blocks don't list their sets (`readUvNames`).
  - Faces without UVs, or curved ones, in the active set: the named set's warnings, with "its active UV set ('UVMap')"
    in place of "the set 'UVMap'".
  - A set asked for both ways gets its warnings once, under its name.
- **The node:**
  - The `set` param's description becomes "The name of one of the model's UV sets. Empty: its active set."
  - The Image Texture's Vector input says "Unlinked: with Box the surface's Object Position, with Flat the active UV
    set."
  - The two refusals go. `render.shader.uvMap`'s outputs are unchanged.
- **Saved files:** a document whose network has an empty UV Map, or an unlinked `FLAT`, drew its material's own fields,
  with a note, because the network was refused. It now draws the texture. No other saved picture changes.

## For ubertopo-1
- **Proposal:** `ubertopo.complex.unwrap` makes the layout it creates active when the block has no active set, as
  Blender does with a model's first UV map. It runs `core.attribute.setActive` as a sub-command, in the same undo step.
- Without it, a script sets the name itself after unwrapping, and the first picture of an unwrapped model with an empty
  UV Map shows the warning. This plan doesn't wait for the proposal.

## Not in it
- **Script objects:** an object type that carries its own geometry is skipped by the renderer (open item 2).
- **The active color set and normal set:** no node reads them.
- **Tangents:** no node reads them yet.

## Tests
On WARP and the hardware adapter where a GPU is used.

| Case | Expected |
|---|---|
| A UV Map with an empty set, and an unlinked `FLAT` | compile, with `""` among the sets; no note |
| A model with two sets, `A` active | the picture is byte for byte that of a UV Map naming `A` |
| `setActive` to `B` | the picture is that of naming `B`; one mesh read, no program compiled; undo gives `A`'s picture again |
| No active set on a complex | one color, and the warning naming the sets it has |
| An active name the block lacks | one color, and its warning |
| A material reading `""` and `A`, `A` active | both sets equal; the mesh read once |
| Two objects of one data block, and two blocks with different active sets under one material | each shows its own block's set; one program |
| An unchanged frame | no mesh read, no bytes written |
| A `FLAT` node without an image | no set asked for, no warning |
| A material reads `""`, then only `A` (`""` kept), the active set moves to `B`, then the material reads `""` again | `B`'s UVs, not the kept ones |
| A kept `A` and `""` asked for with `A` active | read once; no refusal from `GeometryBuffers` |
| Faces without UVs in the active set | the warning, naming the active set |
| `test_extract_uvs.cc`'s check of the old refusal | changed to the new meaning |
| Renaming the active layout (`ubertopo.complex.renameLayout`) | the active name follows; the picture is unchanged; one mesh read |
| The script suite | `uv.test.ts` draws an unwrapped model through an empty UV Map after setting `activeAttributes.uvSet` |

## Pressure test
A fresh subagent tried to falsify draft 1 by reading the code (2026-12-22).

**Held:**
- `""` travels through the caches as a name. Programs match by text and set count, not set names. Draw lists bind
  sets by name. A UV buffer whose mesh version moves is rewritten in place, and the bundles' signatures don't hash
  the version, so no bundle is encoded again.
- The block's version doesn't move with its active name. The host extracts on every render, so the comparison runs
  each frame.
- A complex doesn't answer a bare `uv`. A layout's rename or delete keeps the active name in step, and moves the
  block's version.
- A mesh's vertex count doesn't depend on which sets are read.

**Broke, and changed above:**

| Fault in draft 1 | Now |
|---|---|
| An unlinked `FLAT` is refused in the emitter, which doesn't see the set list | `layOut` numbers its `""`; `Layout::imageUvAt` |
| `readFaceFacts` given `""` finds no layout, so the active set's face warnings never fire | names are resolved first and passed to both readers |
| A kept `""` goes stale when the active set changes while no material asks for it | the comparison covers kept sets too |
| A kept name equal to the active one makes `GeometryBuffers::init` refuse the name twice | resolved names are deduplicated over asked and kept sets |
| A set asked for both ways warned twice | once, under its name |
| "It has 'UVMap'" for any block | only a complex lists its sets |
| "No saved picture changes" | documents with an empty UV Map now draw the texture they were refused |
| The Vector input's description left out | changed too |
| `kMaxUvSets` and `""` | `""` counts apart, documented |

## Outcome
Built on 2026-12-22, branch `active-uv-set`.
- **Tests:** 19 extraction and mesh-reading tests, 57 network tests on WARP and the RTX 5050, and the 20 script tests pass.
  - `render_extract_uvs_active` covers none active, a change and its undo and redo, a kept `""` going stale, a set asked
    for both ways, the rename, a missing name, and faces without UVs.
  - `nodes_uv_image` draws an unlinked `FLAT`: with `A` active, byte for byte the picture of a UV Map naming `A`;
    then `B`, and undo.
  - `uv.test.ts` sets `activeAttributes.uvSet` by script.
- **Planted and caught:** an extractor that never compares the active name failed 6 checks of `render_extract_uvs_active`.
- **Found while building:**
  - A block's reference text (`@block(...)`) doesn't start a datapath, so a script reaches the name through the object:
    `scene.objects[0].data.activeAttributes.uvSet`.
  - Two unwraps of one model with the same padding pack the same, so the script test unwraps its second set with other
    gaps.
- The full suite and the MSVC build were not run locally. Until 2027-01-05, CI covers the MSVC build.
