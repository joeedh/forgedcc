# Drawing through coredcc's render geometry

**Built 2026-12-21** ("Outcome" at the end), from draft 2, which followed a pressure test (below) and which the owner approved.
Checked against forgedcc's master after #45, UberTopo `53fdbeb` and coredcc `d4f718a`.

## What it is
The extractor (`source/forgedcc/render/extract/`) turns a document's scene into the render world. Today it reads
UberTopo's complexes with code of its own, `complex_source.cc`, which was meant to be temporary. UberTopo's complex is now a
source of coredcc's `RenderGeometry` (`dcc/complex_render.h`), so the extractor can ask any data block for its triangles.

**What it gives**
- Any data block with render geometry is drawn, not only complexes.
- One triangulation is shared by drawing, picking and the unwrap command. Today the extractor makes its own on each build.
- Faces with a surface (terrain) are shaded smoothly inside. The owner approved that.

**Not in it**
- **Objects that carry their own geometry,** which are the script object types. They are skipped, as now. Drawing them calls a
  script in the middle of a render, where it can throw or start another render. That needs a plan of its own. Data blocks are
  native code only: coredcc has no way for a script to make one.
- The active UV set (`uv` with no name). It is easy after this, but it changes what a node means, so it is asked for apart.
- Partial updates. UberTopo has no `changes` yet, so each new version is read whole, as now.
- Finer tessellation of curved faces.
- Colors or tangents from the block.

## What changes for a user
| What | Now | After |
|---|---|---|
| Boxes and flat-faced solids | | The same picture |
| A face with a surface | One normal | Smooth inside, an edge at its border. With outlines on it is still mostly black ("Known limits") |
| Data too large, or with a position past a float's range | The render fails | Its objects are left out, with a warning naming them, in every render |
| `hide`, `isolate` or `frameOn` naming an object that couldn't be drawn | | Accepted. `frameOn` says it has nothing to frame |
| Another kind of data block that gives render geometry | Skipped | Drawn |
| UV warnings, face paths, the cut view's spaces | | The same |

## Design

### Reading a mesh
- **Which block:** the object's data (`ObjectEval::data`), if it has the capability. `coredcc::geometryOwner` isn't used: it also
  names objects, and it reads each object's transform again.
- **When:** the capability's `version()` is compared with the one last read, with `!=`, as now. It is a `double`.
- **How:** one `GeometryBuffers`, made for the call and dropped after it, asked for `normal`, `face` and `uv:<name>` for each
  set wanted. It is filled before the world or the extractor's own tables are touched, then copied to the `RenderMesh`.
  - A copy costs time and, for a moment, memory for a second mesh. Keeping buffers for every mesh would double the memory for
    good, and helps only once a block says what changed.
- **Normals are made unit length in the copy.** `GeometryBuffers` lets a squared length be off by 2e-4, and
  `RenderMesh::validate()` allows 1e-4, so without this one block could fail the whole render.
- **`mesh->computeBounds()` is still called,** as now.
- If reading a data block's triangles fails, the render leaves out the objects that use the data and counts them as skipped.
  - The warning names up to 8 of them. It is kept with the mesh's entry and repeated in every render until the version changes.
  - An error that was pending in the runtime before the call isn't the block's: the render fails with it and remembers nothing.
- By default, WebGPU limits a buffer to 256 MiB (about 22 million vertices), while coredcc allows larger arrays. An array
  over that limit is a failure like the others. Today nothing checks it.

### What coredcc has no place for
A new file, `extract/complex_facts.{h,cc}`, holds what only a complex can say. Each function gives nothing for another block.

| Function | From | For |
|---|---|---|
| `faceRef(lib, block, version, number)` | `render_face_ref` | A face's path. Null if the block's version has moved |
| `readSpaces(lib, block, mesh)` | `render_spaces` | `sides`, `spaces` and `spacesLost` |
| `uvCounts(lib, block, set)` | `render_report`, `uv::layouts` | The warnings on UV sets |

- **Sides are per face there and per vertex here:** each vertex takes its face's two, looked up by its number.
- **Faces without a number have no sides.** `RenderWorld::validate()` refuses a side that isn't in `spaces`, so a mesh with such
  a face counts as `spacesLost`. That takes more than 16.7 million faces, whose vertices are past the GPU's limit anyway.
- **UV counts are read only when a mesh is built,** once for each set, and kept as warnings, as now.
- **For a block that isn't a complex,** a UV set it lacks is seen by `attributeSource`, and the warning says so without a list of
  names. A block with no vertices gets no such warning, since then nothing is ever `Given`.
- **The warning on faces without a number** counts the faces with −1 in the mesh, so it doesn't depend on UV sets.

### What goes
`complex_source.cc`, the class `GeometrySource`, and `BuildCounts`. `Extractor::faceRef` keeps its signature.

## A bug to fix first: the cut view can show an old shape
Found by the pressure test, by reading. The extractor numbers a mesh's versions from 1 again after no object has used it for a
render, and the cut view keeps closed parts by mesh and version.
- **Sequence:** render an object with a cut; hide it; render without a cut; edit it; show it; render with a cut. Version 1 is
  found again, so the filled face has the old shape.
- **Fix:** one counter for all of an extractor's meshes, so a version never comes back. Its own commit, with a test of that
  sequence that fails without it.

## Known limits
- **Outlines on a coarse curved face.** The line pass takes the tilt of smooth normals for a step in depth. The pressure test
  worked its formula through on a bumpy grid: 39% to 99% of the pixels are lines, against 98% to 100% today. The preset "inspect"
  turns outlines on. No forgedcc command makes such a face yet, so the fix is left for when one does.
  **Fixed (2026-12-28)** by [the line rule for bent meshes](2026-12-28-shading-bent-meshes/outcome.md#stage-1-the-line-rule).
- **Memory:** each complex keeps its triangle cache, of at least 84 KiB. 1,000 boxes take about 84 MB more, on about 950 MB.
  10,000 would take 840 MB more. Smaller first pages are UberTopo's to make ("For ubertopo-1").

## Tests
- **The old and new readers against each other,** in the first commit, where both exist. This is the main check, because eight of
  the dump's ten scenes never pass through the extractor and the other two hold only boxes.
  - Models: prisms, a cylinder, an open L, the holed and curved UV sheets, dirty regions, a complex with a deleted face, one far
    from its origin.
  - Vertices, indices, face numbers, UVs, sides, spaces and warnings are equal; normals agree to 1e-6.
- **The existing ones** in `test_extract.cc`, `test_extract_uvs.cc`, the cut view and the script suites, unchanged except where
  they name what goes.
- **New, without a GPU:**
  - a face with a surface: unit normals that differ inside it, and the same mesh cut;
  - a test data block, registered through a kit, that shares vertices and gives no `face`: drawn, numbered −1, no path, no spaces;
  - normals of length 1.00007, given by the block and computed by coredcc;
  - a block whose fill fails, used by two objects: one warning in each render, a complex after it still drawn, and drawn again
    once it is mended. The same in a sheet, and with `hide`, `isolate` and `frameOn` naming the object;
  - an array past the GPU's limit, through the function that checks the size;
  - a face path asked for after an edit is null;
  - undo and redo, a UV edit alone, and a render at each step of an open drag, build again.
- **Pictures:** the dump's 62 files, on WARP and hardware, and the three unwrapped shapes. A difference is looked at and stated.
- **Speed:** extracting and rebuilding after an edit, before and after, for 1,000 boxes and for one complex of 10,000 faces.
  Slower by more than 10% stops the work until it is understood.
- **Memory:** the peak for 1,000 boxes. More than 100 MB over today stops the work.
- The full local run waits for the next UberTopo pin, as the owner decided on 2026-12-21. The tests above and the render, cut
  and script suites run before the PR.

## Stages
One PR, in commits: the cut view's bug; the new reader beside the old one, compared by a test; the switch, and failures as
warnings; the old reader and the comparison removed, with what it compared kept as tests of the new one; docs.

## For ubertopo-1
Sent on 2026-12-21. Not needed for this.
- **Smaller first pages in `TessCache`** for small complexes: a box takes a 64 KiB page and a table page of about 20 KiB.
- **Edits are slow on a face with many sides:** see "Outcome".

## Pressure test
A fresh agent, 2026-12-21, on draft 1. It read the code, ran single existing tests and worked the line shader's formula through.
I checked the tolerances, the name lookup and the page size in the code. The rest is as it reported.

| Fault in draft 1 | Now |
|---|---|
| `GeometryBuffers` allows normals that `RenderMesh::validate()` refuses, so one block could fail the render | made unit length in the copy |
| A script's error in `version()` would block later meshes, and be remembered against a healthy one | no script geometry; a pending error isn't remembered |
| A script's `fill` could start another render inside the extractor | no script geometry; filled before the tables are touched |
| Hiding the object a warning names failed the render | such names are accepted |
| "Too large is left out" ignored the GPU's own limit | checked |
| Outlines stay black on a coarse curved face | a known limit |
| The dump hardly tests the extractor | old and new readers compared |
| No limit on memory, about 84 MB more for 1,000 boxes | a limit, and a request to UberTopo |
| The unnumbered-face warning was lost; an empty block got a false UV warning | both fixed above |

**Survived:** the vertices and their order for complexes; versions that never come back, for complexes; `tess()` during a render
or a drag (by reading); the cut view with varying normals; the cost of `render_report`; UV set names with a colon; two documents
on one renderer.

The pressure test did not check anything of the new code, its times, AO on coarse smooth faces, or what Dawn does after refusing a buffer.

## Outcome
Built on 2026-12-21, on UberTopo `40f74ca`.

- **Old and new readers:** before the old reader was removed, both gave equal results on 13 shapes and states.
- **Pictures:** WARP and hardware produce the same 62 files from the dump. The script suites' 9 files, with the unwrapped shapes, also match.
- **Tests:** the 187 that use the extractor pass on the final code. The other render, cut and GPU tests passed on the build before
  the last two fixes, which touch only the extractor. The full local run was on the pin, before this change.
- **After the pins moved** to UberTopo `662d1ba` and coredcc `868c6cf`, 218 of 218 affected tests pass: the extractor, cut view,
  scene, network, image and smoke tests. The full suite was not run on them locally.
- Without the fix, `cut_view_hidden_edit` finds the area 1.125 where 0.5625 is right, which confirms the cut view's bug.

**Times,** in ms. For the boxes, the medians of 15 runs of each version in turn. For the quads, the medians of 8.

| | Old reader | New reader |
|---|---|---|
| 1,000 boxes, a new extractor | 20.3 | 17.9 |
| 1,000 boxes, nothing changed | 3.5 | 3.2 |
| 1,000 boxes, after 50 were edited | 4.9 | 4.5 |
| 10,000 quads, a new extractor | 14.5 | 6.0 |
| 10,000 quads, after an edit | 11.8 | 6.5 |

- The first version looked 13% to 28% slower on repeated extracts, in 8 runs. It asked coredcc for the capability twice for each
  object; now it asks once.
- **Memory:** a peak of 971 MB before and 972 MB after, for 1,000 boxes (`forgedcc_render_times 1000 warp 256`, one run each). The
  84 MB expected didn't show in the peak. Why wasn't looked into.

**Found on the way**
- **UberTopo's `complex_block` and `render_face_ref` don't check a block's type.** Another kind of block was read as a complex, and
  crashed. `complex_facts.cc` checked the type first (`complexOf`) until UberTopo's `0c1de7d` was pinned, which checks it itself.
- **Editing a complex that has a face with many sides is slow.** Setting a side face's `weight` on a cylinder took 0.4 s with
  1,000 sides and 35 s with 9,998. Extracting the second took 0.2 s.
  - Fixed in UberTopo `42bcb42`, pinned with `0c1de7d`: 35 ms for the first edit with 9,998 sides, 0.1 to 0.3 ms for the next.
