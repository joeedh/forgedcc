# Task list

The plans of Tracks C and D (strategy §14) and their state. `docs/index.md` lists all documentation.

States: `todo`, `planning`, `pressure-tested`, `in progress`, `done`, `reviewed`.

## Plans

| # | Plan | Strategy | Depends on | State |
|---|---|---|---|---|
| S3 | [One native image as a `.node`](plans/2026-12-01-s3-one-native-image.md) | §5, §14 C1 | — | done; CI green on all three presets |
| S2 | [Slang to WGSL through Dawn](plans/2026-12-01-s2-slang-wgsl-dawn.md) | §9 | S3 | done (Outcome in the plan): passes; NW.js step open; owner accepted the times |
| S4 | [What of sculptcore's `gpu/` interface to keep](plans/2026-12-01-s4-sculptcore-gpu.md) | §8 | — | done: the owner accepted it, 2026-12-01 |
| C2 | [The offscreen PBR renderer on webgpu.h, with Dawn](plans/2026-12-01-c2-offscreen-pbr.md) | §8 | S2, S4 | done (Outcome in the plan), 2026-12-02: `forgedcc::render` draws a document under Node on WARP or the GPU |
| C3 | [Neutral material, light and camera blocks](plans/2026-12-03-c3-neutral-blocks.md) | §4, §6 | A1 (on coredcc `2f98aab`) | done (2026-12-03): steps 1–7 and the outcome; CI green from 6734329 to 1537b7d; boxes save and load since the UberTopo `367007d` pin (the smoke test checks it); pressure-tested (v2); the owner answered §8 as recommended (2026-12-03); a kit of its own (see "For the next coredcc pin"); its names, descriptions and errors follow "Visual design" below; each Pointer property and command input decides from the start whether it may be empty (coredcc's optional-props plan, below) |
| C4 | [Shading networks](plans/2026-12-13-c4-shading-networks.md) | §8 | A6 (G1 to G5 built and pinned) | the owner answered its questions (2026-12-13); N1 to N5 done (2026-12-13), N6 and N7 (2026-12-14): C4 is built |
| C4b | [Image textures](plans/2026-12-20-c4b-image-textures.md) | §8 | C4 | built: the owner approved draft 2 (2026-12-20); stages 1 to 3 and 4a (UV sets drawn, the UV Map node) done; 4b (the guide, a script test, a picture) done: all stages are built |
| C5 | [The renderer's pipeline](plans/2026-12-17-renderer-pipeline.md): passes, effects, lights, accumulated frames | §8 | C2 to C4; scattering waits for C4b | the owner approved the high-level design (2026-12-17); the implementation plan (removed once built; the [renderer's internals](renderer/README.md) and its [measurements](research/renderer-pipeline/README.md) replace it) was at draft 2, pressure-tested (2026-12-17), with ten experiments left . **Stage 1 built** (2026-12-17, branch `renderer-build`): the frame as a planned list of passes, the target pool (68 instead of 92 bytes a pixel), `picture` and `passes()`; pictures byte for byte the same, WARP about 3% faster; its results are recorded. The owner approved the plan's two main differences from the design (2026-12-17): the ratio for highlights only, and point light shadow cubes fitted to the casters. **Stage 2a built** (2026-12-17, branch `renderer-2a`): id colors and their legend, the depth as a grey PNG, normals and positions by pixel, the camera used and `useCameraOf`; the frame untouched, its pictures byte for byte the same; the guide [`rendering.md`](rendering.md); its results are recorded. **Stage 2b built** (2026-12-17, branch `renderer-2b`): named views and `frameOn`, hiding, sheets (`renderSheet`), back faces marked by a pass of their own, and `lookAt`'s fix. B1 found that no depth bias clears T-junction cracks, so marks are drawn only in whole 2×2 squares, the plan's own fallback; default pictures byte for byte the same; its results are recorded. **Stage 3a built** (2026-12-18, branch `renderer-3a`): B2 chose a specialization constant for the plain and full versions (+1% at most, against +42% for run-time switches); every program defines `litAt` on one lighting struct, and pipelines are found by `ProgramKey`; ambient occlusion (`ao.on`, `ao.radius`, `ao.strength`), GTAO at half size; pictures with AO off byte for byte the same; its results are recorded. **Stage 3b built** (2026-12-18, branch `renderer-3b`, on coredcc 994f78e's `face` role): face numbers drawn by a prepass of their own (B3: the same bytes as the plain one) and `faceAt` paths looked up when the result is made (B4: 10,000 in 6 ms); outlines, cavity and sharpening; the plain tone map; the inspection lights (0.7 and 0.6, raised from the plan's start); `usePreset("inspect" \| "studio")`; inspect takes 29–34 ms at 512² on WARP; default pictures byte for byte the same; its results are recorded. **Stage 3c built** (2026-12-18, branch `renderer-3c`): `compareRenders`, what an edit changed in one document, on the CPU. The plan's depth tolerance (1e-5 of the depth) called another triangulation a change in 5 of 9 views. A depth now changes when the point moves along the surface's normal by more than 1/32 of a pixel's footprint, and normals are required. The frame is untouched; its results are recorded. **Stage 4a built** (2026-12-18, branch `renderer-4a`): the sun's map drawn by groups of up to 16 casters (`render/lights/cast_groups`), each with a bundle, through `cast.slang` and a layout of its own; `UniformRecords`; the counts `castGroups`, `castersDrawn` and `shadowMaps`. B5 and B6 both came out yes, so the sun's map is byte for byte the same; `rules_cast` checks every row of the plan's table. Default pictures byte for byte the same; times within 3% with 100 and 1,000 boxes; its results are recorded. **Stage 4b built** (2026-12-18, branch `renderer-4b`): point light shadows through cubes fitted to the casters (`render/lights/cube_shadow`, the pass `local_shadows`), `pointShadowSize`, `shadowedLights`, the coarse-map warning, and objects left out of shadows (`render.ObjectShadows`, `render.object.setCastShadows`). B7 found that grazing light under about 9° shadows its own surface without a rasterizer bias, so the cubes have the plan's fallback, a slope bias of −1.5. Point lights in documents now cast shadows, as the owner accepted; every other default picture and the sun's map are byte for byte the same. The RTX 5050 takes 11 ms with 16 lights; WARP misses the plan's limits (16 lights 542 ms against 250, one light +21 ms against 14), which the owner accepted (2026-12-19); its results are recorded. **Stage 5 built** (2026-12-19, branch `renderer-5`): accumulated frames, `settings.accumulate` (1 to 4,096) and `result.samples`: one sample a submit with R2 shifts and turned AO, running sums in the passes `average` and `average_lines`, and data outputs from sample 0. B8 held the plan's way (a wait every 8th submit) on both adapters at 4096². At N = 1 every picture and all 62 dump files are byte for byte the same; 64 samples with a shadowed point light at 512² take 0.87 s on WARP (limit 1.5 s) and 7.8 ms on the RTX 5050; its results are recorded. **Stage 6a built** (2026-12-19, branch `renderer-6a`): the light block's units, `illuminance`, `luminousIntensity` and `luminance` in place of one `intensity` (payload version 2; version 1 files read into the kind's member), with `intensity` kept for scripts as a Private member without storage; every picture and all 62 dump files are byte for byte the same; its results are recorded. **Stage 6b built** (2026-12-19, branch `renderer-6b`): area lights (rectangle or disc, in candela or nits), spheres and spots, by linearly transformed cosines from a table that `tools/fit_ltc` makes; payload version 3; a third program version, `Sized`, so other frames run none of it; shadows from the light's centre, with a spot's cube fitted to its cone. Every test is within the plan's tolerances, all 62 dump files are byte for byte the same, and 16 shadowed rectangles take 243 ms at 512² on WARP (limit 400; the owner accepted the time, 2026-12-19); its results are recorded. **Stage 6c built** (2026-12-19, branch `renderer-6c`): soft shadows in accumulated frames, of lights with a size and of a sun with an `angle`: each sample casts from another point of the light, and the light is the formula less what is blocked (highlights by a ratio of sums). B9 and B10 held without their fallbacks; every shadow is within the plan's limits against integration, and where the whole error is over them, at grazing views, an open light's is too. All 62 dump files are byte for byte the same; 64 samples with 16 panels at 512² take 9.9 s on WARP (limit 20) and 0.12 s on the RTX 5050; the owner accepted the time and the error at grazing views (2026-12-19); its results are recorded. **Stage 6d built** (2026-12-19, branch `renderer-6d`): `hdrPath`, the picture's linear radiance as a Radiance `.hdr`, with `result.hdrToNits` as the scene's lights are already exposed in it, and `transparent`, a picture with straight alpha for laying over another. With neither, all 62 dump files are byte for byte the same; its results are recorded. **Stage 7 built** (2026-12-19, branch `renderer-7`): `environmentShadows`, shadows from the environment in accumulated frames: each sample draws a map of the sun's kind along a direction picked by the picture's brightness, and the diffuse light is the irradiance less what is blocked. B11 found that the plan's 64 × 32 copy and its limit took up to 59% of the light, so directions come from the picture itself and nothing is limited. On in "studio", whose pictures with more than one sample change (the owner accepted both, 2026-12-20); every other picture is byte for byte the same; its results are recorded. **The plan's stages are all built.** The cut view is built too ([plan](plans/2026-12-19-cut-view.md), approved 2026-12-19; stage 1, the geometry without a GPU, built on branch `cut-view-1`; **stage 2 built** (2026-12-20, branch `cut-view-2`): `settings.cut` and `cutAt`, filled cut faces and overlaps in colors of their own, `isCut`, `cutAreas` and `overlaps`; with the cut off all 62 dump files are byte for byte the same; its outcome is in the plan). What is left of C5 is the open rooms (the next row) and scattering, which waits for C4b and needs a plan of its own |
| C5 | [The cut view leaves rooms open](plans/2026-12-20-cut-view-open-rooms.md) | §8 | UberTopo's command to mark a space | built (2026-12-20, branch `open-rooms`, draft 3), pressure-tested twice |
| C5 | [Drawing through coredcc's render geometry](plans/2026-12-21-render-geometry-source.md) | §8 | UberTopo's B3 | built (2026-12-21, branch `render-geometry-source`), pressure-tested: any data block with render geometry is drawn, and `complex_source.cc` is gone |
| C5 | [Subsurface scattering](plans/2026-12-21-subsurface-scattering.md) | §8 | C4b | draft 2, pressure-tested; the owner answered its questions (2026-12-21); stage 0 done; B12 to B15 and B17 done (2026-12-21); the owner chose 24 taps a frame, 12 a sample, and full size on every adapter (2026-12-22); **stage 1 built** (2026-12-22, branch `scatter-stage1`): the members, the nodes' inputs and the split, all 104 dump files byte for byte the same, B18 0.4% slower on WARP; **stage 2 built** (2026-12-22, branch `scatter-stage2`): the passes `scatter_light` and `scatter_blur`, the settings, counts and warning; off, all 104 dump files byte for byte the same; the edge within 1.5% of the profile; the base color after the blur by default (owner, 2026-12-22, from B16); **stage 3 built** (2026-12-22, branch `scatter-stage3`): the guide's "Scattering", `scatter.test.ts`, a before and after picture, and the cost (WARP 46 → 154 ms with 100 scattering boxes at 512², the RTX 5050 within noise). **The plan is done** |
| C5 | [The active UV set](plans/2026-12-22-active-uv-set.md) | §8 | C4b, coredcc's active attributes (A3b) | built (2026-12-22, branch `active-uv-set`), pressure-tested: an empty UV Map and an unlinked Flat read each model's active set; a change reads that mesh again and compiles nothing |
| C5 | [Drawing script objects' own geometry](plans/2026-12-22-script-object-geometry.md) | §8 | coredcc's foreign object types (at `868c6cf`) | built (2026-12-22, branch `script-object-geometry`), draft 2, pressure-tested; the owner approved it with `lookAt` included and cameras left out (2026-12-22): script objects drawn, with materials, shadows and `lookAt`; a script's error skips only its object; renders and edits from inside its slots refused. Open item 2's drawing half; rebased onto coredcc `e4f03c5`, whose `hostGate` refuses first (2026-12-23). coredcc's half, script data types, wasn't built (coredcc `cc1ed79`), so nothing follows |
| C5 | [Point light shadows: fewer draws, faster tests](plans/2026-12-22-cube-shadow-speed.md) | §8 | — | draft 2, pressure-tested; approved (2026-12-22, forgedcc#58); **part 1 built** (2026-12-22, branch `cube-tests-speed`): the cube cases' output and pictures the same, 8-22 s each instead of up to 142 s; **part 2 built** (2026-12-22, branch `cube-draws`): a cube face draws only the casters it sees, 4,096 → 1,857 draws and 390 → 310 ms on WARP with 16 lights. **The plan is done.** Open item 8 of `2026-12-22-open-items.md`, forgedcc-2's |
| SG | [UberTopo geometry editable by script](plans/2026-12-22-script-geometry.md) | §7, §8, §10, §14 | UberTopo and coredcc masters | draft 2, pressure-tested; approved, every decision as recommended (2026-12-23); **stage 0 done** (2026-12-23): the first build at the branches' pins and its tests; **stages 1 and 2 built** (2026-12-23, UberTopo `1985c69`): live members, topology views, the TS iterators and `pickKey`, a 100,000-face walk in 243 ms; **stage 3 built** (2026-12-23, UberTopo `90510ed`): `ubertopo.complex.make` from arrays, the spike facades on it with their ids, `hostGate` in the facades, `makeComplex`; all 104 dump files byte for byte the same on both adapters; **stage 4 built** (2026-12-23, UberTopo `6ee34a3`): `ubertopo.complex.setPositions` and `Editor::set_positions`, `setPositions` in TS, every input of make and setPositions not remembered (a stage 3 bug); **stage 5 built** (2026-12-23, UberTopo `dab957a`): `listColumns`, `addColumn`, `setColumn`, `readColumn`, and in TS `ensureColumn`, `setColumn`, `readColumn`, `uvCoords`; **stage 6 built** (2026-12-23, UberTopo `10dd070`): the operators `box`, `prism`, `extrude` and `cutHole` (run part in `ops/`, commands, TS), and a house built and drawn by script; **stage 7 built** (2026-12-23, coredcc `a336552`, UberTopo `1fc7b77`): a script's object types saved with the document through `save` and `load`, the strict-kit check first in script registrations (G30), and the doc faults; **stage 8 built** (2026-12-23, coredcc `d27b842`): `undoGroup`, `withInteractive` and `recover`, `core.group` registered by core under strict kits, and the guide [`scripting-geometry.md`](scripting-geometry.md). **Done** (2026-12-23): reviewed by the owner and merged to the masters, UberTopo `943f5e7` and coredcc `ee1aa47`, the strategy's edits with them (D11) |
| C7 | [Several materials in one object](plans/2026-12-24-object-materials.md) | §7, §8 | coredcc's mesh materials (`172d291`) | in progress: draft 2, pressure-tested, written by `forge-planner`; the owner approved it with its three recommendations (2026-12-24); stage 0, the coredcc pin, merged (2026-12-24, [forgedcc#92](https://github.com/joeedh/forgedcc/pull/92)); stage 1, the render world, cache, passes and cut, merged (2026-12-25, [forgedcc#94](https://github.com/joeedh/forgedcc/pull/94)); stage 2, the kit's slot, command and rule, merged (2026-12-25, [forgedcc#93](https://github.com/joeedh/forgedcc/pull/93)); **stage 3 built** (2026-12-25, branch `forgedcc/materials-extract`): a render draws each named part with the material that its name means, warnings, `objectMaterials`, `materials` in `document.summary`, and the guide [`materials.md`](materials.md); documents without names draw byte for byte the same. Complexes have no names yet: that is UberTopo's |
| K1 | [Generated buildings](plans/2026-12-25-generated-output.md) | §8 | [UberTopo#21](https://github.com/joeedh/UberTopo/pull/21), [UberTopo#24](https://github.com/joeedh/UberTopo/pull/24); C7 | in progress: stage 3 of UberTopo's plan merged (2026-12-25, #101): buildings drawn from a script's document. Stage 4 built (2026-12-25, branch `procedural-generated-faces`): keys for their faces, and their rooms in the cut view; merged, #108. Stage 5, wires, built (2026-12-26, branch `procedural-wires`). Open: poles and a building's parts as copies |
| C8 | [Drawing many copies of one mesh](plans/2026-12-25-draw-instances.md) | §7, §8 | coredcc's instances (`172d291`); C7, K1 | draft 2, pressure-tested (2026-12-25), written by `forge-planner`; approved by the owner with both recommendations (2026-12-25); **stage 1 built** (2026-12-25, branch `forgedcc/draw-instances-renderer`): the renderer draws lists of copies in worlds made by hand, the speed limits met (3% on the RTX 5050 only when frames at the same GPU clock are compared), all 104 dump files byte for byte the same on both adapters; **stage 2 built** (2026-12-26, branch `forgedcc/draw-instances-extractor`): lists of copies from a document's blocks, with materials by name, warnings and `instances` in `document.summary`. No kit gives such lists yet: that is UberTopo's; **stage 3 built** (2026-12-26, branch `forgedcc/draw-instances-picking`): `instanceAt`, copies compared by key, and outlines, cavity and scattering that tell touching copies apart. `faceAt` on a copy needs changes in coredcc and UberTopo (section 14); **stage 4 built** (2026-12-26, branch `forgedcc/cut-copies`, [results](plans/2026-12-26-copies-in-the-cut-view.md)): the cut view cuts up to 4,096 copies as it cuts objects, with keys, areas and overlaps. **stage 5 built** (2026-12-26, branch `forgedcc/bounced-copies`, [plan and results](plans/2026-12-26-copies-in-bounced-light.md)): copies block bounced light, get it and give it, with one ray tree for each mesh |
| C9 | [Normal maps and height maps](plans/2026-12-26-normal-and-height-maps.md) | §8 | C4b | approved (2026-12-26). All three stages are built: the Normal Map node and Principled's Normal input (#123), the Bump node (#127), and roughness at a distance with [the guide](rendering/surfaces.md#relief-from-normal-and-height-maps) (#128) |
| C10 | [Sun shadows on large objects](plans/2026-12-26-sun-shadows-on-large-objects.md) | §8 | C5 | done: draft 2, pressure-tested, written for `forge-planner`; approved by the owner with both recommendations (2026-12-26). **Stages 1** (four maps in the quarters of today's one, where texels are coarse) **and 2** (the setting `sunShadowSplit`: automatic, always or never) **are built** (2026-12-26, branch `forgedcc/sun-shadows`), merged, [forgedcc#131](https://github.com/joeedh/forgedcc/pull/131); **stage 3**, many objects, is built (2026-12-26, branch `forgedcc/sun-shadows-many`): with 10,000 boxes the split fit takes 5 ms in place of 12, and no picture changes. **The plan is done** |
| H1 | [Headless mode with a remote protocol](plans/2026-12-23-headless-mode.md) | §10 | SG | done: approved by the owner (2026-12-23); all stages built (2026-12-23): documents, commands, paths, undo, scripts, checkpoints, restarts, the time limit, `render`, `document.summary`, [the guide](headless.md), cutting objects that share a complex, and the document's collection `scenes`; merged (2026-12-23), [forgedcc#66](https://github.com/joeedh/forgedcc/pull/66) |
| H3 | [Large scenes: faster headless requests](plans/2026-12-23-large-scene-speed.md) | §10 | H1 | done: asked for by the owner (2026-12-23); draft 2, pressure-tested; stages 1 and 2 merged (2026-12-23), [coredcc#17](https://github.com/joeedh/coredcc/pull/17) and [UberTopo#6](https://github.com/joeedh/UberTopo/pull/6); stage 4 (lists, hiding, cut lists) merged, [forgedcc#69](https://github.com/joeedh/forgedcc/pull/69); stage 3 (the headless mode's copies) merged, [forgedcc#70](https://github.com/joeedh/forgedcc/pull/70). **The plan is done**; what is left is drawing, see [the report on packing meshes](research/2026-12-24-mesh-gpu-packing.md) |
| H4 | [Packing meshes into shared GPU buffers](plans/2026-12-24-mesh-gpu-packing.md) | §8 | H3 | done: draft 2, pressure-tested, approved by the owner without merged draws (2026-12-23); the lookups before it are merged, [forgedcc#74](https://github.com/joeedh/forgedcc/pull/74); stage 1 (ranges and the page plan, no GPU) merged (2026-12-24), [forgedcc#78](https://github.com/joeedh/forgedcc/pull/78); stage 2 (the cache draws from pages) merged (2026-12-24), [forgedcc#79](https://github.com/joeedh/forgedcc/pull/79): with 4,000 boxes, a first cut takes 0.70 s in place of 1.81 on an RTX 5050 and 1.18 in place of 2.60 on WARP, and memory after four cuts is 1.9 GB in place of 9.8 |
| H5 | [A faster first picture](plans/2026-12-23-renderer-startup.md) | §10 | H1 | done: asked for by the owner (2026-12-23); draft 2, pressure-tested; all stages built (2026-12-23): compiled programs, Dawn's blobs and WARP's prefiltered cube kept on disk. First picture 7.4 to 0.6 s on WARP, 6.2 to 1.1 s on an RTX 5050; merged (2026-12-24), [forgedcc#76](https://github.com/joeedh/forgedcc/pull/76) |
| C6 | [Bounced light](plans/2026-12-24-bounced-light.md) | §8 | C5 | draft 3; draft 1 was pressure-tested (2026-12-24); stage 0 done, its limit met (2026-12-25); stage 1, the CPU part, built (2026-12-25, branch `forgedcc/bounced-light`; its outcome is in the plan); stage 2, the renderer, built (2026-12-25, branch `forgedcc/bounced-light-renderer`); stage 3, the settings for scripts and the headless mode, and [the guide](rendering/bounced-light.md), built (2026-12-25, branch `forgedcc/bounced-light-settings`) |
| H6 | [forgedcc as an MCP server](plans/2026-12-24-mcp-server.md) | §10 | H1 | done: the owner approved stages 1 to 3 and the official SDK (2026-12-24); stages 1 (#83) and 2 (#84: cancelled calls, three ends in a row, unsaved work) are merged; stage 3 (`guide` and `script_api`) and stage 4 (a trial with Sonnet: three modeling tasks, all done right, and what it changed in the guide) are merged (#85). **The plan is done** |
| H7 | [C++ plugins](plugins.md), stages 4 and 5 of [coredcc's plan](https://github.com/joeedh/coredcc/blob/master/docs/plans/2026-12-26-cpp-plugins.md) | §10 | coredcc's and UberTopo's plugins (pinned below) | stages 4 and 5 built (2026-12-26). Stage 4: `forgedcc.node` exports its symbols, and scripts build, load, replace and remove plugins. Stage 5 (branch `forgedcc/plugin-methods`): `plugin.load`, `list`, `remove` and `info` in the headless mode and as MCP tools, `cancel`, plugins loaded again after a crash, and the guide for clients; merged, [forgedcc#116](https://github.com/joeedh/forgedcc/pull/116). The trial with a model worked, and the guide was corrected by it, [forgedcc#118](https://github.com/joeedh/forgedcc/pull/118). **The plan is done** |
| H2 | [The agent harness](plans/2026-12-23-agent-harness.md) | §7, §10, §14 | H1 | put off by the owner (2026-12-23) |
| D1 | [path.ux: model hook, drag signals, unit text](plans/2026-12-15-d1-pathux-model-hook.md) | §12 | — | done (2026-12-16): [path-controller#4](https://github.com/joeedh/path-controller/pull/4) and [path.ux#29](https://github.com/joeedh/path.ux/pull/29) are merged; the spike uses `formatAs`, with the path.ux fix it needed, [path.ux#30](https://github.com/joeedh/path.ux/pull/30), merged too; not a design task ("Visual design" below) |

## UberTopo `26fd24b` (pinned 2026-12-27, its master)
- UberTopo `129f80c` to `26fd24b` (1 commit, [UberTopo#30](https://github.com/joeedh/UberTopo/pull/30)): the wires test builds with cl. coredcc, litestl
  and `UBERTOPO_COREDCC_TAG` are unchanged.

## UberTopo `129f80c` (pinned 2026-12-26, its master)
- UberTopo `5dad843` to `129f80c` (8 commits, [UberTopo#29](https://github.com/joeedh/UberTopo/pull/29)). coredcc, litestl and `UBERTOPO_COREDCC_TAG` are
  unchanged.
  - **Power lines have wires:** a generated block lists them as copies of thin tubes. They are drawn, cut and lit as other copies are.
  - **Other numbers in a pick on a generated object:** a face has the instance -1 and its number in the picture; an instance of 0 or more is a wire.
    `pickKey` needed no change, and gives undefined on a wire.
- forgedcc's changes for it: ["Stage 5: wires"](plans/2026-12-25-generated-output.md#stage-5-wires).
- Checked: `scene_generated`, `scene_instances`, `render_instances`, `cut_instances`, `render_cut_copies`, `render_bounced_copies`, `host_generated` and
  `forgedcc_procedural`; before the last rebase also `cut_view`, `render_cut` and `forgedcc_headless`. The other tests, MSVC and Debug are left to CI.

## UberTopo `5dad843` (pinned 2026-12-26, its master)
- UberTopo `379e96a` to `5dad843` (41 commits, [UberTopo#28](https://github.com/joeedh/UberTopo/pull/28)). coredcc, litestl and `UBERTOPO_COREDCC_TAG` are
  unchanged, and forgedcc needed no change to its code.
  - **Procedural graphs can make ground with a road in it:** one solid body with smooth faces, from heights in the new block `ubertopo.Heights`.
    UberTopo's guide is `docs/design/procedural-terrain.md`.
  - A tile of 2 km takes 1.3 s to generate on smooth hills and about 3.9 s on bumpy ground, which the owner accepted (UberTopo's PD-038).
- Checked: `scene_generated`, `host_generated`, `forgedcc_procedural`, `forgedcc_script_geometry`, `forgedcc_headless`, `forgedcc_mcp` and `forgedcc_smoke`.
  The guide's example was run and drawn through the headless mode, by hand. No test here draws such ground yet. The other tests, MSVC and Debug are left to CI.

## UberTopo `379e96a`, coredcc `0e08c45` (pinned 2026-12-26, masters)
- UberTopo `a54a1fb` to `379e96a` ([UberTopo#27](https://github.com/joeedh/UberTopo/pull/27)), coredcc `9359ccc` to `0e08c45` (10 commits, one of them code,
  [coredcc#28](https://github.com/joeedh/coredcc/pull/28)). litestl `818e036` and `UBERTOPO_COREDCC_TAG` are unchanged, and forgedcc needed no change to its code.
  - Reading an element by its key no longer builds the whole index each time on a complex that was just made or opened.
  - A command that writes to a complex past its editor can't be undone any more, and undo says so. It used to report success and change nothing.
  - Linking `forgedcc.node` again takes 3.7 s in all. The step after the link took about 10 s by itself before.
- Checked: `forgedcc_plugins`, `forgedcc_headless_plugins`, `forgedcc_mcp_plugins`, `forgedcc_script_geometry`, `plugin_build`, `plugin_host_step`,
  `test_plugin_registry`, `test_edit_find_id` and `test_dcc_outside_writes`. The other tests, MSVC and Debug are left to CI.

## UberTopo `a54a1fb`, coredcc `9359ccc` (pinned 2026-12-26, masters)
- UberTopo `226d7cd` to `a54a1fb` (9 commits, 3 of them code), coredcc `172d291` to `9359ccc` (25 commits, 7 of them code). litestl `818e036` is unchanged, and
  `UBERTOPO_COREDCC_TAG` moves to `9359ccc`. They bring compiling and loading C++ plugins, and UberTopo's build handler for them ([plugins.md](plugins.md)).
- Commands can be replaced and removed while a program runs. forgedcc needed no change to its code, only to its test policy: coredcc's `test_plugin_host` is a
  program that a test of another name runs (`FORGEDCC_TEST_PROGRAMS`).
- Checked: `forgedcc_plugins`, `forgedcc_smoke`, `forgedcc_script_geometry`, `forgedcc_headless`, `forgedcc_mcp`, `plugin_build` and `test_plugin_registry`. The other
  tests and MSVC are left to CI.

## UberTopo `226d7cd` (pinned 2026-12-25, its master)
- UberTopo `8a77da1` to `226d7cd` (6 commits). coredcc and litestl are unchanged.
  - References to generated faces, their properties and the spaces of generated bodies (`dcc/proc/generated_faces.h`, [UberTopo#24](https://github.com/joeedh/UberTopo/pull/24)).
  - `/bigobj` for its benchmarks under MSVC (UberTopo#22), so forgedcc's own block for that is gone.
- Checked with the branch's tip `053e3de`, which has the same source files of the libraries: `scene_generated`, `cut_view`, `host_generated`,
  `render_extract` without the UV cases, `forgedcc_procedural`, `forgedcc_script_geometry`, `forgedcc_headless`, `forgedcc_mcp` and `forgedcc_smoke`. The other tests and MSVC are left to CI.

## UberTopo `8a77da1` (pinned 2026-12-25, its master)
- UberTopo `1deab9a` to `8a77da1` (14 commits, [UberTopo#21](https://github.com/joeedh/UberTopo/pull/21) and a time limit in `test_open_edges`).
  `UBERTOPO_COREDCC_TAG` moves to `172d291`, the coredcc that forgedcc pins already.
- It brings the kit `ubertopo.procedural`, the block `ubertopo.Generated`, `dcc::Generators` and the kept documents that forgedcc's tests load.
- Checked: `scene_generated`, `host_generated`, `host_kits`, `host_scenes`, `cut_view`, `forgedcc_procedural`, `forgedcc_headless` and `forgedcc_mcp`. The other tests and MSVC are
  left to CI.

## UberTopo `1deab9a` (pinned 2026-12-25, its master)
- UberTopo `5a899c7` to `1deab9a` (29 commits). coredcc `172d291`, litestl `818e036` and `UBERTOPO_COREDCC_TAG` `9f51321` unchanged.
  - **Open edges and `addFace`** ([UberTopo#19](https://github.com/joeedh/UberTopo/pull/19)), asked for in [the MCP server's
    plan](plans/2026-12-24-mcp-server.md), "For the UberTopo session". `ubertopo.complex.validate` gives the open edges and the loops they form, and
    `ubertopo.complex.addFace` makes a face over such a loop. forgedcc's script library has it as `addFace`. An `Invalid` refusal of any operator says
    what the validation found.
  - **Fences, noise walls and power lines** for procedural graphs ([UberTopo#18](https://github.com/joeedh/UberTopo/pull/18)).
    forgedcc uses none of it yet.
- Checked: `forgedcc_smoke`, `host_kits`, `host_scenes`, `forgedcc_script_geometry`, `forgedcc_headless` and `forgedcc_mcp`, the last three with tests of the new
  commands.
  - UberTopo's `test_open_edges`, `test_ops_add_face`, `test_dcc_ops` and `test_dcc_validate` on the pull request's last commit.
  - The other tests and MSVC are left to CI.

## coredcc `172d291` (pinned 2026-12-24, its master)
- coredcc `9f51321` to `172d291` (28 commits, 10 of them code). UberTopo `5a899c7`, litestl `818e036` and `UBERTOPO_COREDCC_TAG` `9f51321` unchanged:
  forgedcc's coredcc only has to contain that tag. It is stage 0 of [several materials in one object](plans/2026-12-24-object-materials.md).
  - **Several materials in one mesh:** a block's `fill` can write a material number for each triangle, and its `materialNames` says what the numbers are
    called. `GeometryBuffers::groupedIndices` sorts the triangles by number, and `geometryMaterialNames` gives the names without a mesh. A script's object
    type can do the same. coredcc's `docs/mesh-materials.md` is the guide.
  - **Instances:** `RenderInstances`, a block that draws a few meshes at many places, with picking (`InstanceIndex`, `PickHit::instanceKey`). coredcc's
    `docs/render-instances.md` is the guide.
  - **More comments on script functions,** which the MCP server's `script_api` shows. `run`'s now says that an input that isn't given can have the value of an
    earlier run.
  - forgedcc needed no change to build and pass. It reads `indices()` as before, so an object with numbers is still drawn with its one material, and
    instances aren't drawn.
- Checked with UberTopo at `8045356`, which differs from `5a899c7` only in a compiler flag for MSVC: `forgedcc_script_geometry`, `render_extract_*`, `render_read_mesh_*`, `scene_unreadable`, `host_kits`, `host_scenes`, `renderkit_*`, and
  UberTopo's `test_dcc_render`, `_pick`, `_region`, `_spatial`, `_serialize`, `_repeated_save`, `_make`, `_columns`, `_face_rows` and `_layouts`.
  - Checked with UberTopo still at `9ebcf9f`: `forgedcc_smoke`, `forgedcc_headless`, `forgedcc_mcp` and `forgedcc_render_dump` on WARP.
  - 103 of the dump's 104 files have the hashes in `sha256_before_scattering.txt`. `materials_studio_display.png` differs because the preset `studio` has had a
    light of its own since `3501e97`. With the old sun and environment set by hand, it has the old hash too.
  - The other tests and MSVC are left to CI. The dump wasn't run on hardware.

## UberTopo `5a899c7` (pinned 2026-12-25, its master)
- UberTopo `8045356` to `5a899c7` (1 commit, [UberTopo#17](https://github.com/joeedh/UberTopo/pull/17)). coredcc `9f51321`, litestl `818e036` and `UBERTOPO_COREDCC_TAG`
  `9f51321` unchanged.
  - **`/bigobj` for every dcc test under MSVC.** `test_dcc_region.cc` and `test_dcc_serialize.cc` had grown past `cl`'s section limit (C1128), and
    the MSVC job failed to build them on `8045356` (run 51741618669).
- Checked: both objects compile in a native-msvc build, and `/bigobj` is on every dcc test's compile line. Nothing else changed; the rest is left to CI.

## UberTopo `8045356` (pinned 2026-12-24, its master)
- UberTopo `9ebcf9f` to `8045356` (1 commit, [UberTopo#16](https://github.com/joeedh/UberTopo/pull/16)). coredcc `9f51321`, litestl `818e036` and `UBERTOPO_COREDCC_TAG`
  `9f51321` unchanged.
  - **`ubertopo.complex.overlaps`** finds objects that run into each other, asked for in [the MCP server's plan](plans/2026-12-24-mcp-server.md), "For the UberTopo
    session". [The guide](headless.md) says how to read its answer, and the MCP server's instructions name it.
- Checked: `forgedcc_headless` (a new test runs the command), `forgedcc_mcp`, `forgedcc_smoke`, `forgedcc_script_geometry`, UberTopo's `test_overlap` and
  `test_dcc_overlaps`, and the scenes of the trial with a model: the office gives its 4 planted overlaps in 59 ms, and the repaired office and the
  houses give none. The other tests and MSVC are left to CI.

## UberTopo `9ebcf9f` (pinned 2026-12-24, its master)
- UberTopo `6a963fe` to `9ebcf9f` (19 commits, [UberTopo#15](https://github.com/joeedh/UberTopo/pull/15)). coredcc `9f51321`, litestl `818e036` and `UBERTOPO_COREDCC_TAG`
  `9f51321` unchanged.
  - **The simple building:** a procedural graph makes a building with storeys, windows, a door and a parapet or a pitched roof. The ops are in the new
    library `ubertopo_shape`; UberTopo's `docs/design/procedural-buildings.md` is the guide.
  - forgedcc uses none of it yet: `forgedcc.node` doesn't link the new library, and the build had nothing to relink.
- Checked: `host_kits`, `host_scenes`, `renderkit_*`, UberTopo's `test_dcc_make` and `test_dcc_proc_*` for buildings, shapes, enums, placements and the bridge.
  `forgedcc_smoke` and `forgedcc_script_geometry` were skipped (their npm packages weren't installed here) and are left to CI, as are the other tests and MSVC.
  UberTopo's full CI run passed on the pull request's last commit.

## UberTopo `6a963fe`, coredcc `9f51321` (pinned 2026-12-24, masters)
- UberTopo `1ce7eae` to `6a963fe` (3 commits, [UberTopo#14](https://github.com/joeedh/UberTopo/pull/14)): an enum can be a socket of a procedural graph, and
  `register_proc_graphs` registers the socket types itself. `UBERTOPO_COREDCC_TAG` `bd20970` to `9f51321`. litestl `818e036` unchanged.
- coredcc `bd20970` to `9f51321` (14 commits, 5 of them code): enum socket types and payload socket types registered by name, and edits inside a stored
  list that no longer fits its definition are refused. forgedcc uses none of it yet.
- Checked: `forgedcc_smoke`, `forgedcc_script_geometry`, `host_kits`, `host_scenes`, `renderkit_*`, UberTopo's `test_dcc_proc_*` and `test_dcc_make`. The other
  tests and MSVC are left to CI. UberTopo's full CI run passed on the pull request's commit.

## UberTopo `1ce7eae` (pinned 2026-12-24, its master)
- UberTopo `e7ff0b0` to `1ce7eae` (22 commits). coredcc `bd20970`, litestl `818e036` and `UBERTOPO_COREDCC_TAG` `bd20970` unchanged.
  - **The placement record** ([UberTopo#13](https://github.com/joeedh/UberTopo/pull/13)): frames, prototypes with named connectors, the ops `place.*`, and `read_assembly`, which lists the
    instances for a host. forgedcc uses none of it yet.
  - **Ids are sorted once, and faster** ([UberTopo#12](https://github.com/joeedh/UberTopo/pull/12)), which speeds up procedural graphs with many rows.
  - **Loading a complex checks its coordinates** ([UberTopo#11](https://github.com/joeedh/UberTopo/pull/11)): a saved stream with a position that isn't finite or is larger than 2^200 is
    refused, and a coordinate below 2^-150 is read as 0, which changes the content hash.
- Checked: `forgedcc_smoke`, `forgedcc_script_geometry`, `host_kits`, UberTopo's `test_proc_*`, `test_dcc_proc_*`, `test_topo_legacy`, `test_dcc_make`, `test_dcc_ops` and
  `test_dcc_positions`. The other tests and MSVC are left to CI. When it was pinned, the full CI run on UberTopo's master hadn't finished.

## UberTopo `e7ff0b0` (pinned 2026-12-24, its master)
- UberTopo `6927c5b` to `e7ff0b0` (31 commits). coredcc `bd20970`, litestl `818e036` and `UBERTOPO_COREDCC_TAG` `bd20970` unchanged.
  - **The evaluator core** ([UberTopo#10](https://github.com/joeedh/UberTopo/pull/10)): lists, grids of samples, `switch`, a cache with a limit, and tables of rows for
    procedural graphs. forgedcc uses none of it yet.
  - **Coordinates are checked** ([UberTopo#9](https://github.com/joeedh/UberTopo/pull/9)): a position that isn't finite or is larger than 2^200 is refused with `BadCoordinate`, and
    a size below 2^-150 is stored as 0. This also holds for a script's `makeComplex` and `setPositions`.
  - **`FaceGrid` has levels of cells,** so a very large face takes at most 64 cells for each triangle.
- Checked: `forgedcc_smoke`, `forgedcc_script_geometry`, `host_kits`, UberTopo's `test_proc_*`, `test_dcc_proc*`, `test_dcc_make`, `test_dcc_ops` and `test_dcc_positions`. The other
  tests and MSVC are left to CI.

## UberTopo `6927c5b` (pinned 2026-12-23, its master)
- UberTopo `a10b843` to `6927c5b` (31 commits, [UberTopo#7](https://github.com/joeedh/UberTopo/pull/7) and [UberTopo#8](https://github.com/joeedh/UberTopo/pull/8)): the
  graph evaluator `proc/`, its bridge from coredcc's `GraphDef` in `dcc/proc/`, and the procedural decisions PD-010 to PD-012. coredcc `bd20970`,
  litestl `818e036` and `UBERTOPO_COREDCC_TAG` `bd20970` unchanged. forgedcc uses none of the new code yet.
- Checked: `forgedcc_smoke`, `forgedcc_script_geometry`, `host_kits`. The other tests and MSVC are left to CI.

## UberTopo `a10b843`, coredcc `bd20970` (pinned 2026-12-23, masters)
- UberTopo `9c8af43` to `a10b843` (1 commit, [UberTopo#6](https://github.com/joeedh/UberTopo/pull/6)): a repeated save writes a complex's stream
  again while nothing changed. `UBERTOPO_COREDCC_TAG` `01aa33a` to `bd20970`. litestl `818e036` unchanged.
- coredcc `e4f03c5` to `bd20970` (11 commits, 2 of them code, [coredcc#17](https://github.com/joeedh/coredcc/pull/17)): `SaveOptions::repeated`, and an
  audit of what providers keep, which is on in Debug builds.
- Checked: `forgedcc_headless`, `forgedcc_smoke`, `host_kits`, `test_dcc_repeated_save`. The other render tests, UberTopo's and coredcc's own tests and
  MSVC are left to CI.

## UberTopo `9c8af43` (pinned 2026-12-23, its master)
- UberTopo `9690290` to `9c8af43` (6 commits, [UberTopo#5](https://github.com/joeedh/UberTopo/pull/5)); coredcc `e4f03c5`, litestl `818e036` and
  `UBERTOPO_COREDCC_TAG` `01aa33a` unchanged.
  - **New commands:** `ubertopo.complex.validate` and `ubertopo.complex.contentHash`.
  - **`thickness`, `thicknessAt` and `clearance` leave out an output that has no value,** in place of -1, 0 or (0, 0, 0). forgedcc compared
    none of them with -1.
- Checked: `forgedcc_headless` (a new test runs the new commands), `forgedcc_smoke`, `forgedcc_script_geometry`, `host_kits`. UberTopo's own tests, the
  other render tests and MSVC are left to CI.

## UberTopo `943f5e7`, coredcc `ee1aa47` (pinned 2026-12-23, masters)
- The merge of the script geometry branches to the masters ([the plan](plans/2026-12-22-script-geometry.md), §9,
  "The merge"). litestl `818e036` and `UBERTOPO_COREDCC_TAG` `01aa33a` unchanged.
  - UberTopo `1fc7b77` to `943f5e7`: a merge of the branch with master's seven commits of the clearance plan
    (`ubertopo.complex.clearance`, `thickness`, `thicknessAt`).
  - coredcc `d27b842` to `ee1aa47`: a merge of the branch with master's `40ec190`, two lines of the strategy.
- Checked: the affected dcc tests, master's clearance and thickness dcc tests among them, `forgedcc_script_geometry`
  and `forgedcc_smoke`. UberTopo's and coredcc's CI run on the push to master.

## coredcc `d27b842` (pinned 2026-12-23, the script geometry branch)
- Stage 8 of [the script geometry plan](plans/2026-12-22-script-geometry.md). UberTopo `1fc7b77` and litestl `818e036`
  unchanged.
  - coredcc `a336552` to `d27b842` (2 commits): undo groups for scripts and `core.group` under strict kits; then the
    MSVC C4458 fix in `test_bind_object_save`.
- Checked as the plan's stage 8 says (its outcome). coredcc's CI passed at `d27b842` (run 51340090379), MSVC
  included.

## UberTopo `1fc7b77`, coredcc `a336552` (pinned 2026-12-23, the script geometry branches)
- Stage 7 of [the script geometry plan](plans/2026-12-22-script-geometry.md), on the `forgedcc/script-geometry` branches.
  litestl `818e036` unchanged.
  - coredcc `9ce40e5` to `a336552` (1 commit): script object types save and load, G30, `script-hosts.md`'s faults.
    `UBERTOPO_COREDCC_TAG` (`01aa33a`) is still an ancestor.
  - UberTopo `10dd070` to `1fc7b77` (1 commit): `register_complex`'s comment.
- Checked as the plan's stage 7 says (its outcome). coredcc's CI was dispatched on the branch; MSVC is left to CI.

## UberTopo `cee8a82`, coredcc `9ce40e5`, litestl `818e036` (pinned 2026-12-23, the script geometry branches)
- Stage 0 of [the script geometry plan](plans/2026-12-22-script-geometry.md). Both are the `forgedcc/script-geometry`
  branches, not the masters: this task changes UberTopo and coredcc there (the plan's D13), and they reach their masters
  at its end (D11).
  - UberTopo `8780c56` to `cee8a82`: `bde3e51` moves `UBERTOPO_COREDCC_TAG` to coredcc `01aa33a`; `cee8a82` adds a
    pointer plan (docs only).
  - coredcc `868c6cf` to `9ce40e5`: its master to `fc4d1f0` (`hostGate`, `geometryVersion`), then two docs commits on
    the branch (the strategy's §7 and §10). `UBERTOPO_COREDCC_TAG` (`01aa33a`) is an ancestor.
- Checked with clang RelWithDebInfo, the whole build, then the tests the coredcc change bears on: `test_bind_host_gate`,
  `test_bind_geometry`, `test_scene_geometry`, `forgedcc_smoke`, `host_kits`, `render_extract_*`, `render_read_mesh_*`
  (24, all pass). Not run here: the rest, `spike_napi` and `testapp_napi`, and any MSVC build, which CI covers.

## UberTopo `8780c56` (pinned 2026-12-22, its master)
- UberTopo `0c1de7d` to `8780c56` (1 commit); coredcc `868c6cf` and litestl `818e036` unchanged. The owner asked for it on
  2026-12-22, after forgedcc-1 proposed it ([the active UV set](plans/2026-12-22-active-uv-set.md), "For ubertopo-1").
  - **An unwrap makes its layout active** when the block has no active UV set, in the same undo step; `madeActive` says so.
    A name already set stays. So an empty UV Map draws a model unwrapped by script with no further step.
- `uv.test.ts` checks `madeActive` and the name; the guide's "UVs" drops the step a script took.
- Checked with clang: only the affected tests (below). Not run here: the full suite and any MSVC build, which CI covers.

## UberTopo `0c1de7d` (pinned 2026-12-21, its master)
- UberTopo `662d1ba` to `0c1de7d` (6 commits); coredcc `868c6cf` and litestl `818e036` unchanged. The owner asked for its three
  changes in one pin:
  - **Faster edits** (`42bcb42`): a complex's edits check what they touched, not all of it. So a fault that was already elsewhere
    is no longer reported by an edit; `topo::validate(k, ValidateLevel::Global)` finds it.
    Setting a face's `weight` on a cylinder with 9,998 sides took 35 s; now 35 ms the first time and 0.1 to 0.3 ms after.
  - **Unwrapping without stretch** (`c8030cb`): two flat charts merge only into a flat one. The house in
    `tests/node/uv.test.ts` gets 4 charts by default, where it had 2 stretched ones. The guide no longer asks for `maxAngle`.
  - **A smaller triangle cache** (`0c1de7d`): a box's takes 2.8 KiB, where it took 84.2 (measured by ubertopo-1).
- `complex_block` and `complex_ref` now return null for a block of another type, and `render_face_ref` reads the block through
  `complex_block`, so `extract/complex_facts.cc` no longer checks. `render_read_mesh_blocks` calls its four readers on another kind.
- Checked with clang: 105 of 105 affected tests (extractor, cut, cut view, UV and scene tests, the smoke test). UberTopo's push
  CI passed. Not run here: the full suite and any MSVC build, which CI covers.

## UberTopo `662d1ba`, coredcc `868c6cf`, litestl `818e036` (pinned 2026-12-21)
- UberTopo `53fdbeb` to `662d1ba` (4 commits, its master): the commands `ubertopo.complex.listLayouts`, `deleteLayout` and
  `renameLayout`, then the move of its coredcc and litestl.
- litestl `1091b54` to `818e036` (7 commits): `AttrGroup::rename`, which those commands need, and a guard for the stack in
  the N-API addon: script calls are refused before V8 runs out of it.
- coredcc `d4f718a` to `868c6cf` (15 commits), UberTopo's `UBERTOPO_COREDCC_TAG` exactly: its own guard on calls into scripts,
  smaller frames for script commands, and the fix for the crash that `testapp_napi` sometimes had.
- The first try, UberTopo `40f74ca` with litestl `da28365` and coredcc `d4f718a`, passed the full local run (891 of 891)
  but failed coredcc's `testapp_napi` on CI's MSVC preset: that test didn't know the new guard's message.
- Checked at these commits: the image builds, and 117 of 117 affected tests pass with clang (coredcc's command, bind, props,
  API and N-API tests with `testapp_napi`, and forgedcc's smoke, host, kit and extractor tests). UberTopo's push CI passed.
  Not run here: the rest of the suite (the owner stopped the full run, 2026-12-21) and any MSVC build, which CI covers.

## UberTopo `53fdbeb` (pinned 2026-12-21, its master)
- For C4b stage 4b, which needs a way for a script to make UVs.
- UberTopo `6598c83` to `53fdbeb` (6 commits): the command `ubertopo.complex.unwrap`; a complex as a source of coredcc's
  render geometry (`dcc/complex_render.h`), which can replace `extract/complex_source.cc` later; a CI job that builds
  `dcc/` against coredcc.
- coredcc `d4f718a` and litestl `1091b54` unchanged; the first is still UberTopo's `UBERTOPO_COREDCC_TAG` exactly.

## coredcc `d4f718a`, UberTopo `6598c83` (pinned 2026-12-20, UberTopo's master)
- Asked by the owner after cleaning up UberTopo's tests.
- UberTopo `6f8becc` to `6598c83` (15 commits): face picks, box select and nearest search use the face BVH; CI's push
  tier kept within 4 minutes a job, the rest on a schedule; design docs (procedural generators, patch surfaces); the
  command `ubertopo.complex.setOccupancyAt`, which marks the space holding a world point and answers with a face and its
  side (asked for in the open-rooms plan, "Second request"; tested in `rooms_by_point`, and first in the guide).
- coredcc `994f78e` to `d4f718a`, UberTopo's new `UBERTOPO_COREDCC_TAG` exactly: a sink's radius shrinks for an infinite
  query radius too (nearest search); the rest are docs (instances, the strategy, the A1 stack crash seen again).
- litestl `1091b54` unchanged.

## UberTopo `6f8becc` (pinned 2026-12-20, its master)
- For the cut view's open rooms. Asked of ubertopo-1 in that plan, "For ubertopo-1".
- UberTopo `665da5a` to `6f8becc`: regions say whether they are solid, empty or unknown (`topo/occupancy.h`, DEC-028), and the
  command `ubertopo.complex.setOccupancy` with the face's `occupancyFront` and `occupancyBack`.
- coredcc `994f78e` and litestl `1091b54` unchanged. UberTopo tested with its own tag, coredcc `a1b0e39`, which the pin contains.

## coredcc `994f78e`, UberTopo `665da5a` (pinned 2026-12-18, the masters, for `face`)
- coredcc `a1b0e39` to `994f78e` (27 commits), for renderer stage 3b:
  - `c5b229e`: the render-geometry role `face` (`GeometryRole::Face`): one float per vertex, whole numbers from 0, fill
    −1, at most 16,777,215 (`kGeometryMaxFace`). `GeometryBuffers` refuses other values; it doesn't check that a
    triangle's three vertices agree, so forgedcc's source must.
  - `fda73b4`: `ElementsDelta` and `ObjectChanges` pin the blocks their undo needs.
  - `2eb7664`: `core.customProperty.edit` changes a definition in place.
  - `0d8acf1` to `994f78e`: script commands that fold (`folds`, `lastCommand().folded`).
  - `4e591cc`: the script suites are bundled by the native esbuild.
  - The rest are docs.
- UberTopo `5180129` to `665da5a` (2 commits, docs only): `host-requests.md`, what forgedcc has asked UberTopo for.
  Its `UBERTOPO_COREDCC_TAG` is still `a1b0e39`, which `994f78e` contains. litestl (`1091b54`) unchanged.
- CI when pinned: coredcc's `994f78e` and UberTopo's `665da5a` green.
- Checked, on the existing `build/native-clang`, 2 jobs:
  - S3 native-clang-release: 601 of 601 on the first run, no first-pass failure hidden by the retry, FP passed,
    coredcc's own litestl uninitialized and its submodule clean; build 15.0 min, 26.4 min in all.
  - native-msvc RelWithDebInfo: `forgedcc_napi` and the host, renderkit, extract and network tests build; the only
    `warning C` is litestl's C4068 in `math/predicates/expansion.h`.

## UberTopo `5180129` (pinned 2026-12-17, `UT_TESTS_SHARED`)
- UberTopo `4bada63` to `5180129` (1 commit): one shared-library manifest per config
  (`ut_shared_manifest_$<CONFIG>.json` in UberTopo's tests build folder), asked in "For the next UberTopo pin".
  coredcc (`a1b0e39`) and litestl (`1091b54`) unchanged.
- forgedcc turns on `UT_TESTS_SHARED` beside `COREDCC_TEST_SHARED`.
- Checked, from an empty `build/native-clang`, 3 jobs:
  - S3 native-clang-release: 559 of 559 (UberTopo's `check_shared_symbols` and `test_shared_sentinel` among them),
    no first-pass failure hidden by the retry, FP passed, coredcc clean; 14.7 min. native-clang-debug:
    `test_dcc_guard`, death cases ran.
  - Size after both: **9.2 GB** (RelWithDebInfo 7.3 GB, Debug 1.9 GB); PDBs 4.6 GB, executables 0.5 GB. With
    coredcc's library alone it was 11.7 GB, with neither 17.4 GB.
  - Not run: native-msvc.

## UberTopo `4bada63`, coredcc `a1b0e39`, litestl `1091b54` (pinned 2026-12-16, the masters)
- The owner asked for every pin at its repository's master, from a clean build, without waiting on their CI.
  UberTopo `4bada63` (ubertopo-1, 2026-12-16) moves `UBERTOPO_COREDCC_TAG` to `a1b0e39`, which coredcc's pin
  equals; it changes nothing else.
- coredcc `363a85a` to `a1b0e39` (34 commits):
  - `a9aea0f`, `ee9b5b4`: a hang of the test app at exit is recorded (`quit-timeout.txt`, the machine's free memory)
    and its artifacts kept under `apps/testapp/test-artifacts/` ("Known failures elsewhere").
  - `34e9cfe` to `97bc0b4`: snapshot undo S2 to S4 (block snapshots, a history budget, script commands that undo by
    snapshot).
  - `d9dc009` to `874096f`: attachments on the datapath and unit families for light ("For the next coredcc pin").
  - `dac5067`, `f0c0bfa`, `861d600`: the graph validity plan's T1 and T2 (`graphCycles`).
- UberTopo `ad0a2a0` to `4bada63` (5 commits): the tag, test changes only (`long` gates for the long UV and daylit tests,
  `%zu` in `test_uv_pins`) and the litestl bump.
- litestl `1bc7694` to `1091b54`: two test fixes for gcc sanitizer jobs; no library change.
- CI when pinned: coredcc's `861d600` green (49958914485), `a1b0e39` adds docs only. UberTopo's sanitizer jobs
  (gcc-asan, gcc-ubsan, gcc-tsan) have failed since before `ad0a2a0`; `0aeb62c`'s run (49970135470) was running.
- Checked:
  - S3 native-clang-debug from an empty `build/` (all builds deleted, `build/deps` kept), 3 jobs, at UberTopo
    `0aeb62c`: build 13.9 min, run 23.5 min; 538 of 538, with no first-pass failure hidden by the second-litestl
    retry; write guard on; FP passed; coredcc clean; coredcc's own litestl uninitialized. `4bada63` then: configure
    passes its tag check and ninja has no work.
  - Size after that run: `build/native-clang` 17.4 GB (PDBs 11.6 GB in 425 files, objects 2.7 GB, executables
    2.0 GB, libraries 0.8 GB), `build/deps` 0.6 GB. Before it was deleted, `build/native-msvc` was 34 GB.
  - Not run: the MSVC RelWithDebInfo warning check (no forgedcc source changed).

## UberTopo `ad0a2a0`, coredcc `363a85a`, litestl `1bc7694` (pinned 2026-12-16)
- Asked of ubertopo-1 ("For the next UberTopo pin"). UberTopo `ad0a2a0` moves its litestl gitlink to `1bc7694` and
  `UBERTOPO_COREDCC_TAG` to `363a85a`, which coredcc's pin equals; coredcc's own litestl gitlink is `1bc7694` too.
- coredcc `3253206` to `363a85a` (15 commits):
  - `6af67cd`: a re-run keeps its old sub-commands until its exec is done ("For the next coredcc pin"; nothing to change
    here). `42e8fae`: the evaluator plan's S6, a test that evaluations after a delete or reparent don't grow.
  - `f7509bc` to `37a8248`: coredcc's own tests may link one shared library (`COREDCC_TEST_SHARED`), off when coredcc
    is a subdirectory, so forgedcc's build stays static. `966ce8c`, `6a65373`: `Runtime::ext<T>()`'s tag and interface
    descriptors are one per process (`litestl::util::typeKey<T>()`); forgedcc calls `ext<T>()` only through the API.
- UberTopo `015b0b0` to `ad0a2a0` (6 commits): DEC-027 and its CLAUDE.md rules (the evaluator lives in UberTopo), the
  `clang-cl-dbg` presets, and `UT_TESTS_SHARED`, off when UberTopo is a subdirectory. UberTopo's presets need CMake
  3.27; forgedcc's own presets are used here. Its test executables compile litestl's `tests/no_dialogs.cc`.
- litestl `20b5e1d` to `1bc7694` (PRs 52 and 53): statics that are one per process. Removed `task::detail::pool`,
  `TypeKeyHolder`, `tl_in_pool_worker`, `tl_band_override`; forgedcc uses none of them.
- Checked:
  - S3 native-clang-debug, 2 jobs: 529 of 529, `testapp_napi` on its first pass; FP passed; coredcc clean. FP counts
    180 litestl TUs (52 before), because every UberTopo test now compiles litestl's `tests/no_dialogs.cc`. The first
    attempt stopped in the build when the machine ran out of memory (clang-cl "LLVM ERROR: out of memory").
  - MSVC RelWithDebInfo builds forgedcc.node and the host, kit, extract and network tests with no warning from
    forgedcc's files; only C4068 (pragma `STDC`) in litestl's `math/predicates/expansion.h`, as since `ed7bdea`.
  - coredcc's CI on `363a85a` green on all seven jobs (49835663212). No forgedcc source changed.

## coredcc `3253206` (pinned 2026-12-16, the evaluator's S5 and `formatAs`)
- **`testapp_napi` failed once at this pin, found later** (local S3, 2026-12-16): ta1's "a quit with an open document
  and script commands is not a crash" got a null exit code. S3's retry with coredcc's own litestl passed, so the run
  read as passed. Reported to forge-planner, 2026-12-16 ("Known failures elsewhere").
- `3253206`, one commit past S5's `cfe8de1`: `formatValueAs(ctx, path, value)` (JS `formatAs`), text for a value
  that isn't written yet, in the scene's units. D1's adapter uses it for slider text (asked in the D1 plan, "For
  forge-planner"). coredcc's CI on `3253206` green on all seven jobs (49764484463).
- Checked at `3253206`: S3 native-clang-debug: 528 of 528, FP passed, coredcc clean; MSVC RelWithDebInfo builds
  forgedcc.node and the host, kit, extract and network tests without warnings. No forgedcc source changed.
- What `cfe8de1` brings is below; it was checked on its own first and then not pinned separately.

### S5, coredcc `cfe8de1`
- S5 (`eb443be`): a patched step visits only the changed objects and their children; each object keeps its
  children and its depth. `Scene::Changes::places` (JS `changedList`) is now parents first (depth order), not place
  order: treat it as a set. forgedcc reads neither (searched outside `extern/`, 2026-12-16). S4 (the BVH's side list)
  was skipped, so adding an object still rebuilds the BVH.
- `02042d8`: nine more commands are `RerunSafe` (`core.element.applyDelta`, the graph removals, `core.block.detach`
  and others), so a command without a redo slot may run them. It only allows what was refused; forgedcc names none.
- The rest is docs, among them strategy §12's correction from D1 (`dcb96b6`). UberTopo and litestl unchanged
  (`015b0b0`, `20b5e1d`), as is coredcc's litestl gitlink; the pin contains `UBERTOPO_COREDCC_TAG` (`4bf9b13`).
- coredcc's CI on `cfe8de1` green on all seven jobs (49758375471).
- Checked: S3 native-clang-debug: 528 of 528, FP passed, coredcc clean. MSVC RelWithDebInfo builds forgedcc.node
  and the host, kit, extract and network tests without warnings. No forgedcc source changed.

## coredcc `e9735f2` (pinned 2026-12-15, the evaluator's S3)
- S3 (`fdd16c8`): stable places. An object that leaves the scene leaves a vacant place (null handle,
  `member = false`, `EvalStatus::Vacant`); places aren't in the scene's order. Also `cd9c011`: `test_scene_growth`
  times cold histories, so its bound no longer sits at the edge (C4 plan, "For forge-planner").
- forgedcc's readers already skip a vacant place (checked 2026-12-15, see "For the next coredcc pin"). The extract
  tests find objects by name, not by place, skip a null handle, and `render_extract_objects` deletes an object:
  its place is vacant, the other keeps its id, and a new object gets a new one.
- UberTopo and litestl unchanged (`015b0b0`, `20b5e1d`), as is coredcc's litestl gitlink.
- Checked: S3 native-clang-debug: 527 of 527, FP passed, coredcc clean; MSVC RelWithDebInfo builds forgedcc.node
  and the host, kit and extract tests without warnings, and the extract tests pass there. coredcc's CI on
  `e9735f2` green (49693443410).
- forgedcc's CI 49697373972 on `63eccc7` (the pin and the object-delete test): green on all three presets, first
  attempt. native-clang-release passed 545 of 545 (coredcc N-API 5 of 5), so `testapp_napi` and
  `test_scene_growth`, which had failed there before, passed.

## coredcc `6d29ef0` (pinned 2026-12-14, the evaluator's S2)
- The owner asked for the pin and the audit (2026-12-14). UberTopo and litestl unchanged (`015b0b0`, `20b5e1d`);
  coredcc's litestl gitlink is the same `20b5e1d`, and the pin contains UberTopo's `UBERTOPO_COREDCC_TAG`, `4bf9b13`.
- S2: a C++ block type is asked for its bounds again only when a change names it (see "For the next coredcc pin").
- forgedcc defines no `read()` or `Spatial` of its own; the only native bounds in its documents are UberTopo's
  complex. Debug builds turn on `SceneSettings::auditLookups` in the host (`host.cc`'s `makeContext`) and in the
  render kit's bare host, as coredcc's test documents do; `host_kits` checks it.
- Checked: S3 native-clang-debug with the audit on: 526 of 526, FP passed, coredcc clean; MSVC RelWithDebInfo builds
  forgedcc.node and the host, kit and extract tests without warnings. coredcc's CI on `6d29ef0` green (49482392183).
  forgedcc's CI 49487848038 green on the second attempt; the first failed only coredcc's `test_scene_growth`, a
  timing bound (C4 plan, "For forge-planner").

## UberTopo `015b0b0`, coredcc `4bf9b13`, litestl `20b5e1d` (pinned 2026-12-14)
- litestl `20b5e1d` (PR #51): a foreignHandle call that runs out of stack leaves no handle. It fixes coredcc's
  intermittent `testapp_napi` failure in forgedcc's CI (C4 plan, "For forge-planner").
- Asked of ubertopo-1 (C4 plan, "For ubertopo"); UberTopo `015b0b0` moves only its litestl gitlink and
  `UBERTOPO_COREDCC_TAG`, now `4bf9b13`, which coredcc's pin equals.
- coredcc `75edc97` to `4bf9b13` (12 commits): relations S5, `DriverList::allLists` by type, the evaluator plan's S0
  counters and benches, the litestl pin.
- Checked: S3 native-clang-debug: 525 of 525, FP passed, coredcc clean. No forgedcc source changed. CI 49460818515 green on all three
  presets, `testapp_napi` included.

## coredcc `75edc97` (pinned 2026-12-13, with C4's N3)
- coredcc master with step 6's G5 (`valueParam`, the structure key, `values()`, `current`). UberTopo and litestl
  unchanged (`ed7bdea`, `319ba7d`); coredcc's own litestl gitlink is the same `319ba7d`.
- Taken now so that N3's node types declare their value params themselves, not in a table of the compiler's.
- Checked: S3 native-clang-debug, 2 jobs: 497 of 497, FP passed, coredcc clean; MSVC RelWithDebInfo builds
  forgedcc.node and the kit tests without warnings.

## coredcc `aedc832` (pinned 2026-12-13, with UberTopo `ed7bdea`)
- coredcc master with step 6's G1 to G4, for C4. UberTopo and litestl unchanged (`ed7bdea`, `319ba7d`).
- Taken with C4's N1 (the kind `render.shader`, the closure, `network` on `render.Material`).
- Checked: `native-clang-debug`, the whole S3 run, 2 jobs: 480 of 480 (`test_blend_mesh`'s skip not counted); FP
  check passed. MSVC RelWithDebInfo builds the render kit's tests and `forgedcc.node` with no warning.

## UberTopo `ed7bdea` (pinned 2026-12-13)
- The owner asked for both latest masters: UberTopo `ed7bdea`, coredcc `4c7199a` (past UberTopo's
  `UBERTOPO_COREDCC_TAG`, `8f2ee35`; the extra commits are test fixes), litestl `319ba7d` (UberTopo's gitlink, and
  coredcc's).
- Three fixes made it possible, all asked for by forgedcc on 2026-12-13 (see "For the next UberTopo pin"):
  - UberTopo `59964d4`: litestl to `319ba7d`, which coredcc master needs, and the coredcc tag to `8f2ee35`.
  - UberTopo `ed7bdea`: `uv/api.cc`'s unwrap entry points use `try` only when exceptions are on. Under forgedcc's
    flags nothing is caught, so `UnwrapCode::Internal` is never returned (UberTopo's `uv/api.h` says so).
  - coredcc `db9c227`: `test_file_format_doc.cc` defines `_CRT_SECURE_NO_WARNINGS` only if it isn't defined.
- What it brings:
  - coredcc `8f6be7a` to `4c7199a` (203 commits): A2's P1b (pointers a block keeps), Track A step 5 (schemas in
    library files, custom properties), and `coredcc.Object` saved as schema fields (file format 2). See "For the
    next coredcc pin" below. `Scene::add` gained a scene argument (`523e2a9`); forgedcc doesn't call it.
  - UberTopo `bf23cdc` to `ed7bdea` (77 commits): UV W7 to W20 (`UvLinearSolver`, automatic charting, merging,
    packing, the unwrap API), `Editor::set_attr_bulk`, and the C4661 fix (`50b485c`). The dcc adapter, `TessCache`
    and `FaceTess` that forgedcc uses didn't change.
  - litestl `9fd0f83` to `319ba7d`: `io/record.h`, record values and `matchFields`, `io/deflate.h`, the supernodal
    solver as the default, Vector fixes.
- Checked at the pin, with exceptions and RTTI off:
  - `native-clang-debug`, the whole S3 run, 2 jobs: 469 of 469 (`test_blend_mesh`'s skip not counted); FP check
    passed; the label `long` was left out; coredcc's own `extern/litestl` was never needed.
  - The first S3 run failed only its clean check: an earlier run had initialized coredcc's own `extern/litestl`
    at the old gitlink `14bf3ac`. Deinitialized (no local changes), the rerun passed.
  - MSVC (cl, RelWithDebInfo), everything: builds, no warning from forgedcc's files. Elsewhere: C4068 (pragma
    `STDC`) in litestl's `math/predicates/expansion.h`, unchanged since the last pin, and C4477 (`size_t` to `%d`) in
    UberTopo's `tests/test_uv_pins.cc:312`, which ubertopo-1 already knows about.
  - CI run 49123924988 on `bb61168`: green on all three presets.

## UberTopo `bf23cdc` (pinned 2026-12-06, replaced by `ed7bdea`)
- UberTopo master, taken with coredcc `8f6be7a` (its `UBERTOPO_COREDCC_TAG`) and litestl `9fd0f83` (its gitlink),
  in coredcc's window for optional-props O3 and A2's P1a and P2 (ubertopo-1 and coredcc-2, 2026-12-06). Origin's
  tip `f6462a6` adds only a litestl bump to `91d1279`, untested with coredcc; not taken.
- What it brings:
  - coredcc `0e5e51d` to `8f6be7a`: O2 and O3 (Optional on every kind, required inputs and outputs enforced),
    P1a, and P2 (sets of blocks are lists of pointers). forgedcc's two commits for it, `1f6abf8` (O3) and
    `aafd6b5` (P2), are pushed with the pin: see "For the next coredcc pin" below.
  - UberTopo `87589e5`: `ubertopo.complex.newObject`'s `parent` is Optional and `select` defaults to false;
    without it every forgedcc test that adds a box is refused ("needs input 'parent'").
  - UberTopo `6ff65fd` and `23d64e5` (see the old "For the next UberTopo pin"): UV W1c, one `TessCache` per editor
    (`EditTess`); W10b, W11, W12 (ARAP, Tutte+SD, the flip guard). `face_tess.h` changed a comment only;
    `complex_block.h` lost Spatial's refill internals, not `complex()` or `version()`.
  - litestl `14bf3ac` to `9fd0f83`: the `solve/` core, `gmres`, `FlipGuard2d`, supernodal symbolic analysis and
    nested dissection; Vector, Map, Set and PagedStore accept their own elements (`v.append(v[i])` is safe).
- Checked at the pin, with exceptions and RTTI off (clang-cl, forgedcc's flags):
  - `native-clang-debug`, the whole S3 run, 2 jobs: 404 of 404 (`test_blend_mesh`'s skip not counted); FP check
    passed; the label `long` was left out.
  - CI run 47652805556: green on all three presets, first time.
  - MSVC (cl, RelWithDebInfo) warns C4661 15 times in UberTopo's `tess_cache.cc`; fixed in UberTopo `50b485c`
    (ubertopo-b7, not pushed when this was written). forgedcc builds UberTopo at cl's default /W1.

## UberTopo `221a32e` (pinned 2026-12-04, replaced by `bf23cdc`)
- UberTopo master, taken with coredcc `0e5e51d` (its `UBERTOPO_COREDCC_TAG`, moved in `e743ba3`); litestl stays
  `14bf3ac`.
- What it brings:
  - coredcc `c78209c` to `0e5e51d`: list, struct and bytes values in memory and in invocation text (A2 V0 to V2;
    not yet saved, so not on blocks: see "For the next coredcc pin"), the MSVC fix, and `test_layout_hostile`'s
    limits with room in Debug (`f7f12eb`), which ends that CI flake.
  - `70d8e72` (W17b): CSG carries coedge columns, so UV layouts survive a Boolean; CSG's `kEngineVersion` 2 to 3.
  - `c1b272a` (W1b): `topo::TessCache` gains `refresh(k)`, `changed_since(g)`, `drop()` and a per-face box and
    normal; build and update flatten curved edges in parallel. See "For the next UberTopo pin" for the extractor.
  - `221a32e` (ubertopo-b7): fixes a read of freed memory in CSG's `find_corners` (`group.append(group[s - 1])`
    while the Vector grew), which W17b exposed. forgedcc's Debug S3 at `e743ba3` failed `test_csg_attributes`
    and `test_csg_repair` on it; Release read the old value by luck. litestl's `append` is being made safe for
    this in another session.
- Checked at the pin, with exceptions and RTTI off (clang-cl, forgedcc's flags):
  - `native-clang-debug`, the whole S3 run, 2 jobs: 389 of 389 (`test_blend_mesh`'s skip not counted). The label
    `long` was left out. The first build at `e743ba3` ran out of commit with Blender open.
  - CI run 47459278457: green on all three presets, first time.

## UberTopo `367007d` (pinned 2026-12-04, replaced by `221a32e`)
- UberTopo master, taken with coredcc `c78209c` (its `UBERTOPO_COREDCC_TAG`, moved in `d73ffd3`) and litestl
  `14bf3ac` (its gitlink). ubertopo-b7 named this head: 104 of 104 of UberTopo's fast tests.
- What it brings:
  - `b54d580` (ubertopo-1): a complex saves and loads through `saveLibrary`/`loadLibrary` (its own stream, validated
    on load); `c30e43b` charges a load what it allocates (S2). The save-and-load smoke test now has two boxes.
  - `f202fc9`, `2f5c708`: pick and box select on the complex's Spatial (coredcc's pick sink and `pickRegion`), for
    the viewport later. `3b4a503`: the builder reports `DegenerateLoop` for coincident consecutive corners.
  - The UV work (`uv/`, `ut_uvlab`, phases W2 to W10a): not used here. `test_blend_mesh` needs the owner's local
    meshes; S3 reports its skip and doesn't count it.
  - coredcc `82c9899` to `c78209c`: render geometry (A3) and active attributes (A3b), unused until C4 ("For the
    next coredcc pin" below), block snapshot undo (S1), and the loader's probe on `alloc::tryAlloc`. No O3.
  - litestl `b9aea16` to `14bf3ac`: `Vector::sort` rejects bool comparators (forgedcc sorts nothing), void* binding
    order, `attr::ReadBudget`, `Vector::reserve_exact`, `solve/` (sparse LDLᵀ). None used here.
- Checked at the pin, with exceptions and RTTI off (clang-cl, forgedcc's flags):
  - `native-clang-debug`, the whole S3 run, 2 jobs: 384 of 384, including the render tests on WARP and the RTX
    5050, UberTopo's 8 dcc tests and the boxes' save and load. The label `long` was left out.
  - CI run 47434670337: green on all three presets. Its first Debug attempt failed only `test_layout_hostile`'s
    time limits ("Known failures elsewhere"); the rerun passed.
  - The first attempt, on `b54d580` with 4 jobs, stopped when the machine ran out of commit (clang-cl "out of
    memory"); nothing failed in the code.

## UberTopo `8338fb6` (pinned 2026-12-02, replaced by `367007d`)
- UberTopo master, which now holds `delegated-undo`. Taken with coredcc `82c9899` (its `UBERTOPO_COREDCC_TAG`)
  and litestl `b9aea16` (its gitlink). ubertopo-b7 named this head as safe: clang-cl Release, 85 of 85.
- What it brings:
  - `31fed32` (ubertopo-1): datapath undo D0 to D6. `ubertopo.complex.drag` for slider drags: `beginInteractive`
    when the drag starts, `coredcc::writeInteractive(ctx, path, value)` each tick, commit on release, cancel on
    Escape; one undo step per drag. Undo over a complex whose history was lost returns ok with a notice
    (`history.lastNotice()`) and a barrier; a host's undo UI shows it (Track D, when the window has undo).
  - `5df372e` (ubertopo-b7): `FaceTess::build` returns `topo::TessStatus`. `complex_source.cc` compares it with
    `Ok`; a face with any other status is still counted in `facesSkipped`, with no reason kept.
    `bvh_stamps`/`BvhStamps` are now `tess_stamps`/`TessStamps`, unused here.
  - `60bf334` (ubertopo-b7): `topo::TessCache<C>` (`topo/tess_cache.h`) keeps each face's triangles between
    edits; `update(k, faces)` returns only the faces whose entry changed. Not used yet; the extractor may move
    onto it (C2's plan, "For ubertopo-ee"). Take copies on the owning thread.
  - litestl `ef4af79` to `b9aea16`:
    - `6571a5b`: `util/alloc` aborts when memory runs out; `tryAlloc` returns null. forgedcc never calls
      `tryAlloc` and checks no `alloc::New` result for null, so nothing changes.
    - `d9acec7`, `c2b75dd`: WASM binding fixes; forgedcc has no WASM build.
    - `1d9948f` (`io/png.h`), `0530b3b` (detmath), `9ced5ef` and `b9aea16` (`AttrFamily`,
      `PoolStore::ref_version`): unused here. Output stays on `third_party/stb`.
- Checked at the pin, with exceptions and RTTI off (clang-cl, forgedcc's flags):
  - `native-clang-debug`, the whole S3 run: 325 of 325, including the render tests on WARP and the RTX 5050 and
    UberTopo's dcc tests. The label `long` was left out. The same run on `b682da0` (before the litestl move)
    also passed 325 of 325.
  - RelWithDebInfo, UberTopo's dcc tests alone: 6 of 6, including `test_dcc_random` (`long`).
  - CI run 47053277470: green on all three presets.

## UberTopo `e26425f` (pinned 2026-12-02, replaced by `8338fb6`)
- Taken with coredcc master `b2b1d84`, which it names as `UBERTOPO_COREDCC_TAG`; litestl stays `ef4af79`.
- What it brought, from ubertopo-1:
  - `6319048`: complex blocks have coredcc `Spatial` and `Invalidation`, so the scene sees their bounds.
    `EditCommand` notifies after live drag updates and failure exits. C2's plan, "For ubertopo-1", says what this
    changes for C2.
  - `e5ea2c3`: OQ-S3, decided by the owner. `ubertopo.complex.newObject` runs `core.object.new` with the frame
    origin as the location, and `ubertopo.Complex` is a `coredcc.ObjectData`. Positions stay tile-local. The host
    makes its objects with this command in C2 step 9, which checks a nonzero origin.
  - `e26425f`: `ubertopo::dcc::ubertopo_kit()` (`dcc/complex_api.h`), a `KitDef` with id `ubertopo`, version 1,
    that registers `register_complex` ("For the next coredcc pin" below).
- Checked at the pin, with exceptions and RTTI off (clang-cl, forgedcc's flags):
  - `native-clang-debug`, the whole S3 run: 289 of 289. That includes UberTopo's `test_dcc_build`, `_commands`,
    `_guard` (its death cases ran), `_datapath` and `_spatial`. The label `long` was left out.
  - RelWithDebInfo, UberTopo's dcc tests alone: 6 of 6, including `test_dcc_random` (`long`).

## For the next UberTopo pin
- **For ubertopo-1 (2026-12-21): coredcc `868c6cf` or later, and litestl `818e036` or later, as one move.** Asked: `source/litestl`
  at `818e036` or later, and `UBERTOPO_COREDCC_TAG` at `868c6cf` or later. forgedcc then pins all three together.
  - Why: with litestl `da28365` and coredcc `d4f718a`, coredcc's `testapp_napi` fails on CI's MSVC preset (890 of 891; found by
    forgedcc-ci-monitor). litestl's new stack guard refuses the call with "too little stack left to call into a script", and
    the test at `d4f718a` takes only V8's own "Maximum call stack size exceeded". Clang passes, on CI and here.
  - coredcc `868c6cf` changes that test and makes a script command's frames smaller.
  - Done in UberTopo `662d1ba` (ubertopo-1, 2026-12-21) and pinned: see "UberTopo `662d1ba`" above.
- **For ubertopo-1 (2026-12-16): `UT_TESTS_SHARED` under a multi-config generator.** The owner wants forgedcc's
  tests on the shared test libraries. With `UT_TESTS_SHARED` on, forgedcc's configure (Ninja Multi-Config) fails
  at generate in `source/ubertopo/tests/CMakeLists.txt:403`: `file(GENERATE OUTPUT
  ${CMAKE_BINARY_DIR}/ut_shared_manifest.json ...)` holds `$<TARGET_OBJECTS:...>`, which differs per config, so
  CMake reports "Evaluation file to be written multiple times with different content". UberTopo's presets use
  single-config Ninja, so they don't see it.
  - Asked: one manifest per config (for example `ut_shared_manifest_$<CONFIG>.json`), and `check_shared_symbols`
    given the running config's file (`$<CONFIG>` in the test command works with ctest -C).
  - Done in UberTopo `5180129` (ubertopo-1, 2026-12-17) and pinned: see "UberTopo `5180129`" below.
- **For ubertopo-1 (2026-12-16): litestl to `1bc7694` or later, and coredcc to `363a85a`.** coredcc master
  `363a85a` (CI green, 49835663212) needs litestl at or past `1bc7694` (litestl PRs 52 and 53); its own gitlink is
  `1bc7694`. UberTopo master `015b0b0` has litestl `20b5e1d`, and forgedcc takes its one litestl from UberTopo's
  gitlink, so forgedcc can't pin coredcc past `3253206` until UberTopo moves.
  - Asked: move `source/litestl` to `1bc7694` or later. If UberTopo's dcc tests pass with coredcc `363a85a`, move
    `UBERTOPO_COREDCC_TAG` to it too. forgedcc pins both once that's on origin.
  - What litestl removed (forge-planner, 2026-12-16): `task::detail::pool` (now `detail::global_pool()`),
    `TypeKeyHolder`, the variables `tl_in_pool_worker` and `tl_band_override` (now functions). forgedcc uses none of
    them (checked 2026-12-16).
  - coredcc's own tests may link one shared library (`COREDCC_TEST_SHARED`), but that option is off when coredcc is
    a subdirectory, so builds through UberTopo and forgedcc stay static.
  - Done in UberTopo `ad0a2a0` (ubertopo-1, 2026-12-16) and pinned: see "UberTopo `ad0a2a0`" above.
- **For ubertopo-1 (2026-12-13): litestl to `319ba7d` or later.** The owner asked forgedcc to pin both latest masters
  (UberTopo `74c7864`, coredcc `8f2ee35`), but they need different litestl commits. coredcc master uses litestl's
  `io/record.h` and record values (its gitlink is `319ba7d`), while UberTopo master's gitlink is `e933bc5`. CI takes
  litestl from UberTopo's gitlink, so coredcc master doesn't build there. `319ba7d` contains `e933bc5`.
  - Asked: move UberTopo's `source/litestl` to litestl master (`319ba7d` or later). If UberTopo's dcc tests pass
    with coredcc `8f2ee35`, move `UBERTOPO_COREDCC_TAG` to it too. forgedcc pins both once that's on origin.
  - Done in UberTopo `59964d4` (2026-12-13). Under forgedcc's flags (exceptions off, coredcc's `-Werror`), Debug
    then fails in two files, neither forgedcc's; everything else builds:
    - **For ubertopo-1:** `source/ubertopo/uv/api.cc:312` and `:345` (from `c2ddd26`, W17) use `try`/`catch`;
      clang-cl refuses `try` with exceptions disabled. Asked: no exceptions there, as UberTopo's rules already say.
    - **For forge-planner:** coredcc `tests/lib/test_file_format_doc.cc:5` defines `_CRT_SECURE_NO_WARNINGS`
      unguarded; forgedcc defines it too, so `-Wmacro-redefined` fails (the same fix as coredcc's `334963e`).
  - Both fixed (UberTopo `ed7bdea`, coredcc `db9c227`) and pinned 2026-12-13: see "UberTopo `ed7bdea`" above.
- **One shared tessellation cache** (owner, UberTopo `b34ad0e`, UV plan §4.3, W1c, OI-UV-5; scheduled in UV phase
  3): the editor's `EditTess` is a block's one T(f) cache, flushed on its owning thread; Spatial and the render
  source read const copies, and complexes outside an editor use `refresh(k)`. When it lands, `complex_source.cc`
  reads it instead of building its own with `FaceTess`.
  - Done 2026-12-21: the extractor reads the block's cache through its render geometry.
  - Already possible from the `221a32e` pin (ubertopo-b7, 2026-12-04): the extractor could keep a
    `topo::TessCache` per complex and call `refresh(k)`, which triangulates again only the faces whose keys changed
    (`changed_since(g)` lists them). Moving onto it is forgedcc's and the owner's call; not scheduled.
  - ubertopo-b7 keeps `FaceTess<double>`'s `build`, `triangles()`, `corner(t, i)`, `points().pts` and
    `Skeleton<double>` unchanged through W1c, or warns before a change reaches master.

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

## Pins
What forgedcc builds against. Updated whenever a submodule's gitlink moves.

| Repository | Commit | Branch | Why |
|---|---|---|---|
| coredcc | `0e08c45` | master | contains UberTopo's `UBERTOPO_COREDCC_TAG`, `9359ccc` (configure checks it); kits (A1), datapath undo, render geometry (A3), active attributes (A3b), the loader's `tryAlloc` probe, list/struct/bytes values, Optional properties enforced (O3), sets of blocks as lists of pointers (P2), pointers a block keeps (P1b), schemas and custom properties (step 5), objects as schema fields, step 6 G1 to G5 (graph kinds, `color` and conversions, `flattenGraph`, the structure key and values), the evaluator's S0 counters, S2 (lookups patched, `auditLookups`), S3 (stable places) and S5 (a walk of the changed objects, child lists, depths), `formatValueAs`, snapshot undo (S2 to S4), attachments on the datapath, unit families for light, `graphCycles`, the render-geometry role `face`, script commands that fold, the guard on calls into scripts, material numbers and names of a mesh, instances |
| UberTopo | `26fd24b` | master | the dcc adapter, `Spatial`, `newObject` (O3 inputs), `ubertopo_kit()`, datapath undo, `TessStatus`, `TessCache` (with `refresh`), `EditTess`, complexes save and load, `setOccupancy`, `setOccupancyAt`, `unwrap`, the UV layout commands, the complex's render geometry, `make`, `setPositions`, columns and the operators, `clearance`, `thickness`, `overlaps`, `validate` (with open edges), `addFace`, `contentHash`, the kit `ubertopo.procedural` with `ubertopo.Generated`, its wires as copies |
| litestl | `818e036` | master | UberTopo's gitlink (`extern/UberTopo/source/litestl`), the image's one litestl; coredcc's gitlink is the same commit |
| node-api-headers | 1.5.0 | — | litestl's pin (`tools/node-api.json`) |

## For the next coredcc pin
- **The evaluator's structural changes, S2 and S3** (coredcc-2 via forge-planner, 2026-12-14; coredcc
  `docs/plans/2026-12-13-evaluator-structural-changes.md`). S0 and S1 change no behaviour (S0 is in the
  `4bf9b13` pin). coredcc-2 will message when S2 and S3 reach coredcc master.
  - **S2:** an object of a C++ type is asked again (`Transformable::read`, bounds) only when a change names it, its
    parent or its data block, or it gets a bus notification; a Library epoch move no longer re-asks every object.
    A forgedcc type whose `read()` or `Spatial` answer depends on another block must notify or report through
    the Library. At that pin: run forgedcc's tests with `SceneSettings::auditLookups` on.
  - **S2 landed in coredcc `f89289b`** (2026-12-14); pinned at `6d29ef0`, audit on in debug builds. Script-defined types set `BlockTypeInfo::askOnEpoch` and
    are re-asked after any change. New `SceneSettings`: `patchLookups` (default on) and `auditLookups` (default
    off; a patched lookup that differs from a full one is an Internal error). Adding, deleting and membership
    changes still rebuild in full.
  - **S3:** evaluated places are stable. A deleted object leaves a vacant place (null handle, `member = false`,
    `EvalStatus::Vacant`) that may be reused; places are not in the scene's order; `changes.all` is set only after a
    compaction; `changes.places` may name a reused place. Readers to check (the plan's §4.3):
    `kits/renderkit/src/blocks.cc:80`, `render/extract/extract.cc:165`, `lights.cc:49-61`, `camera.cc:76`, and
    `tests/render/test_extract.cc:154,226-228` (which assume places 0 and 1).
  - **S3 pinned at `e9735f2`** (2026-12-15), with these test changes: with S3,
    `test_extract.cc:154` and `:226` can't assume places 0 and 1, and the loop at `:400-415` must skip a vacant
    place (null handle). Checked here: `extract.cc:202`, `lights.cc` and `blocks.cc`'s `evaluatedMember` test
    `member` first, and `camera.cc` compares handles, so a vacant place is skipped.
  - **S5 pinned with `3253206`** (forge-planner, 2026-12-16): `changes.places` in depth order. Nothing here reads it.
- **Re-runs discard after the exec, coredcc `6af67cd`** (forge-planner, 2026-12-16; CI green; not pinned). A command
  without a `redo` slot is redone by running its exec again; the undone run's old sub-records are now discarded after
  that exec, not before, and a discard's sticky error becomes a warning of the redo. RerunSafe's contract
  (`command/command.h`) adds that discarding an undone run must not change the document. coredcc
  `docs/plans/2026-12-02-rerun-determinism.md` §12, `docs/script-hosts.md`.
  - Nothing to change here (checked 2026-12-16): every render kit command with a `discard` (camera, light, look_at,
    material, network, slot) has a `redo` slot, so none is re-run, and forgedcc's scripts define no discard.
- **Attachments on the datapath and light units, coredcc `d9dc009` and `874096f`** (forge-planner, 2026-12-16;
  pinned with `a1b0e39`). coredcc
  `docs/plans/2026-12-16-attachments-on-the-datapath.md`, `docs/embedding.md` ("Attachments on the datapath").
  C3's §9 asked for both. Nothing has to change to build against them. Work for C3, to schedule:
  - **Owner form of `writeRef`:** `kits/renderkit/src/slot.cc:224` and `material.cc:269` call
    `Library::writeRef(cell, target)` without the owner. Written by path, each write rebuilds the relations index
    and costs the scene evaluator a full lookup. The block is `self.owner` there; pass it.
  - **Register attachment types before layouts and commands.** A path through `attachments` resolves statically
    only once its type is registered; before that the static check answers "can't tell", so a layout warns and a
    `fromContext` input can't go through it.
  - **Units for light** (`props/units.h`): Exposure (EV) for `render.Camera.exposure`, Luminance (cd/m²) for
    `render.Material.emissionStrength`. `render.Light.intensity` is one float in three units by kind: split it
    into three members rather than give it a `dynamic` unit (no unit in the saved schema, and a `fromContext`
    input on it is refused when the families differ). A unit on a payload field's def goes into the saved schema.
    **The light's part is done** (renderer pipeline stage 6a, 2026-12-19): `illuminance`, `luminousIntensity` and
    `luminance`, each with its unit; the camera's and the material's units are still open.
  - **`render.Material` has no `attachments`** unless the kit calls `addAttachments(ApiStruct &, Runtime &)` on it.
  - **`SlotProvider` has no `assign`,** so snapshot commands refuse a block that holds a slot (true before this
    change too).
  - At the pin: scenes gain the setting `illuminanceUnit` ("lx"). No forgedcc test compares a saved scene's bytes
    or counts its fields (checked 2026-12-16). A StableRef naming no item now says `resolve: no item "<key>" in
    '<collection>'`; nothing here matches the old text.
- **Kits (A1), coredcc `2f98aab`** (forge-planner, 2026-12-01; coredcc `docs/kits.md`, plan
  `docs/plans/2026-12-01-a1-kits.md`, "For forgedcc's session"). In the pin since `b2b1d84` (2026-12-02); the host
  doesn't use kits yet. Nothing was needed to take the pin, since a host that isn't strict behaves as before.
  - What changes: `apiCatalog`'s JSON gains a top-level `kits` and `kit` on each struct and command (forgedcc
    compares no catalog text); `Runtime::validateAll()` fails while a kit scope is open or a kit is loading or failed.
  - **Done in C3 step 1 (2026-12-03):** `host.cc`'s `makeContext` loads `ubertopo_kit()`, then the kit `forgedcc`
    (the root struct and owner; coredcc's `register*` calls inside it open `core` scopes, so they stay `core`'s),
    checks that nothing is unowned, and calls `setStrict()`. `tests/host/test_host.cc` (`host_kits`) checks it.
  - Not done: `addHostFeature("forgedcc.gpu")`. The device is made on the first render, after the kits load, and no
    kit needs the feature yet.
  - C3's blocks are a kit of their own from the start; a part that needs the GPU is its own kit with
    `.needs("forgedcc.gpu")`.
- **Render geometry, coredcc `0e21e24`** (forge-planner, 2026-12-03; A3's G1 full fills and G2 changed runs; CI
  green). How to use it: coredcc `docs/render-geometry.md`. Headers `scene/render_geometry.h` (`RenderGeometry`,
  `GeometrySink`, `GeometryChangeSink`, `geometryOwner`) and `scene/geometry_buffers.h` (`GeometryBuffers`).
  - In the pin since `367007d` (2026-12-04), not used yet. When C4 uses it, the extractor asks the capability
    first and keeps `complex_source.cc` until UberTopo's B3 implements it for the complex.
    Done 2026-12-21 ("Drawing through coredcc's render geometry").
  - The four points from C2's plan ("A3's plan, §9") are built as agreed. Attributes are named by a role and an
    optional set (`uv`, `uv:lightmap`); the fixed material asks for `normal` only.
  - Before moving onto it, forgedcc's own two fixes in that section: runs carry the version they are relative to,
    and `clearChanged()` only after a successful sync.
  - A native implementer puts `version` and `fill` on the struct that already answers `Spatial` for its type.
  - At C4: active attributes (coredcc `docs/plans/2026-12-03-a3b-active-attributes.md`); a bare `uv` resolves to
    the block's active set at each update. Done in coredcc `281be8b` (forge-planner, 2026-12-03; coredcc
    `docs/render-geometry.md`, "Active attributes"):
    - Each frame, for each name a material asks for: `resolveGeometryName(lib, owner.block, asked, name)`, then
      `buffers.retarget(i, name)`, checking its Status. `tangent` follows the UV set. After a retarget, the next
      update fills everything; a retarget and back before the update costs nothing.
    - Two asked names can become one (`uv` and `uv:lightmap`): `retarget` refuses, and the renderer makes new
      buffers with the distinct names. Keep a map from asked name to attribute.
    - The active sets are at `<data block>.activeAttributes.uvSet` (`colorSet`, `normalSet`) and set by
      `core.attribute.setActive`. No `render.*` struct may have a member named `activeAttributes` (none has).
  - coredcc `5225514` (G3): a script object type may carry the capability itself, so `geometryOwner` can return
    the object. Next, G5: MikkTSpace tangents, with `attributeSource(i)`, `tangentConflicts(i)` (worth showing in
    the render report) and `tangentFallback(i)`; asking for `tangent` needs `uv` and `normal` too.
    `RenderMesh` has no tangents yet, so nothing in `validate` conflicts.
  - coredcc `a35eb94` (2026-12-03): all five stages done and reviewed (coredcc
    `docs/reports/feature-report-render-geometry-2026-12-03.md`). What the uploader must do:
    - On `resized()`, upload the whole buffer: the runs say what changed, not what a new buffer lacks.
    - Ask for `tangent` only for a material that reads it: MikkTSpace costs about 1.4 s per million triangles, again
      on every change of a position, index, normal or UV.
    - One `GeometryBuffers` per block per Library; drop a closed document's.
    - `begin` refuses more than 2^26 vertices.
    - Frame budget, a million triangles: a fill takes 14 ms (17 ms with computed normals); one moved vertex
      0.4 ms (4 ms); 10 000 unchanged blocks 0.25 ms.
- **Loader fault fixed, coredcc `c78209c`** (forge-planner, 2026-12-03; CI green on all six presets; coredcc master `ae8b0c7` adds only docs). It
  moves coredcc's litestl pin to `5f95d61`. litestl `6571a5b` made `alloc::alloc` abort when memory can't be had,
  and coredcc's load probe (`detail::libio::probeMemory`) checked for null, so in forgedcc's builds (litestl
  `b9aea16`, past `6571a5b`) a load short of memory, or a file claiming a huge size, aborts instead of answering
  OutOfRange. `c78209c` uses `alloc::tryAlloc`, which `b9aea16` already has. In the pin since UberTopo `367007d`
  (2026-12-04).
- **List, struct and bytes values, coredcc `028713c` onward** (forge-planner, 2026-12-04; coredcc
  `docs/values.md`; in progress). forgedcc compiles unchanged (no switch over `PropKind` or `PropValue::Type`).
  - Stage V3 is in at coredcc `d687486` (forge-planner, 2026-12-04): the new kinds save, load, duplicate and
    snapshot, so blocks may use them from a pin at or after it. `PropertyDef::listProp`, `structProp`,
    `bytesProp`; text forms `faces=[3, 7, 12]`, `stop={position=0.5}`, `key=x"00ff"`; scripts pass arrays, plain
    objects and `Uint8Array`. Not built: a pointer inside a list or struct, a path into a value (`stops[2].x`).
  - Finished but for pointers inside values at coredcc `70abbb9` (forge-planner, 2026-12-04; CI green on all six;
    master `99870de`). Take `70abbb9` or later, not `d687486` to it (the feature review's fixes). It brings paths
    into values (`ramp.stops[2].position`, `.length`), `core.list.insert`/`remove`/`move` (one undo step each),
    `visibleIf` on a list, and an `addField` check that the field's type goes with the def's kind (renderkit's
    fields are scalars of the matching kind). Costs: a list of numbers is 48 bytes an item, a two-field struct
    value about 700 bytes, so bulk data goes in lists of numbers or bytes.
  - For scripts: an array of strings is now a list, not the text "A|B"; a String property refuses it. A bigint past
    2^53 in a short array makes a list of Ints. forgedcc's
    scripts write only numbers and number arrays (Vec3), so nothing changes.
  - Stage P2 (coredcc A2 plan §3.10; in the pin since UberTopo `bf23cdc`, 2026-12-06): inputs that take block ids as text become
    lists of pointers (`objects` of the scene and object commands, `blocks` of block delete and duplicate), as do
    the outputs `blocks` and `objects`; `core.object.setWorld`'s `matrices` becomes a list of Mat4. A C++ `set` with
    `formatBlockIds` text then fails, as does reading those outputs with `asString()`.
    - forgedcc's callers (checked 2026-12-05): the one that breaks is `kits/renderkit/src/look_at.cc:156`
      (`in.set("objects", …formatBlockIds…)`), which becomes `blockList(lib, ids)`. The text invocations in
      `tests/render/test_scene.cc:290` (`core.object.delete`, `core.scene.unlink`) and
      `tests/renderkit/test_renderkit.cc:359` and `:410` (`core.object.duplicate`, `core.scene.unlink`) keep
      working for one release; move them to pointers in the same commit. Nothing reads those outputs.
    - Lands in one window with O3 and A2's P1a (owner, 2026-12-05). Order (coredcc-2, 2026-12-06): coredcc to
      master, then UberTopo (`46b16a7` or later, its coredcc tag moved), then forgedcc with both pins moved.
    - forgedcc's commit `aafd6b5`, pushed with the pin: look_at uses `blockList`, and the
      three test invocations give `objects=["ref"]`. Debug 405/405 (`-LE long`) on coredcc `a2-p1` (`ef97608`,
      which is `optional-o3` plus P1a and P2) with UberTopo `46b16a7` (2026-12-06).
- **Pointers a block keeps (A2 stage P1b), coredcc `b7436d0`** (forge-planner, 2026-12-08; CI green; in the pin since UberTopo
  `ed7bdea`, 2026-12-13). A block may keep a list or struct of pointers to other blocks, with cells, a file form (tag
  16) and undo. Nothing in forgedcc changes; only what was refused before is allowed. Read coredcc `docs/values.md`,
  "Pointers a block keeps", and `docs/embedding.md`, "Lists of pointers that a block keeps".
  - For such a property (a mesh's materials, a constraint's objects): a `BagRefs` beside the block's `PropertyBag`,
    reported from `forEachRef`, and set only through it. The member's `get` is `BagRefs::liveValue`, `getStored`
    `BagRefs::value`, `set` `BagRefs::setAt`; `ApiRegistry::add` refuses a settable pointer member without
    `getStored`. A read shows the live view (a deleted target reads `Undefined`); files and undo keep every link.
  - Cost at 100,000 pointers: about 46 ms to set one item and 58 MB per undo step of a list command, so a long,
    often-edited list wants typed cells of its own.
- **Schemas in library files and custom properties (Track A step 5), coredcc `d17f76e`, litestl `319ba7d`**
  (forge-planner, 2026-12-11; reviewed; in the pin since UberTopo `ed7bdea`). The render kit builds unchanged: `bag()` and
  `Vector<BlockEntry>` keep working, with no schema. Read coredcc `docs/schemas.md`, `docs/file-format.md`,
  `docs/custom-properties.md`; the full list of changes is `docs/reports/feature-report-schemas-custom-props-2026-12-11.md`.
  - Moving a block type to `fields()` with a `FieldLayout` is two calls and halves its payload.
  - If the kit adopts it: unread fields are `UnreadFields`; `PayloadMigrators::add` takes a `PayloadKind`;
    migrator helpers are `coredcc::fieldedit::setField/removeField/renameField` (no clash with
    `renderkit::detail::setField`); a type with migrators renames in a migrator, not with `formerly()`; a dynamic
    def's hook must accept a null owner.
- **Compiled graphs (Track A step 6, which C4 waits on): a draft plan, nothing built.** coredcc
  `docs/plans/2026-12-13-a6-compiled-graphs.md` (forge-planner, 2026-12-13; being pressure-tested; the owner has
  five open questions). Don't build against it yet. forgedcc-1's answer on what C4 needs is in it as "What
  forgedcc asked for", and the mapping matches.
  - Revised after its pressure test (coredcc `55adf2c`, still a draft). Stages: G1 kinds in memory, G2 kinds in
    files and scripts, G3 `color` (built in, RGB over vec3) and conversions, G4 the `flattenGraph` view, G5 the
    structure key and hash, G6 the upgrade hook. C4 can start after G4; G5 saves compiles.
  - The owner answered the plan's questions as recommended; the upgrade hook is put off.
  - **G1, kinds of graph: coredcc `692628d` (code `097b10e`), CI green; in the pin since `aedc832`** (forge-planner,
    2026-12-13). `GraphKindRegistry::add("forge.shader")` in the kit's scope, `NodeTypeDef::kind(...)` with no
    kernel and no outputs, `newGraph(lib, name, kind)`, a closure through `addPayloadType<T>()` of an empty struct
    (coredcc `docs/embedding.md`, "Kinds"). A compiled def is refused in the driver list, `GraphInstance` and the
    evaluator. The graph payload is version 2: older files load, but a build pinned before it reads a newer graph
    as a placeholder. forgedcc writes no graph payloads (checked 2026-12-13).
  - **G2, kinds for commands and scripts: coredcc `12446c6`, CI green; in the pin since `aedc832`** (forge-planner). An
    optional, unremembered `kind` input on `core.graph.new` (an unregistered kind is NotFound and creates nothing);
    a read-only `kind` on `coredcc.GraphDef`; scripts' `newGraph(ctx, name, kind)`, `nodeTypes(ctx, kind?)` (with
    `everyKind` on `graph.input`, `graph.output` and `graph.group`) and `graphKinds(ctx)`. Only C++ registers kinds
    and compiled node types. coredcc `docs/embedding.md`, "Graphs", and `docs/script-hosts.md`.
  - From G3, registering a conversion between two of bool, int, float, vec2, vec3, vec4 and color is
    AlreadyExists. forgedcc calls neither `addConversion` nor G2's script calls (checked 2026-12-13).
  - **G3, `color` and the conversions: coredcc `018dd52`, CI green; in the pin since `aedc832`** (forge-planner).
  - **G4, `flattenGraph`: coredcc `aedc832`, CI green; in the pin** (forge-planner, 2026-12-13). `graph/flat.h`
    and coredcc `docs/embedding.md`. Inputs are Linked (with a chain of socket types), Value, RootInterface,
    Nothing, Error or NotFollowed; unknown and other-kind nodes are marks, errors a list. G5 (`valueParam`,
    `structureKey`/`structureHash`, `values`, `current`) is next.
    - A Vec3 input with subtype `Color` is a `color` socket. Only the `SocketType` tells it from `vec3`, so
      compare socket types by address.
    - All 42 pairs among the seven value types convert; nothing converts to or from a payload (a closure).
    - Color to float is a weighted mean: divide the luminance weights by their sum in a shader. coredcc saves no
      weights; a host sets them at startup.
    - No payload version change. Meanings: coredcc `graph/socket_type.h` and `docs/embedding.md`.
  - What the compiler reads: a linked input carries a chain of socket types, one cast per group interface it
    crosses (a color through a float interface arrives grey), and the key holds the chain. An input fed by the
    root def's `graph.input` has its own state with the interface's default: use it, or make it a material
    parameter.
  - **G5, the structure key, values and `current`: coredcc `75edc97`, CI green on all six presets; in the pin since C4 N3**
    (forge-planner, 2026-12-13). All of A6 but G6 (put off). All in `graph/flat.h`; the host's loop in coredcc
    `docs/embedding.md`. For C4's N7:
    - `NodeTypeDef::valueParam(def)` is a param a program takes as a number; a plain `param` is structure. A
      Pointer can't be a value param.
    - `structureKey()` / `structureHash()` (128-bit): equal for networks that compile to the same program, on any
      machine. Not in it: ids, paths, labels, positions, numeric values, which block a pointer names. An unlinked
      `string` input's value is structure.
    - `values()`: ValueParam, Input, RootInterface and Pointer entries, in the view's order; equal keys give lists
      that match pairwise.
    - `current(root)`: never true when a fresh flatten would differ, often false when it needn't be. Loop: not
      current, flatten, compare the hash, recompile only if it differs, else refill from `values()`.
      `flattenGraph` fails with InvalidArgument when the root node was deleted: draw the fallback.
    - Add to our own hash: the compiler's version, and anything folded into code (luminance weights, constants).
    - A changed image (a pointer's target) is heard on the ChangeBus, not through `current`.
    - Cost on a 100,000-node chain (release): flatten 276 ms, hash 34 ms, values 21 ms, `current` 0.003 ms.
  - Left to forgedcc: the compiler's own version in the program hash; the vertex attributes a network reads;
    noticing an image block's change; checking that a material's pointer names a def of the shading kind (a
    Pointer's target is the struct `coredcc.GraphDef`, which can't say a kind).
  - For C4's design: a list value's length isn't fixed by the structure key. A ramp's stops are a structural
    parameter, or a value parameter with a largest length C4 fixes for the uniform layout.
- **Objects as schema fields, coredcc `cf38a92`** (forge-planner, 2026-12-12; CI green; in the pin since `ed7bdea`). Plan:
  coredcc `docs/plans/2026-12-12-object-schema.md`; rules in `docs/schemas.md` and `source/coredcc/scene/object.h`.
  - A library file with an object needs file format 2. An object's payload drops from about 305 to 127 bytes.
  - Objects saved before this aren't read: they stay MissingType placeholders with an Unsupported issue and save back
    unchanged. There is no reader for the old form, so saved files with objects must be saved again from a new build.
  - forgedcc tracks no saved files (checked 2026-12-12), so nothing needs saving again. No C++ API it calls went away.
  - Record names are `coredcc.Object:<transform type>:<version>`; fields a build doesn't take are kept and written back.
- **Optional properties, coredcc plan `docs/plans/2026-12-02-optional-props.md`** (forge-planner, 2026-12-02;
  scheduled in coredcc `docs/implementation-tasklist.md`, "Schedule of plans 13 to 16", master `1b583b9`).
  - One absence value, `Undefined` (no null pointer); `Optional` on any kind; a command input is required unless
    it has an explicit default (`defaultSet_`; implicit ones like `""` or `0` don't count) or is Optional.
  - From O1, TypeScript reads an empty pointer as `undefined` and writes take `null`.
  - **O3** (in the pin since UberTopo `bf23cdc`, 2026-12-06; rules in coredcc `docs/embedding.md`,
    "Optional properties", and `docs/optional-audit.md`, "What each host sees from O3") enforces it: an unmarked
    Pointer refuses `Undefined`, a run missing a required input is refused in `start` (FailedPrecondition, "'X'
    needs input 'y'"), and a required output left unset fails the run. It lands in the P2 window above.
  - forgedcc's commit for it, `1f6abf8`, pushed with the pin:
    - Optional: the scene view's `camera` and the material slot's `material` (members with cells), the inputs
      `camera` of `render.scene.setCamera` and `material` of Assign Material ("leave it empty"), and the
      document's `scene` member (no scene reads as none, not an Internal error).
    - Required: Assign Material's `target`, look_at's `object` and `target`; look_at's own "no target" check went,
      as coredcc refuses that run first. Add Camera's and Add Light's `object` and New Material's `material`
      outputs are written last on every success, so they stay as they are.
    - `addBoxAt` needs UberTopo's `46b16a7` (`newObject`'s `parent` Optional, `select` defaulting to false).
    - Checked 2026-12-06: Debug 404/404 (`-LE long`) on coredcc `334963e` and UberTopo `46b16a7` (litestl
      `f359f04`). With UberTopo still at `221a32e`, every box test failed on "needs input 'parent'".

## Process
- Plans go in `docs/plans/`, are committed, and are pressure-tested by a fresh agent before work starts.
- Requests to another repository are written in the plan under a heading naming that session, and the
  session is messaged with a pointer.
- Work is on master until parallel worktrees start; after that, every change is a branch and a PR.

## Known failures elsewhere
- Fixed in the `221a32e` pin (coredcc `0e5e51d`): coredcc's `test_layout_hostile` failed now and then on CI's
  clang-cl Debug at `c78209c`, on `test_bounds`' fixed 5 s limits (run 47434670337; a rerun got through).
- coredcc's `test_lib_library_hostile` segfaults about 1 run in 20 in clang-cl Debug, after its last printed check
  (CI run 46766542852 on coredcc `fa5278c`; 2 of 40 locally on `b905577`; none under lldb or in RelWithDebInfo).
  Reported to forge-planner 2026-12-01. A red `native-clang-debug` with only this test failing is this.
  forge-planner found it is an access violation when the machine is out of commit (about 180 MB peak in Debug);
  coredcc is adding a crash report to its test support. A different failure: an abort (exit 3, stderr
  "allocation error of size …") is the loader fault above, fixed in coredcc `c78209c`. Meanwhile forgedcc runs it with `RUN_SERIAL` (root
  `CMakeLists.txt`). From coredcc `4283674` a crash prints its cause on stderr; send that stderr to forge-planner.
- coredcc's `testapp_napi`, ta1's "a quit with an open document and script commands is not a crash": the app's exit
  code was null instead of 0 (local S3, clang-cl Debug, coredcc `3253206`, litestl `20b5e1d`, 2026-12-16). Reported
  to forge-planner: a hang at exit, older than the shared-library change. The harness (`apps/testapp/tests/harness.ts`,
  `close()`) kills NW.js when it hasn't exited after `quit`, and a killed child exits with code null. From coredcc
  `a9aea0f` it waits 15 s, prints "NW.js did not exit within 15 s of quit", writes `quit-timeout.txt` and keeps the
  artifacts (under `apps/testapp/test-artifacts/`) without failing the test. On that line or that failure, send
  forge-planner `quit-timeout.txt` and `app.log.stderr`. One of its hangs coincided with the machine running out of
  memory (2026-12-16, 17:10 UTC). **S3 retries `testapp_napi` with coredcc's own litestl, and a pass there hides a first failure:**
  read the line "without coredcc's own litestl: … fail" in every S3 log. The retry leaves that litestl initialized;
  deinitialize it after (`git -C extern/coredcc submodule deinit extern/litestl`).
