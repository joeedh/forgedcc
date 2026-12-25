# Generated buildings in forgedcc: plan and outcome

forgedcc draws what UberTopo's procedural graphs make. This is stage 3 of UberTopo's plan `docs/plans/2026-12-24-generated-output.md`
([in its repository](https://github.com/joeedh/UberTopo/blob/master/docs/plans/2026-12-24-generated-output.md)),
whose decisions are PD-031 to PD-034 in UberTopo's `docs/procedural-decisions.md`. That plan was pressure-tested there. For users:
[Geometry from scripts, "Generated objects"](../scripting-geometry.md#generated-objects).

**State (2026-12-25): built, on the branch `procedural-generated-output`.** UberTopo's half is merged ([UberTopo#21](https://github.com/joeedh/UberTopo/pull/21)).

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
  - "Object 'Line' has 32 wires, which can't be drawn yet."
  - "The cut fills 'House' as if solid: which spaces of a generated object are rooms isn't known yet." It comes only when the cut goes through one.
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

- **Accumulated frames** run the graphs once and not for each sample.
- **Comparing** needs no call of its own: `compareRenders` works on two finished results, and the headless `compareWith` renders again.
- **Not covered:** coredcc's functions that a script calls itself. See "For forge-planner".

## Decisions
- **The functions find the `Generators` through an extension of the Runtime,** because a script has a Context and not the host.
- **The warnings come from each block's state and error,** not from the list that `update` returns: that list has an error only once.
- **One warning for each reason,** which names up to 3 objects. A street of houses with one broken graph gives one sentence.
- **Hidden objects aren't mentioned.** An object that only this render leaves out (`hide`, `isolate`) still is.
- **An object that shows nothing isn't counted** in `objectsDrawn`, and has no row in the table of ids.
- **`updateGenerated` is refused with Busy while a render runs,** because the render reads the meshes.
- **`pickKey` returns undefined when a generated object is the best hit.** Naming its faces is stage 4. If the caller leaves out faces with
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
- **Stage 4, faces of a building:**
  - `pickKey` has the place where it now returns undefined.
  - `complex_facts.cc` gives face paths and spaces for complexes only. A second case for generated blocks also removes the cut's warning.
  - Use UberTopo's `picture_face()` and `picked_face()`: a pick and a picture number faces differently.
- **G1's parapets are sheets with one side.** Their backs aren't drawn, so a picture from above shows gaps there. UberTopo's outcome
  names this too. The two pictures are taken from low enough to avoid it.
- **The MCP server's `guide`** has no topic for graphs yet. It is worth one when the library has the helpers.
- **Lines for the layout list in `CLAUDE.md`,** which this branch doesn't change:
  - `source/forgedcc/host/generated.h`: objects that UberTopo's procedural graphs make: running the graphs before an evaluation, and the warnings.
  - `source/forgedcc/ts/generated.ts`: `updateGenerated`.
  - `tests/render/generated/` (`ctest -R scene_generated`): generated objects drawn, and what is said of those that aren't.
  - `tests/node/procedural.test.ts` (ctest `forgedcc_procedural`): the building G1 by script, with `graph_maker.ts` and `building.ts`.

## For forge-planner
- **Wanted: a function that a host can set, which coredcc calls before it evaluates a scene** (section 7 of UberTopo's plan).
  - `cdcc.evaluateScene`, `cdcc.sceneResults`, `cdcc.pick`, the select tool and the stroke command see the output of the last `update`. forgedcc can't
    run the graphs before them.
  - Until then the guide tells scripts to call `updateGenerated` first, and a block's `state` says `Stale`.
- **Wanted, less urgent:** calls for graphs that take a group's inputs by name, as listed under "Writing graphs by script".
