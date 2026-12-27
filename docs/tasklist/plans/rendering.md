# Notes on the plans: rendering

The long state of the plans on the renderer and its speed, materials, lights, copies and generated objects: what each stage built, when, and what was measured.
[The task list](../../tasklist.md#plans) has the short state. The plans on scripting, the headless mode, the MCP server, plugins and path.ux are in [their own file](scripting-and-headless.md).

- The text is as it was in the single task list. "Above", "below" and section names in quotes mean that list:
  "For the next UberTopo pin" is [here](../pins/ubertopo-requests.md), "For the next coredcc pin" [here](../pins/coredcc-changes.md),
  "Known failures elsewhere" [here](../known-failures.md), and "Visual design" is in [the task list](../../tasklist.md#visual-design).
- "The next row" means the next plan in the table of the task list.

## C3: Neutral material, light and camera blocks
Plan: [Neutral material, light and camera blocks](../../plans/2026-12-03-c3-neutral-blocks.md). Strategy: §4, §6. Depends on: A1 (on coredcc `2f98aab`).

- done (2026-12-03): steps 1–7 and the outcome; CI green from 6734329 to 1537b7d; boxes save and load since the UberTopo `367007d` pin (the smoke test checks it); pressure-tested (v2); the owner answered §8 as recommended (2026-12-03); a kit of its own (see "For the next coredcc pin"); its names, descriptions and errors follow "Visual design" below; each Pointer property and command input decides from the start whether it may be empty (coredcc's optional-props plan, below)

## C5: The renderer's pipeline
Plan: [The renderer's pipeline](../../plans/2026-12-17-renderer-pipeline.md): passes, effects, lights, accumulated frames. Strategy: §8. Depends on: C2 to C4; scattering waits for C4b.

- the owner approved the high-level design (2026-12-17); the implementation plan (removed once built; the [renderer's internals](../../renderer/README.md) and its [measurements](../../research/renderer-pipeline/README.md) replace it) was at draft 2, pressure-tested (2026-12-17), with ten experiments left .
- **Stage 1 built** (2026-12-17, branch `renderer-build`): the frame as a planned list of passes, the target pool (68 instead of 92 bytes a pixel), `picture` and `passes()`; pictures byte for byte the same, WARP about 3% faster; its results are recorded. The owner approved the plan's two main differences from the design (2026-12-17): the ratio for highlights only, and point light shadow cubes fitted to the casters.
- **Stage 2a built** (2026-12-17, branch `renderer-2a`): id colors and their legend, the depth as a grey PNG, normals and positions by pixel, the camera used and `useCameraOf`; the frame untouched, its pictures byte for byte the same; the guide [`rendering.md`](../../rendering.md); its results are recorded.
- **Stage 2b built** (2026-12-17, branch `renderer-2b`): named views and `frameOn`, hiding, sheets (`renderSheet`), back faces marked by a pass of their own, and `lookAt`'s fix. B1 found that no depth bias clears T-junction cracks, so marks are drawn only in whole 2×2 squares, the plan's own fallback; default pictures byte for byte the same; its results are recorded.
- **Stage 3a built** (2026-12-18, branch `renderer-3a`): B2 chose a specialization constant for the plain and full versions (+1% at most, against +42% for run-time switches); every program defines `litAt` on one lighting struct, and pipelines are found by `ProgramKey`; ambient occlusion (`ao.on`, `ao.radius`, `ao.strength`), GTAO at half size; pictures with AO off byte for byte the same; its results are recorded.
- **Stage 3b built** (2026-12-18, branch `renderer-3b`, on coredcc 994f78e's `face` role): face numbers drawn by a prepass of their own (B3: the same bytes as the plain one) and `faceAt` paths looked up when the result is made (B4: 10,000 in 6 ms); outlines, cavity and sharpening; the plain tone map; the inspection lights (0.7 and 0.6, raised from the plan's start); `usePreset("inspect" | "studio")`; inspect takes 29–34 ms at 512² on WARP; default pictures byte for byte the same; its results are recorded.
- **Stage 3c built** (2026-12-18, branch `renderer-3c`): `compareRenders`, what an edit changed in one document, on the CPU. The plan's depth tolerance (1e-5 of the depth) called another triangulation a change in 5 of 9 views. A depth now changes when the point moves along the surface's normal by more than 1/32 of a pixel's footprint, and normals are required. The frame is untouched; its results are recorded.
- **Stage 4a built** (2026-12-18, branch `renderer-4a`): the sun's map drawn by groups of up to 16 casters (`render/lights/cast_groups`), each with a bundle, through `cast.slang` and a layout of its own; `UniformRecords`; the counts `castGroups`, `castersDrawn` and `shadowMaps`. B5 and B6 both came out yes, so the sun's map is byte for byte the same; `rules_cast` checks every row of the plan's table. Default pictures byte for byte the same; times within 3% with 100 and 1,000 boxes; its results are recorded.
- **Stage 4b built** (2026-12-18, branch `renderer-4b`): point light shadows through cubes fitted to the casters (`render/lights/cube_shadow`, the pass `local_shadows`), `pointShadowSize`, `shadowedLights`, the coarse-map warning, and objects left out of shadows (`render.ObjectShadows`, `render.object.setCastShadows`). B7 found that grazing light under about 9° shadows its own surface without a rasterizer bias, so the cubes have the plan's fallback, a slope bias of −1.5. Point lights in documents now cast shadows, as the owner accepted; every other default picture and the sun's map are byte for byte the same. The RTX 5050 takes 11 ms with 16 lights; WARP misses the plan's limits (16 lights 542 ms against 250, one light +21 ms against 14), which the owner accepted (2026-12-19); its results are recorded.
- **Stage 5 built** (2026-12-19, branch `renderer-5`): accumulated frames, `settings.accumulate` (1 to 4,096) and `result.samples`: one sample a submit with R2 shifts and turned AO, running sums in the passes `average` and `average_lines`, and data outputs from sample 0. B8 held the plan's way (a wait every 8th submit) on both adapters at 4096². At N = 1 every picture and all 62 dump files are byte for byte the same; 64 samples with a shadowed point light at 512² take 0.87 s on WARP (limit 1.5 s) and 7.8 ms on the RTX 5050; its results are recorded.
- **Stage 6a built** (2026-12-19, branch `renderer-6a`): the light block's units, `illuminance`, `luminousIntensity` and `luminance` in place of one `intensity` (payload version 2; version 1 files read into the kind's member), with `intensity` kept for scripts as a Private member without storage; every picture and all 62 dump files are byte for byte the same; its results are recorded.
- **Stage 6b built** (2026-12-19, branch `renderer-6b`): area lights (rectangle or disc, in candela or nits), spheres and spots, by linearly transformed cosines from a table that `tools/fit_ltc` makes; payload version 3; a third program version, `Sized`, so other frames run none of it; shadows from the light's centre, with a spot's cube fitted to its cone. Every test is within the plan's tolerances, all 62 dump files are byte for byte the same, and 16 shadowed rectangles take 243 ms at 512² on WARP (limit 400; the owner accepted the time, 2026-12-19); its results are recorded.
- **Stage 6c built** (2026-12-19, branch `renderer-6c`): soft shadows in accumulated frames, of lights with a size and of a sun with an `angle`: each sample casts from another point of the light, and the light is the formula less what is blocked (highlights by a ratio of sums). B9 and B10 held without their fallbacks; every shadow is within the plan's limits against integration, and where the whole error is over them, at grazing views, an open light's is too. All 62 dump files are byte for byte the same; 64 samples with 16 panels at 512² take 9.9 s on WARP (limit 20) and 0.12 s on the RTX 5050; the owner accepted the time and the error at grazing views (2026-12-19); its results are recorded.
- **Stage 6d built** (2026-12-19, branch `renderer-6d`): `hdrPath`, the picture's linear radiance as a Radiance `.hdr`, with `result.hdrToNits` as the scene's lights are already exposed in it, and `transparent`, a picture with straight alpha for laying over another. With neither, all 62 dump files are byte for byte the same; its results are recorded.
- **Stage 7 built** (2026-12-19, branch `renderer-7`): `environmentShadows`, shadows from the environment in accumulated frames: each sample draws a map of the sun's kind along a direction picked by the picture's brightness, and the diffuse light is the irradiance less what is blocked. B11 found that the plan's 64 × 32 copy and its limit took up to 59% of the light, so directions come from the picture itself and nothing is limited. On in "studio", whose pictures with more than one sample change (the owner accepted both, 2026-12-20); every other picture is byte for byte the same; its results are recorded.
- **The plan's stages are all built.** The cut view is built too ([plan](../../plans/2026-12-19-cut-view.md), approved 2026-12-19;
- stage 1, the geometry without a GPU, built on branch `cut-view-1`;
- **stage 2 built** (2026-12-20, branch `cut-view-2`): `settings.cut` and `cutAt`, filled cut faces and overlaps in colors of their own, `isCut`, `cutAreas` and `overlaps`; with the cut off all 62 dump files are byte for byte the same; its outcome is in the plan). What is left of C5 is the open rooms (the next row) and scattering, which waits for C4b and needs a plan of its own

## C5: Subsurface scattering
Plan: [Subsurface scattering](../../plans/2026-12-21-subsurface-scattering.md). Strategy: §8. Depends on: C4b.

- draft 2, pressure-tested; the owner answered its questions (2026-12-21);
- stage 0 done; B12 to B15 and B17 done (2026-12-21); the owner chose 24 taps a frame, 12 a sample, and full size on every adapter (2026-12-22);
- **stage 1 built** (2026-12-22, branch `scatter-stage1`): the members, the nodes' inputs and the split, all 104 dump files byte for byte the same, B18 0.4% slower on WARP;
- **stage 2 built** (2026-12-22, branch `scatter-stage2`): the passes `scatter_light` and `scatter_blur`, the settings, counts and warning; off, all 104 dump files byte for byte the same; the edge within 1.5% of the profile; the base color after the blur by default (owner, 2026-12-22, from B16);
- **stage 3 built** (2026-12-22, branch `scatter-stage3`): the guide's "Scattering", `scatter.test.ts`, a before and after picture, and the cost (WARP 46 → 154 ms with 100 scattering boxes at 512², the RTX 5050 within noise).
- **The plan is done**

## C5: Drawing script objects' own geometry
Plan: [Drawing script objects' own geometry](../../plans/2026-12-22-script-object-geometry.md). Strategy: §8. Depends on: coredcc's foreign object types (at `868c6cf`).

- built (2026-12-22, branch `script-object-geometry`), draft 2, pressure-tested; the owner approved it with `lookAt` included and cameras left out (2026-12-22): script objects drawn, with materials, shadows and `lookAt`; a script's error skips only its object; renders and edits from inside its slots refused. Open item 2's drawing half; rebased onto coredcc `e4f03c5`, whose `hostGate` refuses first (2026-12-23). coredcc's half, script data types, wasn't built (coredcc `cc1ed79`), so nothing follows

## C5: Point light shadows: fewer draws, faster tests
Plan: [Point light shadows: fewer draws, faster tests](../../plans/2026-12-22-cube-shadow-speed.md). Strategy: §8. Depends on: —.

- draft 2, pressure-tested; approved (2026-12-22, forgedcc#58);
- **part 1 built** (2026-12-22, branch `cube-tests-speed`): the cube cases' output and pictures the same, 8-22 s each instead of up to 142 s;
- **part 2 built** (2026-12-22, branch `cube-draws`): a cube face draws only the casters it sees, 4,096 → 1,857 draws and 390 → 310 ms on WARP with 16 lights.
- **The plan is done.** Open item 8 of `2026-12-22-open-items.md`, forgedcc-2's

## C7: Several materials in one object
Plan: [Several materials in one object](../../plans/2026-12-24-object-materials.md). Strategy: §7, §8. Depends on: coredcc's mesh materials (`172d291`).

- in progress: draft 2, pressure-tested, written by `forge-planner`; the owner approved it with its three recommendations (2026-12-24);
- stage 0, the coredcc pin, merged (2026-12-24, [forgedcc#92](https://github.com/joeedh/forgedcc/pull/92));
- stage 1, the render world, cache, passes and cut, merged (2026-12-25, [forgedcc#94](https://github.com/joeedh/forgedcc/pull/94));
- stage 2, the kit's slot, command and rule, merged (2026-12-25, [forgedcc#93](https://github.com/joeedh/forgedcc/pull/93));
- **stage 3 built** (2026-12-25, branch `forgedcc/materials-extract`): a render draws each named part with the material that its name means, warnings, `objectMaterials`, `materials` in `document.summary`, and the guide [`materials.md`](../../materials.md); documents without names draw byte for byte the same. Complexes have no names yet: that is UberTopo's

## K1: Generated buildings
Plan: [Generated buildings](../../plans/2026-12-25-generated-output.md). Strategy: §8. Depends on: [UberTopo#21](https://github.com/joeedh/UberTopo/pull/21), [UberTopo#24](https://github.com/joeedh/UberTopo/pull/24); C7.

- in progress: stage 3 of UberTopo's plan merged (2026-12-25, #101): buildings drawn from a script's document. Stage 4 built (2026-12-25, branch `procedural-generated-faces`): keys for their faces, and their rooms in the cut view;
- merged, #108. Stage 5, wires, built (2026-12-26, branch `procedural-wires`);
- repeated detailed bodies as copies: stage 4 of UberTopo's plan for them built (2026-12-27, branch `procedural-bodies-as-copies`, [outcome](../../plans/2026-12-27-bodies-as-copies-outcome.md)). Open: bodies with rooms as copies

## C8: Drawing many copies of one mesh
Plan: [Drawing many copies of one mesh](../../plans/2026-12-25-draw-instances.md). Strategy: §7, §8. Depends on: coredcc's instances (`172d291`); C7, K1.

- draft 2, pressure-tested (2026-12-25), written by `forge-planner`; approved by the owner with both recommendations (2026-12-25);
- **stage 1 built** (2026-12-25, branch `forgedcc/draw-instances-renderer`): the renderer draws lists of copies in worlds made by hand, the speed limits met (3% on the RTX 5050 only when frames at the same GPU clock are compared), all 104 dump files byte for byte the same on both adapters;
- **stage 2 built** (2026-12-26, branch `forgedcc/draw-instances-extractor`): lists of copies from a document's blocks, with materials by name, warnings and `instances` in `document.summary`. No kit gives such lists yet: that is UberTopo's;
- **stage 3 built** (2026-12-26, branch `forgedcc/draw-instances-picking`): `instanceAt`, copies compared by key, and outlines, cavity and scattering that tell touching copies apart. `faceAt` on a copy needs changes in coredcc and UberTopo (section 14);
- **stage 4 built** (2026-12-26, branch `forgedcc/cut-copies`, [results](../../plans/2026-12-26-copies-in-the-cut-view.md)): the cut view cuts up to 4,096 copies as it cuts objects, with keys, areas and overlaps.
- **stage 5 built** (2026-12-26, branch `forgedcc/bounced-copies`, [plan and results](../../plans/2026-12-26-copies-in-bounced-light.md)): copies block bounced light, get it and give it, with one ray tree for each mesh

## C10: Sun shadows on large objects
Plan: [Sun shadows on large objects](../../plans/2026-12-26-sun-shadows-on-large-objects.md). Strategy: §8. Depends on: C5.

- done: draft 2, pressure-tested, written for `forge-planner`; approved by the owner with both recommendations (2026-12-26).
- **Stages 1** (four maps in the quarters of today's one, where texels are coarse) **and 2** (the setting `sunShadowSplit`: automatic, always or never) **are built** (2026-12-26, branch `forgedcc/sun-shadows`), merged, [forgedcc#131](https://github.com/joeedh/forgedcc/pull/131);
- **stage 3**, many objects, is built (2026-12-26, branch `forgedcc/sun-shadows-many`): with 10,000 boxes the split fit takes 5 ms in place of 12, and no picture changes.
- **The plan is done**

## H4: Packing meshes into shared GPU buffers
Plan: [Packing meshes into shared GPU buffers](../../plans/2026-12-24-mesh-gpu-packing.md). Strategy: §8. Depends on: H3.

- done: draft 2, pressure-tested, approved by the owner without merged draws (2026-12-23); the lookups before it are merged, [forgedcc#74](https://github.com/joeedh/forgedcc/pull/74);
- stage 1 (ranges and the page plan, no GPU) merged (2026-12-24), [forgedcc#78](https://github.com/joeedh/forgedcc/pull/78);
- stage 2 (the cache draws from pages) merged (2026-12-24), [forgedcc#79](https://github.com/joeedh/forgedcc/pull/79): with 4,000 boxes, a first cut takes 0.70 s in place of 1.81 on an RTX 5050 and 1.18 in place of 2.60 on WARP, and memory after four cuts is 1.9 GB in place of 9.8

## H5: A faster first picture
Plan: [A faster first picture](../../plans/2026-12-23-renderer-startup.md). Strategy: §10. Depends on: H1.

- done: asked for by the owner (2026-12-23); draft 2, pressure-tested; all stages built (2026-12-23): compiled programs, Dawn's blobs and WARP's prefiltered cube kept on disk. First picture 7.4 to 0.6 s on WARP, 6.2 to 1.1 s on an RTX 5050;
- merged (2026-12-24), [forgedcc#76](https://github.com/joeedh/forgedcc/pull/76)

## C6: Bounced light
Plan: [Bounced light](../../plans/2026-12-24-bounced-light.md). Strategy: §8. Depends on: C5.

- draft 3; draft 1 was pressure-tested (2026-12-24);
- stage 0 done, its limit met (2026-12-25);
- stage 1, the CPU part, built (2026-12-25, branch `forgedcc/bounced-light`; its outcome is in the plan);
- stage 2, the renderer, built (2026-12-25, branch `forgedcc/bounced-light-renderer`);
- stage 3, the settings for scripts and the headless mode, and [the guide](../../rendering/bounced-light.md), built (2026-12-25, branch `forgedcc/bounced-light-settings`)
