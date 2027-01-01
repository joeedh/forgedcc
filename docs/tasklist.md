# Task list

The plans of Tracks C and D (strategy §14) and their state. `docs/index.md` lists all documentation.

States: `todo`, `planning`, `pressure-tested`, `in progress`, `done`, `reviewed`.

How this file is kept small (aim for 15 KB; neither it nor a file in `docs/tasklist/` may pass 35 KB):
- **When a pin moves,** the old record goes to the top of the [newest file of earlier pins](tasklist/pins/from-2026-12-30.md), and the new one replaces it here.
- **When a plan is done,** its row is cut to one line, and its notes go to the file that the row links to.
- **When something open is done,** it goes to the file that its section links to.

Where the rest is:
- **Notes on plans:** [rendering](tasklist/plans/rendering.md), [scripting, the headless mode and tools](tasklist/plans/scripting-and-headless.md).
- **Earlier pins:** [from 2026-12-30](tasklist/pins/from-2026-12-30.md), [from 2026-12-24 to 2026-12-30](tasklist/pins/from-2026-12-24.md), [from 2026-12-16 to 2026-12-23](tasklist/pins/from-2026-12-16.md), [from 2026-12-02 to 2026-12-15](tasklist/pins/from-2026-12-02.md).
- **Earlier requests and changes:** [what forgedcc asked UberTopo for](tasklist/pins/ubertopo-requests.md),
  [what changed in coredcc](tasklist/pins/coredcc-changes.md).
- **[Known failures elsewhere](tasklist/known-failures.md):** tests of other repositories that fail now and then.

## Plans

| # | Plan | Strategy | Depends on | State |
|---|---|---|---|---|
| S3 | [One native image as a `.node`](plans/2026-12-01-s3-one-native-image.md) | §5, §14 C1 | — | done; CI green on all three presets |
| S2 | [Slang to WGSL through Dawn](plans/2026-12-01-s2-slang-wgsl-dawn.md) | §9 | S3 | done (Outcome in the plan): passes; NW.js step open; owner accepted the times |
| S4 | [What of sculptcore's `gpu/` interface to keep](plans/2026-12-01-s4-sculptcore-gpu.md) | §8 | — | done: the owner accepted it, 2026-12-01 |
| C2 | [The offscreen PBR renderer on webgpu.h, with Dawn](plans/2026-12-01-c2-offscreen-pbr.md) | §8 | S2, S4 | done (Outcome in the plan), 2026-12-02: `forgedcc::render` draws a document under Node on WARP or the GPU |
| C3 | [Neutral material, light and camera blocks](plans/2026-12-03-c3-neutral-blocks.md) | §4, §6 | A1 (on coredcc `2f98aab`) | done (2026-12-03). What is left is under ["For the next coredcc pin"](#for-the-next-coredcc-pin). [Notes](tasklist/plans/rendering.md#c3-neutral-material-light-and-camera-blocks) |
| C4 | [Shading networks](plans/2026-12-13-c4-shading-networks.md) | §8 | A6 (G1 to G5 built and pinned) | the owner answered its questions (2026-12-13); N1 to N5 done (2026-12-13), N6 and N7 (2026-12-14): C4 is built |
| C4b | [Image textures](plans/2026-12-20-c4b-image-textures.md) | §8 | C4 | built: the owner approved draft 2 (2026-12-20); stages 1 to 3 and 4a (UV sets drawn, the UV Map node) done; 4b (the guide, a script test, a picture) done: all stages are built |
| C5 | [The renderer's pipeline](plans/2026-12-17-renderer-pipeline.md): passes, effects, lights, accumulated frames | §8 | C2 to C4; C4b for scattering | done: stages 1 to 7 built (2026-12-17 to 2026-12-19), and [the cut view](plans/2026-12-19-cut-view.md) (2026-12-20). Custom overlays are later work ([open](#open)). [Notes](tasklist/plans/rendering.md#c5-the-renderers-pipeline) |
| C5 | [The cut view leaves rooms open](plans/2026-12-20-cut-view-open-rooms.md) | §8 | UberTopo's command to mark a space | built (2026-12-20, branch `open-rooms`, draft 3), pressure-tested twice |
| C5 | [Drawing through coredcc's render geometry](plans/2026-12-21-render-geometry-source.md) | §8 | UberTopo's B3 | built (2026-12-21, branch `render-geometry-source`), pressure-tested: any data block with render geometry is drawn, and `complex_source.cc` is gone |
| C5 | [Subsurface scattering](plans/2026-12-21-subsurface-scattering.md) | §8 | C4b | done (2026-12-22). [Notes](tasklist/plans/rendering.md#c5-subsurface-scattering) |
| C5 | [The active UV set](plans/2026-12-22-active-uv-set.md) | §8 | C4b, coredcc's active attributes (A3b) | built (2026-12-22, branch `active-uv-set`), pressure-tested: an empty UV Map and an unlinked Flat read each model's active set; a change reads that mesh again and compiles nothing |
| C5 | [Drawing script objects' own geometry](plans/2026-12-22-script-object-geometry.md) | §8 | coredcc's foreign object types (at `868c6cf`) | done (2026-12-22): script objects are drawn, with materials, shadows and `lookAt`. [Notes](tasklist/plans/rendering.md#c5-drawing-script-objects-own-geometry) |
| C5 | [Point light shadows: fewer draws, faster tests](plans/2026-12-22-cube-shadow-speed.md) | §8 | — | done (2026-12-22). [Notes](tasklist/plans/rendering.md#c5-point-light-shadows-fewer-draws-faster-tests) |
| SG | [UberTopo geometry editable by script](plans/2026-12-22-script-geometry.md) | §7, §8, §10, §14 | UberTopo and coredcc masters | done (2026-12-23): stages 0 to 8, merged to the masters of UberTopo and coredcc. [Notes](tasklist/plans/scripting-and-headless.md#sg-ubertopo-geometry-editable-by-script) |
| C7 | [Several materials in one object](plans/2026-12-24-object-materials.md) | §7, §8 | coredcc's mesh materials (`172d291`) | stages 0 to 3 built (2026-12-25). Open: complexes have no names for their parts ([open](#open)). [Notes](tasklist/plans/rendering.md#c7-several-materials-in-one-object) |
| K1 | [Generated buildings](plans/2026-12-25-generated-output.md) | §8 | [UberTopo#21](https://github.com/joeedh/UberTopo/pull/21), [UberTopo#24](https://github.com/joeedh/UberTopo/pull/24); C7 | in progress: stages 3 and 4 and the wires of stage 5 built (2026-12-26). Repeated detailed bodies, such as insulators, are drawn as copies (2026-12-27, [outcome](plans/2026-12-27-bodies-as-copies-outcome.md)), also in different sizes, such as the plants of a wood (2026-12-28). A fenced site with a gate, camera masts and buildings is tested and drawn (2026-12-28), and its drive joins the road (2026-12-30). A script finds the table rows of a clicked part (`rowsOf`, 2026-12-29). `ubertopo.generated.overlaps` lists parts that stand in each other, such as a lamp in a drive (2026-12-29). Wires go from copy to copy of a finished mast (2026-12-29). Buildings and bars can be twisted and bent (2026-12-29, [outcome](plans/2026-12-29-graph-bending-in-forgedcc.md)), and placed parts such as balconies and lamps follow them (2026-12-30, [outcome](plans/2026-12-29-graph-bending-in-forgedcc.md#placed-parts-that-follow)). Houses can have outlines of their own, such as an L, with pitched roofs and set-back floors (2026-12-30). Roads cross rivers on bridges and brooks on culverts (2027-01-01, [outcome](plans/2026-12-31-bridges-in-forgedcc.md)). Open: bodies with rooms as copies. [Notes](tasklist/plans/rendering.md#k1-generated-buildings) |
| C8 | [Drawing many copies of one mesh](plans/2026-12-25-draw-instances.md) | §7, §8 | coredcc's instances (`172d291`); C7, K1 | stages 1 to 5 built (2026-12-26). Open: `faceAt` on copies that aren't a generated block's bodies ([open](#open)). [Notes](tasklist/plans/rendering.md#c8-drawing-many-copies-of-one-mesh) |
| C9 | [Normal maps and height maps](plans/2026-12-26-normal-and-height-maps.md) | §8 | C4b | approved (2026-12-26). All three stages are built: the Normal Map node and Principled's Normal input (#123), the Bump node (#127), and roughness at a distance with [the guide](rendering/surfaces.md#relief-from-normal-and-height-maps) (#128) |
| C10 | [Sun shadows on large objects](plans/2026-12-26-sun-shadows-on-large-objects.md) | §8 | C5 | done (2026-12-26): stages 1 to 3. [Notes](tasklist/plans/rendering.md#c10-sun-shadows-on-large-objects) |
| C11 | [A faster cut view](plans/2026-12-26-faster-cut.md) | §8 | C8 | built (2026-12-27, [outcome](plans/2026-12-26-faster-cut/outcome.md)); approved by the owner (2026-12-26) as the first step of UberTopo's plan for repeated bodies as copies. Part A is speed; part B counts areas once and cuts up to 16,384 copies (20,480 since 2026-12-27) |
| C12 | [Bent, twisted and smoothed meshes](plans/2026-12-28-shading-bent-meshes.md): lines and shading | §8 | C5 | built (2026-12-28, [outcome](plans/2026-12-28-shading-bent-meshes/outcome.md)): stage 1, lines without false dots and black faces, and stage 2, averaged normals for objects that ask for them ([the guide](rendering/smooth-shading.md)) |
| C13 | [Sheets that cross](plans/2026-12-29-crossing-sheets.md), stage 5 of [UberTopo's plan](https://github.com/joeedh/UberTopo/blob/master/docs/plans/2026-12-28-crossing-sheets.md) | §7 | UberTopo's stages ([pinned](tasklist/pins/from-2026-12-24.md#ubertopo-b74b058-pinned-2026-12-29-its-master)) | built (2026-12-29, branch `crossing-sheets`): `allowCrossing`, the option `crossing`, and [the guide](scripting-geometry.md#sheets-that-cross). Open: the cut view fills six cards placed as a box ([open](#open)) |
| H1 | [Headless mode with a remote protocol](plans/2026-12-23-headless-mode.md) | §10 | SG | done (2026-12-23). [Notes](tasklist/plans/scripting-and-headless.md#h1-headless-mode-with-a-remote-protocol) |
| H3 | [Large scenes: faster headless requests](plans/2026-12-23-large-scene-speed.md) | §10 | H1 | done (2026-12-23). [Notes](tasklist/plans/scripting-and-headless.md#h3-large-scenes-faster-headless-requests) |
| H4 | [Packing meshes into shared GPU buffers](plans/2026-12-24-mesh-gpu-packing.md) | §8 | H3 | done (2026-12-24). [Notes](tasklist/plans/rendering.md#h4-packing-meshes-into-shared-gpu-buffers) |
| H5 | [A faster first picture](plans/2026-12-23-renderer-startup.md) | §10 | H1 | done (2026-12-23), merged (2026-12-24). [Notes](tasklist/plans/rendering.md#h5-a-faster-first-picture) |
| C6 | [Bounced light](plans/2026-12-24-bounced-light.md) | §8 | C5 | stages 0 to 3 built (2026-12-25), with [the guide](rendering/bounced-light.md). [Notes](tasklist/plans/rendering.md#c6-bounced-light) |
| H6 | [forgedcc as an MCP server](plans/2026-12-24-mcp-server.md) | §10 | H1 | done: stages 1 to 4. [Notes](tasklist/plans/scripting-and-headless.md#h6-forgedcc-as-an-mcp-server) |
| H7 | [C++ plugins](plugins.md), stages 4 and 5 of [coredcc's plan](https://github.com/joeedh/coredcc/blob/master/docs/plans/2026-12-26-cpp-plugins.md) | §10 | coredcc's and UberTopo's plugins ([pinned](tasklist/pins/from-2026-12-24.md#ubertopo-a54a1fb-coredcc-9359ccc-pinned-2026-12-26-masters)) | done (2026-12-26): stages 4 and 5, and the trial with a model. [Notes](tasklist/plans/scripting-and-headless.md#h7-c-plugins) |
| H8 | [Nodes of procedural graphs from C++ plugins](plans/2026-12-31-plugin-graph-nodes.md) | §10 | H7 | built (2026-12-31, branch `plugin-graph-nodes`), with [the guide](plugins/graph-nodes.md); coredcc's and UberTopo's parts are merged and pinned. The trial with a model worked, and the guide was corrected by it. [Notes](tasklist/plans/scripting-and-headless.md#h8-nodes-of-procedural-graphs-from-c-plugins) |
| H2 | [The agent harness](plans/2026-12-23-agent-harness.md) | §7, §10, §14 | H1 | put off by the owner (2026-12-23) |
| V1 | [A basic viewer for `.forge` files](plans/2026-12-29-forge-viewer.md) | §10 | H1 | built (2026-12-29, branch `forge-viewer`), pressure-tested ([the guide](viewer.md)), [its MCP server](plans/2026-12-29-viewer-mcp.md) and [the scene's camera in its window](plans/2026-12-29-viewer-camera.md) |
| D1 | [path.ux: model hook, drag signals, unit text](plans/2026-12-15-d1-pathux-model-hook.md) | §12 | — | done (2026-12-16). [Notes](tasklist/plans/scripting-and-headless.md#d1-pathux-model-hook-drag-signals-unit-text) |
| B1 | [Smaller RelWithDebInfo builds](plans/2026-12-29-smaller-builds.md) | §5 | — | built (2026-12-29, branch `build-size`), pressure-tested: clang-cl 22.5 GB to 9.8 GB, MSVC 12.2 GB. UberTopo's part is [UberTopo#55](https://github.com/joeedh/UberTopo/pull/55), merged and pinned |

## Open
This section lists the work that the plans leave open. The two sections that follow list the items that are waiting for a submodule pin.
- **Generated buildings (K1):** bodies with rooms as copies. coredcc's `RenderInstances` would have to say which spaces of a copy are empty.
- **Many copies of one mesh (C8):** `faceAt` on copies other than a generated block's bodies needs changes in coredcc and UberTopo
  ([what it needs](plans/2026-12-25-draw-instances.md#what-faceat-on-a-copy-needs)).
- **Sheets that cross (C13):** the cut view fills cards of one mesh whose edges enclose a space, though they share no corner
  ([what a fix takes](plans/2026-12-29-crossing-sheets.md#known-limits)).
- **Several materials in one object (C7):** complexes have no names for their parts yet. That is UberTopo's.
- **Slang to WGSL (S2):** nobody has yet tried running the WGSL that Slang produces on NW.js's own WebGPU (step 8, an optional step).
- **The agent harness (H2):** put off by the owner.
- **[Open items after scattering](plans/2026-12-22-open-items.md):** two of its eight are left. Item 5 is the section on coredcc's pin below.
  - Item 4: watching the test `scene_area_soft` on CI. No document says that it was done.
  - Item 6: the API for overlays. It waits until the owner asks for it.

## For the next UberTopo pin
- **Water at the edge of a tile flickers** ([the case](plans/2026-12-31-bridges-in-forgedcc.md#for-ubertopo)). It isn't reported to UberTopo yet.

[What was asked before](tasklist/pins/ubertopo-requests.md) is all done and pinned.

## For the next coredcc pin
Nothing is known that a new pin would need. These are left from [the changes so far](tasklist/pins/coredcc-changes.md):
- **Units for light:** `render.Camera.exposure` has no Exposure unit (EV), and `render.Material.emissionStrength` no Luminance unit (cd/m²).
- **The owner form of `writeRef`:** the setter of a material's `network` (`kits/renderkit/src/material.cc`) still calls `writeRef` without the owner, so each
  write by path costs a full lookup. The material slot passes it.
- **The host feature `forgedcc.gpu`** isn't added (`addHostFeature`). No kit needs it yet. A kit that needs the GPU has to be one of its own, with
  `.needs("forgedcc.gpu")`.
- **Only if the kit `render` wants it:** moving its block types to `fields()` halves their payloads.

## Known failures elsewhere
Two are open. [Known failures](tasklist/known-failures.md) says how to tell them from others and what to send to forge-planner.
- **`test_lib_library_hostile`** (coredcc) sometimes crashes in clang-cl Debug when the machine is out of memory. forgedcc runs it alone.
- **`testapp_napi`** (coredcc) sometimes hangs at exit. A pass on S3's retry hides a first failure, so read the line "without coredcc's own litestl: … fail" in
  every S3 log.

## Pins
What forgedcc builds against. Updated whenever a submodule's gitlink moves.

| Repository | Commit | Branch | Why |
|---|---|---|---|
| coredcc | `b9d3b75` | master | contains UberTopo's `UBERTOPO_COREDCC_TAG`, `c7ca7f4` (configure checks it); kits (A1), datapath undo, render geometry (A3), active attributes (A3b), the loader's `tryAlloc` probe, list/struct/bytes values, Optional properties enforced (O3), sets of blocks as lists of pointers (P2), pointers a block keeps (P1b), schemas and custom properties (step 5), objects as schema fields, step 6 G1 to G5 (graph kinds, `color` and conversions, `flattenGraph`, the structure key and values), the evaluator's S0 counters, S2 (lookups patched, `auditLookups`), S3 (stable places) and S5 (a walk of the changed objects, child lists, depths), `formatValueAs`, snapshot undo (S2 to S4), attachments on the datapath, unit families for light, `graphCycles`, the render-geometry role `face`, script commands that fold, the guard on calls into scripts, material numbers and names of a mesh, instances, runs that say they changed nothing, graphs of older versions upgraded when they are read, plugins with parts, node types and API structs that can be replaced and removed |
| UberTopo | `f3586296` | master | the dcc adapter, `Spatial`, `newObject` (O3 inputs), `ubertopo_kit()`, datapath undo, `TessStatus`, `TessCache` (with `refresh`), `EditTess`, complexes save and load, `setOccupancy`, `setOccupancyAt`, `unwrap`, the UV layout commands, the complex's render geometry, `make`, `setPositions` (with `split`), `triangulate`, `cutBands`, columns and the operators, `clearance`, `thickness`, `overlaps`, `validate` (with open edges), `addFace`, `contentHash`, the kit `ubertopo.procedural` with `ubertopo.Generated`, its wires as copies and kept between edits, its repeated bodies as copies, in different sizes, no undo step from commands that say they changed nothing, level ground, joints, copied assemblies and the check of roads beside level ground in graphs, a faster `setPositions` when listed corners stay put, errors in graphs that empty only the blocks that need the failed value, the keys of the rows that made a part (`rowKey`, `copyRowKey`), `ubertopo.generated.overlaps`, sheets that may cross (`setCrossing`), a warning of `make` about faces that cross, wires between copied masts (`assembly.table`, `attr.join_equal`), two tables put together (`merge`), two assemblies put together (`assembly.merge`), shapes twisted and bent in graphs (`shape.twist`, `shape.bend`), placed parts that follow them (`place.twist`, `place.bend`), the bottoms of solid blocks drawn, a drive that joins a road (`road.mouth`, `terrain.level_mouth`, `corridor.apron`), lines with bends as straight pieces for `sweep` (`curve.chords`), pitched roofs on any outline (`roof.pitched`), outlines moved inwards or picked from a list (`profile.inset`, `profile.pick`), a text of a table's row (`row.text`), lakes and rivers (`water.lake`, `water.river`, `water.body`, `terrain.channel`), nodes from C++ plugins (`dcc/plugin_nodes.h`), bridges and culverts (`water.crossings`, `curve.raise`, `corridor.deck`, `corridor.supports`, `corridor.edge`, `corridor.culvert`) |
| litestl | `6e643b9` | master | UberTopo's gitlink (`extern/UberTopo/source/litestl`), the image's one litestl; coredcc's own gitlink is `bd4b71d` (forgedcc leaves it uninitialized) |
| node-api-headers | 1.5.0 | — | litestl's pin (`tools/node-api.json`) |

The newest record is below. The ones before are in [older records](tasklist/pins/from-2026-12-30.md).

### UberTopo `f3586296` (pinned 2027-01-01, its master)
- **UberTopo moved from `ddbbc9a5` to `f3586296`.** coredcc `b9d3b75`, litestl `6e643b9` and `UBERTOPO_COREDCC_TAG` (`c7ca7f4`) are unchanged.
  - **Bridges and culverts** ([its plan](https://github.com/joeedh/UberTopo/blob/master/docs/plans/2026-12-31-bridges.md)): gaps in a road between upright walls
    (`corridor.fit` version 2, [UberTopo#104](https://github.com/joeedh/UberTopo/pull/104)), gaps where a road is over water (`water.crossings`, `curve.raise`,
    [#107](https://github.com/joeedh/UberTopo/pull/107)), the deck, piers and lines for railings ([#111](https://github.com/joeedh/UberTopo/pull/111)), and culverts
    ([#112](https://github.com/joeedh/UberTopo/pull/112)).
  - **Implicit surfaces:** a reader for programs in a small language, and its trial ([#105](https://github.com/joeedh/UberTopo/pull/105),
    [#109](https://github.com/joeedh/UberTopo/pull/109)). It is a library of its own, which forgedcc doesn't link.
  - **Chamfers:** edges in one line, open sheets, and several groups of faces at one vertex ([#106](https://github.com/joeedh/UberTopo/pull/106)), and a repair for
    linking with gcc's thread sanitizer ([#108](https://github.com/joeedh/UberTopo/pull/108)).
- **forgedcc's C++ needed no change.** No file was renamed or removed, and in `dcc/` only a comment changed.
- **In forgedcc:** a test, pictures and [a guide](scripting/procedural-bridges.md), with the topic `graph_bridges` in the MCP server's guide ([what was found](plans/2026-12-31-bridges-in-forgedcc.md)).
- Checked: `forgedcc.node` builds with clang-cl in RelWithDebInfo, and the TypeScript passes its type check. The permanent tests were not run.

## Visual design
The strategy's §12, "Visual design" (coredcc `9f7f2bb`; owner, 2026-12-02), says when forgedcc's work uses the
`frontend-design` skill (the plugin enabled in `.claude/settings.json`):
- **Now, for text a person reads:** UI names, descriptions and error messages follow the skill's writing section
  (name things as the user knows them; an error says what went wrong and what to do). C3's blocks, and every
  command and property forgedcc registers, are what the window and `apiCatalog` will show.
- **When milestone 4 starts, before any UI code:** the application's design plan. A brief the owner confirms, then
  palette, typefaces, the shell's layout and principles, as a forgedcc plan shown to the owner, then a path.ux theme.
- **Each editor, before its layout is written;** the skill's critique from screenshots while it's built; each
  workflow profile in milestone 5.
- **Not for:** D1's plumbing, the recording webgpu.h and its player, S1, the renderer.

## Process
- Plans go in `docs/plans/`, are committed, and are pressure-tested by a fresh agent before work starts.
- Requests to another repository are written in the plan under a heading naming that session, and the
  session is messaged with a pointer.
- Work is on master until parallel worktrees start; after that, every change is a branch and a PR.
