# Generated buildings in forgedcc: plan and outcome

forgedcc draws what UberTopo's procedural graphs make. This has stages 3 and 4, and the wires of stage 5, of UberTopo's plan `docs/plans/2026-12-24-generated-output.md`
([in its repository](https://github.com/joeedh/UberTopo/blob/master/docs/plans/2026-12-24-generated-output.md)),
whose decisions are PD-031 to PD-034 in UberTopo's `docs/procedural-decisions.md`. That plan was pressure-tested there. For users:
[Geometry from scripts, "Generated objects"](../scripting/procedural-graphs.md#generated-objects).

**State (2026-12-25):**
- **Stage 3 is merged** (forgedcc#101). UberTopo's half is [UberTopo#21](https://github.com/joeedh/UberTopo/pull/21).
- **Stage 4, faces and rooms, is built** on the branch `procedural-generated-faces`: see ["Stage 4"](#stage-4-faces-and-rooms).
  UberTopo's half is [UberTopo#24](https://github.com/joeedh/UberTopo/pull/24), merged.
- **Stage 5, wires (2026-12-26), is built** on the branch `procedural-wires`: see ["Stage 5: wires"](#stage-5-wires).
- **Open:** the rest of stage 5, instances of a building's parts.

The sections up to "Notes for the next steps" describe stage 3.

## What is built
- **The kit** `ubertopo.procedural` is loaded after `ubertopo`. forgedcc's own kit names it as a dependency.
- **Two collections in the document's root:** `graphs` (graphs of the kind `ubertopo.procedural`, with the groups that others use) and
  `generated` (the blocks `ubertopo.Generated`).
- **One `dcc::Generators` for each document,** a member of the host. It is destroyed after the render state, which reads the meshes, and
  before the Library.
- **`host/generated.h`:** `bringGeneratedUpToDate` for forgedcc's own code, `generatedWarnings`, and for scripts `forgedcc::updateGenerated` and
  `forgedcc::generatedProblems`, both behind coredcc's host gate.
- **The script library** has `updateGenerated(ctx)`. It returns the blocks that ran, with state, error, times and wires.
- **Warnings** in renders, sheets, `drawnObjects` and the headless summary:
  - "Object 'House' isn't drawn: graph building/12: ..." for a block that is `Failed`, with the graph and the node. `NoGraph` and `NotRun` have a sentence each.
  - Stage 3 also said "Object 'Line' has 32 wires, which can't be drawn yet." Stage 5 removed this sentence, because they are drawn.
  - Stage 3 also warned that a cut fills a generated object as if it were solid. Stage 4 removed this warning, because the rooms are now known.
- **Materials by name** ([materials.md](../materials.md)): the faces' names, such as `brick` and `glass`, are drawn with the materials they mean. The block's
  mesh needed nothing more. `objectMaterials` runs changed graphs first.
- **`generateMs`** in a render's result: the time for running graphs. `totalMs` contains it.
- **The headless mode and the MCP server** list `graphs` and `generated` in the summary.

## Every place that runs the graphs
Each of them calls `update` before its own evaluation, and none is called by a render or an evaluation.

| Place | File |
|---|---|
| `forgedcc::render`, once at its start | `host/render/document.cc`, `renderDocument` |
| `forgedcc::renderSheet`, once before the first tile, so that all tiles show the same | `host/render/sheet.cc` |
| `forgedcc::drawnObjects` | `host/render/document.cc` |
| `updateGenerated` and `generatedProblems` | `host/generated.cc` |
| `pickKey` | `ts/pick.ts` |
| `objectMaterials` | `ts/materials.ts` |
| The headless lists of objects (`hide`, `isolate`) | `ts/headless/render/objects.ts` |
| The summary's list of objects, its list `generated`, and its warnings | `ts/headless/summary.ts`, `ts/headless/methods/summary.ts` |

- **An accumulated frame runs the graphs only once,** not once for each sample.
- **Comparing** needs no call of its own: `compareRenders` works on two finished results, and the headless `compareWith` renders again.
- **This plan doesn't cover** coredcc's functions that a script calls itself. See "For forge-planner".

## Decisions
- **The functions find the `Generators` through an extension of the Runtime,** because a script has a Context and not the host.
- **The warnings come from each block's state and error,** not from the list that `update` returns: that list has an error only once.
- **One warning for each reason,** which names up to 3 objects. A street of houses with one broken graph gives one sentence.
- **Hidden objects aren't mentioned.** An object that only this render leaves out (`hide`, `isolate`) still is.
- **An object that shows nothing isn't counted** in `objectsDrawn`, and has no row in the table of ids.
- **`updateGenerated` is refused with Busy while a render runs,** because the render reads the meshes.
- **`pickKey` returned undefined when a generated object was the best hit.** Since stage 4 it gives the key of the face. If the caller leaves out faces with
  `domains`, coredcc hides nothing that is behind, for complexes too. Then the key of a vertex behind the building is the right key of that vertex.

## Tested
- **`scene_generated_*`** (7 cases, each on WARP and on the hardware adapter, with UberTopo's kept documents):
  - `kept`: both buildings are drawn. The second render runs nothing and uploads nothing.
  - `same`: the building and an ordinary complex of its 688 triangles, 320×240. Ids and depths are the same in all 15,223 covered pixels. 1 color
    differs on WARP and 3 on an RTX 5050. Normals differ by at most 0.00006.
  - `states`, `undo` (also saved and loaded), `wires`, `cut`, `two_documents`.
- **`host_generated` and `host_kits`:** the kit in the strict host, and the two collections.
- **`forgedcc_procedural`** (Node): the building G1 made by a script in 372 calls, drawn, changed to 6 storeys, undone, saved and loaded, picked;
  and its materials: found by name or by an assignment, one taken off, and a wall material that nobody has made.
- **`forgedcc_headless`:** the summary and renders of a document with two buildings, also when the graph of one fails.
- **Also run:** `cut_view` (46), `forgedcc_mcp` (59), `forgedcc_smoke`, `forgedcc_script_geometry`, and 8 cases of `render_extract` (the 7 others weren't built).

## Not tested
- The other `scene_` tests, the renderer's own tests and MSVC. CI runs them.
- Buildings with more than 9 storeys or many blocks in forgedcc. UberTopo measured those without drawing.
- A Debug build with the write guard.

## Times
On this machine, RelWithDebInfo.

| What | Time |
|---|---|
| Making G1 by script, 372 calls | 28 to 51 ms |
| Its first run: 81 nodes | 8 to 17 ms, and 1 to 5 ms for the mesh |
| A render at 320×240 with nothing changed | 0.01 ms for the graphs, 12 ms in all on WARP and 2 to 3 ms on an RTX 5050 |
| The render after a change from 3 to 6 storeys | 18 to 21 ms for the graphs, 34 ms in all on WARP and 24 ms on an RTX 5050 |
| `updateGenerated` in a document of 500 boxes without a graph | 0.008 ms |

## Writing graphs by script
The tests have helpers in `tests/node/graph_maker.ts` and `tests/node/building.ts`, not in the library.
- **Worth having in the library:**
  - A node with its inputs and parameters in one call, where an input takes a value or another node's output.
  - A group's inputs and outputs by name.
  - A call that adds a group's node, with values for its inputs.
- **Awkward now:**
  - The inputs of a group are known only by a number (`sockets[#2]`), which the script has to keep.
  - A value has three forms of path: `nodes[#5].inputs.x`, `nodes[#5].params.x` and, for a group, `nodes[#5].sockets[#2].value`.
  - The nodes for a group's input and output have to be made by hand.
  - A group's node takes a pointer, so the script has to read the group's graph back first.
  - Each value is a call and an undo step of its own, unless the script uses `undoGroup`.

## Notes for the next steps
- **A document with buildings and no materials gives a warning for each name,** at most 8, and is drawn grey. UberTopo's kept documents are such
  documents, so the tests add materials to them.
- **G1's parapets are sheets with one side.** Their backs aren't drawn, so a picture from above shows gaps there. UberTopo's outcome
  names this too. The two pictures are taken from low enough to avoid it.
- **The MCP server's `guide`** has no topic for graphs yet. It is worth one when the library has the helpers.
- **Lines for the layout list in `CLAUDE.md`,** which this branch doesn't change:
  - `source/forgedcc/host/generated.h`: objects that UberTopo's procedural graphs make: running the graphs before an evaluation, and the warnings.
  - `source/forgedcc/ts/generated.ts`: `updateGenerated`.
  - `tests/render/generated/` (`ctest -R scene_generated`): generated objects drawn, and what is said of those that aren't.
  - `tests/node/procedural.test.ts` (ctest `forgedcc_procedural`): the building G1 by script, with `graph_maker.ts` and `building.ts`.

## Stage 4: faces and rooms
A face in a picture or under a pick has a key that still holds after the graph has changed, and the cut view leaves a building's rooms open.
UberTopo's half is `ubertopo/dcc/proc/generated_faces.h`.

### What is built
- **Paths of faces in pictures:** `render/extract/complex_facts.cc` asks `generated_face_ref()` for a generated block. So `faceAt`, `faceColorsPath`'s
  picture, `compareRenders` and the headless `changes.faces` name `faces["PLACEMENT/FACE"]`. They needed no change of their own.
- **`pickKey`** gives the key of a generated face. `forgedcc::generatedHitKey` in `host/generated.cc` reads it from the pick.
- **`elementPath(ctx, ref)`** in the script library: the path of the face, edge or vertex that a ref names.
- **Rooms in the cut:** `readSpaces()` asks `generated_spaces()` for a generated block. The warning that a cut fills it as if solid is gone.

### Decisions
- **`pickKey`'s result has two new members,** `generated` and `path`. Its other members stay, so scripts for complexes work as before.
  `complex` is `''` for a generated face, and `generated` is `''` for an element of a complex.
- **The key is read right after the pick, in the same function.** The pick's numbers count only for what the block shows now, and `pickKey` runs
  nothing between the two calls.
- **When the best hit is a face without a key, the result is undefined.** The next hit would be something behind it.
- **`elementPath` is needed because a ref can't be the start of a path.** Without it, a script would have to search the blocks for the one that the ref names.
  Reading `class`, `area` or `material` needs nothing more: `path.get` and `cdcc.get` take the path.
- **The spaces are read once for each version of a block,** because the extractor keeps each mesh by its version. A cache of their own isn't needed.
- **A cut through G1's parapet only still warns** that `'House' isn't a closed solid`. The parapet is an open sheet that the plane cuts in a
  closed ring, and an open complex gets the same warning. It is true, so the cut view is unchanged.

### What cuts really do
- **G1:** cuts were tried at 15 places on the three axes. At 14 of them, the cut filled nothing and gave no warning. The other place is the parapet above.
- **G1's walls have one side.** Behind a cut their backs aren't drawn, so the ground is seen through them. `backFaces` "marked" shows them.
- **Poles, arms and insulators** are filled. Where an arm crosses its pole in the same object, the shared part is counted once.
- **A mirrored placement** gives the same results as one that isn't mirrored.

### Bounced light
G1 was drawn once with the preset `studio`, whole and cut open. Nothing is wrong in either picture. Back faces stop rays and reflect as fronts do, so
walls with one side let no light through. Gathering took 276 ms for the whole building and 150 ms cut, at 960×720.

### Tested
- **`scene_generated_*`,** 12 cases on WARP and on the hardware adapter. The new ones:
  - `faces`: each face number in a picture of House gives a path to a face with the right class. 42 of 47 faces are seen again with 5 storeys, by the same
    references. The references to faces of a storey that went find nothing, and find them again after undo.
  - `faces_line`: the same for poles, arms and insulators, which are placed many times.
  - `face_versions`: a face number of an earlier version gives nothing.
  - `cut`, `cut_poles`, `cut_mirrored`: the cuts above. The areas are compared with sections of the triangles.
- **`forgedcc_procedural`:** a wall picked in the first storey keeps its class, area and material with more storeys, and a wall of a storey that went is found
  again after undo; the nearer of a building and a complex; a solid body with a hole, cut, also mirrored; `faceAt`.
- **`forgedcc_headless` and `forgedcc_mcp`:** the faces of a comparison, and a picked wall that later requests read by its path.
- **`cut_view`** (46) for complexes, `host_generated`, `forgedcc_script_geometry`, and the 8 cases of `render_extract` that were built.

### Not tested
- A block with two faces of one key, through `pickKey`. UberTopo tests that such a face has no reference.
- A building with walls of some thickness and a closed room. The kept buildings have none.
- Spaces that a generated block doesn't state or has lost. The code after them is the same as for complexes.
- `forgedcc_smoke` and `render_extract_uvs` weren't run here. Nor were the other `scene_` tests, the renderer's own tests, a Debug build or MSVC. CI runs the tests and MSVC.

### Times
On this machine, RelWithDebInfo, on an RTX 5050.

| What | Time |
|---|---|
| A cut through G1 at a new place, all of the render | 2 to 5 ms |
| A cut through the power line | 3 to 7 ms |

### Notes for stage 5
- **An instance has to keep the number of its placement,** since a face's key begins with the placement's id.
- **`generated["Name"]`'s members read what the last update made.** A script that changes the graph has to call `updateGenerated` before it reads a face.

### Lines for the layout list in `CLAUDE.md`
- `source/forgedcc/render/extract/complex_facts.h`: also what UberTopo says of generated blocks: face paths and spaces.
- `source/forgedcc/ts/pick.ts`: `pickKey`, for complexes and generated objects, and `elementPath`.
- `tests/render/generated/`: `document.h` is what its files share, `test_faces.cc` the faces in pictures, `test_cut.cc` the cut view.

## Stage 5: wires
The block `ubertopo.Generated` lists a power line's wires as copies of thin tubes (coredcc's `RenderInstances`). forgedcc drew such lists already
([copies](../renderer/copies.md)), so this stage removes what was wrong around them.

### What is built
- **The warning that wires can't be drawn is gone,** with the function `wiresOf`.
- **An object whose list has no copies is an ordinary object:** the extractor leaves its `placements` at 0. A building has such a list, and got the warning
  "Bounced light leaves copies out" because of it. forgedcc#129 has removed that warning, but such an object would still take bounced light's slower way for copies.
- **A wire is no overlap with its own power line** in the cut view. The extractor marks the list (`RenderPlacements::attached`), and the cut's
  `overlap.cc` gives the shared part to one of the two. The renderer knows only the mark, not UberTopo.
- **`document.summary` leaves `instances` out** for an object without copies.

### Pressure test
- UberTopo's plan for wires was pressure-tested, and the record is there: `docs/plans/2026-12-26-wires-as-copies/pressure-test.md`. forgedcc's changes were only proposals in it.
- The rule that two wires of one line are no overlap came later. It wasn't pressure-tested, only tested by `wires_cut` and `render_cut_copies_attached`.

### Decisions
- **A click on a wire selects the object.** `pickKey` gives undefined there and `faceAt` an empty text (the owner's decision, UberTopo's PD-039).
- **Two wires of one power line are no overlap either.** Consecutive spans end in the same connector, so a cut along the line reported "Line, Line" of
  0.05 to 0.2 cm². The price: two wires of one line that really cross aren't reported.
- **What a wire shares with another object is still reported,** and so are overlaps of copies without the mark, such as trees.
- **Wires take part in bounced light** since forgedcc#129, as other copies do. The stage was built before it and moved onto it.
- **An object with an empty list and no mesh of its own keeps its list,** because it has nothing else to name. It still counts as an object with copies.

### Tested
- **`scene_generated_*`** (14 cases, on WARP and on the hardware adapter). The new ones:
  - `wires`: the wires against the same tubes as ordinary meshes. Ids, depths and normals are the same. At most 4 colors differ.
  - `wires_cut`: 96 cuts through the wires' ends without an overlap, and a box that a wire crosses, which is reported.
  - `bounced`: no warning in a `studio` picture of buildings, nor in one of a power line.
- **`render_cut_copies_attached`:** areas and overlaps with and without the mark, also when only the mark or the owner changes between two cuts.
- **`render_instances_empty` and `scene_instances_empty`:** lists that become empty or get their first copy between two pictures, and the same bytes with
  bounced light as without the lists.
- **`forgedcc_procedural` and `forgedcc_headless`:** the click on a wire, and the summary of a power line.
- **Each of the four changes was broken on purpose,** and a test failed each time.

### Not tested
- How long bounced light takes with thousands of wires.
- The `scene_` and `render_` tests that have no copies in them, a Debug build and MSVC. CI runs the tests and MSVC.

## For forge-planner
- **Wanted: a function that a host can set, which coredcc calls before it evaluates a scene** (section 7 of UberTopo's plan).
  - `cdcc.evaluateScene`, `cdcc.sceneResults`, `cdcc.pick`, the select tool and the stroke command see the output of the last `update`. forgedcc can't
    run the graphs before them.
  - Until then the guide tells scripts to call `updateGenerated` first, and a block's `state` says `Stale`.
- **Wanted, less urgent:** calls for graphs that take a group's inputs by name, as listed under "Writing graphs by script".
