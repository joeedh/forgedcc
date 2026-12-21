# Drawing through coredcc's render geometry

**Draft 1 of 2026-12-21.** Not pressure-tested yet, and not approved. The owner asked for this plan on 2026-12-21.
Checked against forgedcc's master after #45, UberTopo `53fdbeb` and coredcc `d4f718a`.

## What it is
The extractor (`source/forgedcc/render/extract/`) turns a document's scene into the render world. Today it reads
UberTopo's complexes with code of its own, `complex_source.cc`, which was meant to be temporary. UberTopo's complex is now a
source of coredcc's `RenderGeometry` (`dcc/complex_render.h`), so the extractor can ask any block for its triangles.

**What it gives**
- Any block or object with render geometry is drawn, not only complexes.
- One triangulation is shared by drawing, picking and the unwrap command. Today the extractor makes its own on each build.
- Faces with a surface (terrain) are shaded smoothly inside. The owner approved that.

**Not in it**
- The active UV set (`uv` with no name). It is easy after this, but it changes what a node means, so it is asked for apart.
- Partial updates. UberTopo has no `changes` yet, so each new version is read whole, as now.
- Finer tessellation of curved faces.
- Colors or tangents from the block.

## What changes for a user
| What | Now | After |
|---|---|---|
| Boxes and flat-faced solids | | The same picture |
| A face with a surface | One normal | Smooth inside, an edge at its border |
| A block too large to draw, or with a position past a float's range | The render fails | The object is left out, with a warning naming it, in every render |
| An object of another type that gives render geometry | Skipped | Drawn |
| UV warnings, face paths, the cut view's spaces | | The same |

## Design

### Reading a mesh
- **Which block:** `coredcc::geometryOwner(lib, object)`: the object's data if it gives geometry, else the object itself. The
  mesh is known by that block, so objects that share data still share a mesh.
- **When:** the capability's `version()` is compared with the one last read, with `!=`, as now. `version()` is a `double`.
- **How:** one `GeometryBuffers`, made for the call and dropped after it, asked for `normal`, `face` and `uv:<name>` for each
  set wanted. Its arrays are then copied to the `RenderMesh`.
  - A copy costs time and, for a moment, memory for a second mesh. Keeping buffers for every mesh would double the memory for
    good, and helps only once a block says what changed.
- **`GeometryBuffers::update` leaves true** what `RenderMesh::validate()` asks for: finite values, unit normals, indices in
  range, whole face numbers.
- **A failed update** empties the mesh. Its objects are left out and counted as skipped, and the warning is kept with the mesh
  and repeated until the version changes.

### What coredcc has no place for
A new file, `extract/complex_facts.{h,cc}`, holds what only a complex can say. Each function gives nothing for another block.

| Function | From | For |
|---|---|---|
| `faceRef(lib, block, version, number)` | `render_face_ref` | A face's path. Null if the block's version has moved |
| `readSpaces(lib, block, mesh)` | `render_spaces` | `sides`, `spaces` and `spacesLost` |
| `uvCounts(lib, block, set)` | `render_report`, `uv::layouts` | The warnings on UV sets |

- **Sides are per face there and per vertex here:** each vertex takes its face's two, looked up by its number.
- **Faces without a number have no sides.** `RenderWorld::validate()` refuses a side that isn't in `spaces`, so a mesh with such
  a face counts as `spacesLost`. That takes more than 16.7 million faces.
- **UV counts are read only when a mesh is built,** once for each set, and kept as warnings, as now.
- **For a block that isn't a complex,** a UV set it lacks is seen by `attributeSource`, and the warning says so without a list of
  names.

### What goes
`complex_source.cc`, the class `GeometrySource`, and `BuildCounts`. `Extractor::faceRef` keeps its signature.

## Tests
- **The existing ones** in `test_extract.cc`, `test_extract_uvs.cc`, the cut view and the script suites, unchanged except where
  they name what goes.
- **New, without a GPU:**
  - a complex's mesh against a triangulation the test makes itself, face by face;
  - a curved face with a surface: unit normals that differ inside it, and the same mesh cut;
  - a test block type that gives geometry with shared vertices and no `face`: drawn, numbered −1, no path, no spaces;
  - an object type that carries its own geometry;
  - a block whose fill fails: a warning in each render, the other objects drawn, and drawn again once it is mended;
  - a face path asked for after an edit is null;
  - undo and redo, and a UV edit alone, build again.
- **Pictures:** the render dump's 62 files, on WARP and hardware. Expected the same. If normals differ in the last bit, the
  difference is looked at and stated, not just accepted.
- **Speed:** the time to extract and to rebuild after an edit, before and after, for 1,000 boxes and for one complex of 10,000
  faces. Slower by more than 10% stops the work until it is understood.
- **Memory:** the peak for 1,000 boxes. The complexes now keep their triangle caches, which today only picking makes.
- The full local run waits for the next UberTopo pin, as the owner decided on 2026-12-21. The tests above and the render, cut
  and script suites run before the PR.

## Stages
One PR, in commits: `complex_facts` beside the old source, compared by a test; the switch; the old source removed; docs.

## Claims to try to break
1. The new mesh has the same vertices, in the same order, as `complex_source.cc` makes for flat faces.
2. `GeometryBuffers` leaves true everything `RenderMesh::validate()` checks, also for an empty block.
3. A version never goes back to a value with other content, also over undo, loading and a closed document.
4. `ComplexBlock::tess()` may be called where the extractor runs: inside a render, during an open drag, on a loaded document.
5. Materials, ids, `dataOf` and the cast groups work for an object that carries its own geometry.
6. The cut view, outlines, cavity and AO accept normals that vary inside one face.
7. `render_report` for each set is cheap enough to call at each build.
8. A `uv:` name built from any set name a node can hold is read back as the same set.
