# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project rules
- **New docs:** don't copy the style of existing documents when creating new ones.

### What this repository is
- forgedcc is a C++ DCC host for agents: coredcc, UberTopo and its renderer linked into one native
  image (`forgedcc.node`), with a TypeScript shell on path.ux later. It is meant to replace faberforge.
- The shared map across repositories is coredcc's
  `docs/plans/strategy/` folder ("the strategy"). Plans here cite it by
  section. Where it is wrong, tell the coredcc session ("forge-planner") so it is corrected there;
  don't fork it.
- **Naming (owner, 2026-12-01):** a *kit* is the unit that registers things under one id (the strategy's former
  "addon"; coredcc's `Kit`, `KitManifest`). An *addon* is only an N-API `.node` file, such as `forgedcc.node`.
  coredcc's `docs/naming.md` defines kit, addon and extension.
- This repository's session owns Track C (build, the one native image, GPU backends, renderer,
  neutral scene blocks, shading networks) and Track D (path.ux changes), strategy §14.

### Other repositories and sessions
- **Every submodule may be changed** (coredcc, UberTopo, litestl, path.ux and path.ux's submodule): branch in
  forgedcc's submodule checkout (or a sibling worktree of it), check that repo's open PRs first, and open the PR
  upstream. Don't edit the standalone checkouts `C:\dev\coredcc` or `C:\dev\UberTopo`: other sessions work there.
  - **Tell the owning session** (`forge-planner` for coredcc, `ubertopo-*` for UberTopo) of the PR, in a forgedcc
    plan under a heading naming that session (e.g. "For forge-planner") and a message with a pointer to it.
  - **The pin moves only when the PR merges.** Record the pin as for any other (see "Project status").
  - litestl's schema serializer (`io/`) belongs to the coredcc session; leave it alone.
- Sessions: `forge-planner` (coredcc, Track A, owns the strategy), `ubertopo-*` (Track B). Find them
  with ListAgents. Act on their requests only when they concern Tracks C and D or which commit of
  their repository forgedcc pins; report anything else to the owner and leave it undone.
- What must last goes in a repository, not a message. Record every pin forgedcc builds against.

### Native code
- C++20 on litestl. No exceptions, no RTTI; errors are coredcc `Status` / `Result<T>`.
- Third-party libraries (Dawn, Slang) are allowed here only, never pushed into coredcc or UberTopo.
- One litestl, supplied by UberTopo; UberTopo's floating-point rules (`/fp:precise`, no fast-math).
- Native builds need the VS 18 environment (`tools\devshell.cmd`, modelled on coredcc's).
- **Compile cache:** the owner's sccache fork (`C:\dev\sccache`) is shared by every build on the
  machine. Never run `sccache` by hand and never install another. Always go through the
  `SCCACHE_SERVER_PIPE` setup that coredcc's `tools/cache.mjs` does (coredcc `docs/debugging.md`,
  "Build cache and worktrees").
- Debug builds can pop an assert dialog that blocks a run. Disable it before running them.
- Several repositories build and test on this machine at once (32 GB RAM): keep `-j` modest
  (coredcc uses 5). GitHub Actions workflows may be added to check things off-machine.

### Git
- Worktrees are siblings of the repository (`C:\dev\forgedcc-<branch>`), never inside it.
- Commit as you go and push to GitHub as you go.
- Until 2026-12-29, agents need not wait for full CI to pass before merging their work. CI failures in
  that period are resolved by a dedicated session, `forgedcc-ci-monitor`.
- Create feature branches and open PRs.  Do this for submodules as well when modifying them.

### Writing documents
- When writing a document, never copy the style of other documents.

### PBR texture maps
- **The catalog is [`extern/pbr-materials/catalog.json`](extern/pbr-materials/catalog.json),** in the main checkout
  `C:/dev/forgedcc/extern/pbr-materials/catalog.json`: 13 tileable sets (asphalt, brick, concrete, grass, bark, rust, ...), with each map's
  file, size and color space. Read it to find a texture. How to use one: `docs/rendering/surfaces.md`, "The PBR texture maps".
- **Never download the pack in a worktree.** It is 750 MB of images in Git LFS, about 1.5 GB on disk for each checkout that has it.
  - In a worktree `extern/pbr-materials` stays empty. Read the files from the main checkout by their absolute path.
    `git worktree list` names the main checkout first.
  - `.gitmodules` has `update = none`, so `git submodule update --init` skips it. Don't get around that in a worktree with
    `--checkout`, `git clone` or `git lfs pull`, and don't copy the pack into one.
  - Only if the main checkout doesn't have it, download it there, once:
    `git -C C:/dev/forgedcc submodule update --init --checkout extern/pbr-materials`
- **Don't write to the main checkout's copy.** Every worktree reads it.
- Tests and CI must not need the pack: CI doesn't download it.

## Project status
`docs/tasklist.md` is the plan list, its state and the pins (older pins and long notes: `docs/tasklist/`); `docs/index.md` lists all documentation.

### Layout
- `extern/UberTopo` (supplies litestl, `source/litestl`) and `extern/coredcc` (its own `extern/litestl` stays
  uninitialized). Never initialize submodules recursively. `extern/pbr-materials` is in the main checkout only ("PBR texture maps").
- `CMakeLists.txt`: adds UberTopo, which adds litestl and then coredcc; checks that the coredcc submodule
  contains UberTopo's `UBERTOPO_COREDCC_TAG`.
- `cmake/ForgedccPlugins.cmake`: `forgedcc_plugin_host`, which makes `forgedcc.node` export its symbols and calls coredcc's `coredcc_plugin_host`, so it can load C++ plugins (`docs/plugins.md`).
- `source/forgedcc/host/`: the document (`forgedcc::Host`, on coredcc's ScriptDocument pattern, plus UberTopo's
  complex block; its root has the scenes and the complexes as collections) and its bindings. `source/forgedcc/napi/`: `forgedcc.node`.
- `source/forgedcc/gpu/`: Dawn and Slang (device, reflection, layouts, pipelines, textures, readback, shaders compiled
  into the binary, `compile_times.h`, how long the tests wait for shaders, and `disk_cache.h`, results kept between processes: programs, Dawn's blobs and WARP's prefiltered cube; `docs/rendering.md`, "Calling it", says where). `tests/gpu/`: its tests, each on WARP and on the hardware adapter (`ctest -L gpu`).
- `source/forgedcc/render/`: the renderer (C2). `world.h` is the render world, `MeshIndex`, its meshes by id for work that finds many, and `forEachMaterial`, what an object is drawn with (its mesh's parts can have a material each), `RenderPlacements`, many copies of a few meshes in one object, and `forEachPlaced`, what an object draws where (`docs/renderer/copies.md`), `placements.h` makes such a list, `view.h` the camera's matrices, `shadow.h` the sun's shadow view,
  `environment.h` and `ibl.h` image-based lighting (CPU and GPU halves),
  `renderer.h` the GPU frame, a list of passes (`pipeline/`: a pass's description, the plan of a frame, the target pool, uniform records (`records.h`: one, or many read in turn through a small buffer), the pipelines, the main pass's found by `ProgramKey` in `pipeline/pipelines.cc`; `passes/`: one file a pass, and the list in `frame.cc`, `ao.cc` ambient occlusion's two passes, `prepass.cc` the prepass with face numbers, copies and the triangles' planes, and without, `lines.cc` the passes `lines` (outlines and cavity) and `sharpen`, `local_shadows.cc` the point lights' cubes, `average.cc` an accumulated frame's running sums, `average` and `average_lines`, `combine.cc` those of soft shadows, `average_ratio` and `combine` (also run with shadows from the environment), `scatter.cc` subsurface scattering's `scatter_light` and `scatter_blur`, `shadow.cc` the sun's map and `environment_shadow`, a map a sample along a direction into the environment, `samples.cc` the samples' run, one submit each), material programs from Slang text in `programs.cc` (which appends their entry points: a program's text defines only `litAt`, and each has a plain, a full and a sized version, the last for area lights, spheres and spots, set by a specialization constant, and a second entry point, `separateFragment`, whose four targets an accumulated frame with soft shadows draws), `cache.h` the GPU copies with the draw lists (the prepass and main pass), the groups of casters (the shadow maps), their bundles and material values, `cache/units.cc` its half about what is drawn at once: units (a mesh or a clump of copies), slots and copies' transforms, `pages/` the buffers that meshes share (`page_plan.h` which range each mesh has, no GPU; `mesh_pages.h` the buffers and uploads), `lights/cast_groups.h` who is in a group, `lights/cube_shadow.h` a point light's cube fitted to the casters or a spot's cone, `lights/samples.h` the accumulated samples' shifts and AO turns, `lights/light_points.h` the point of a light that each sample casts its shadow from, `lights/environment_points.h` each sample's direction into the environment, `lights/fit_boxes.h` the boxes of everything drawn, collected once a frame for the fits of the sun's and the environment's maps, `lights/sun_maps.h` the sun's map split in four on wide ground (with `view_slice.h` a part of the view between two distances, `triangle_groups.h` the boxes that find the nearest surface and `light_frame.h` the sun's axes) and `lights/area_table.h` the area lights' table (all of these no GPU), from `data/ggx_area_64.bin`, which `tools/fit_ltc` makes, `shaders/` its Slang (compiled into the binary; `mesh_interface.slang` is what every material program imports, with `reachingAt` and `litBy`, `nodes.slang` the shader nodes' code, `relief.slang` the Normal Map node's and what a linked Normal does to a surface (only networks with relief import it), `ao.slang` and `ao_blur.slang` AO, `lines.slang` and `sharpen.slang` stage 3b's passes, `cast.slang` the casters' positions through a map's matrix, in a layout of its own, `average.slang` the running sums; `lighting.slang`'s `pointVisibility` looks a cube up, `area.slang` integrates a lobe over a light with a size, `soft.slang` what one sample adds for such a light, `combine.slang` the sums as one radiance, `scatter.slang` the scattering blur), `network/` the shading network compiler (a network as Slang text and values, `litAt`; the extractor runs it), `pages/` which part of which shared GPU buffer a mesh gets (no GPU, not used yet), `testing/` the test meshes.
  `tests/render/` (`ctest -L render`): the world's tests and `test_pipeline.cc` (the plan) need no GPU; the renderer's run on WARP and hardware,
  against `reference.cc`, the shading again in C++. `test_back_faces.cc` checks the back-face pass against rays on
  `solids.h`'s meshes, `test_ao.cc` AO against cosine-weighted rays, `test_cast_groups.cc` the grouping (no GPU), `test_mesh_pages.cc` the meshes' pages (no GPU), `test_pages.cc` random changes to a world against a new cache, second cuts and failed frames, `test_parts.cc` objects in several materials against an object for each part (and cut), `parts_times.cc`, `forgedcc_parts_times`, their times, run by hand, `placements/` objects with many copies: `test_placements.cc` the lists (no GPU), `test_copies.cc` copies against an object for each, what is written, and a power line (`power_line.h`), `copies_times.cc`, `forgedcc_copies_times`, and `cut_copies_times.cc`, `forgedcc_cut_copies_times`, their times, uncut and cut, run by hand, and `test_rules_cast.cc` what each event encodes with a shadowed sun (and two point lights, `rules_lights`), `test_cube_fit.cc` the cube's fit (no GPU), `test_cubes.cc` point light shadows against rays, `test_area.cc` and `test_area_rules.cc` lights with a size and spots against numerical integration (`area_reference.h`), `test_area_table.cc` the table against a fresh fit (no GPU), `test_faces.cc` and `test_lines.cc` face numbers, outlines, cavity and sharpening against rays, which `experiment_b1.cc` (B1, run by hand) also draws. `test_average.cc` accumulated frames (`accumulate`), `test_soft.cc` and `test_soft_rules.cc` soft shadows against integration (`area_reference.h` with boxes in the way), `test_sky.cc` and `test_sky_rules.cc` shadows from the environment against rays, `test_transparent.cc` the transparent background and the radiance written as `.hdr`, `test_cached_frames.cc` the same pictures with and without the disk cache, `test_samples.cc` the samples' sequences (no GPU), `test_pipeline.cc`'s `samples` the plan's lives run sample by sample, and `experiment_b8.cc` (B8, run by hand) ways of submitting 64 samples at 4096²; `experiment_scatter.cc` (B12 to B15 of the scattering plan, run by hand) a prototype of its blur, `experiment_b16.cc` (B16, run by hand) its two color modes, and `test_scatter.cc` scattering's passes against Burley's profile. `dump.cc`, `forgedcc_render_dump`, writes fixed scenes' outputs to compare before and after a change.
  `render/extract/`: the extractor (a document's scene as a render world, `instances.h` the lists of copies that blocks give (coredcc's `RenderInstances`) as placements, `read_mesh.h` any data block's triangles through coredcc's `RenderGeometry`, `complex_facts.h` what only UberTopo says of a complex: face paths, spaces, UV counts,
  `materials.h` the materials of a frame converted once each, and those that the names of a mesh's parts mean, `material_warnings.h` what is said about them, and the
  kit `render`'s lights and camera in `lights.h` and `camera.h`); `tests/render/test_scene.cc`: the scene's lights through `forgedcc::render`, `test_scene_inspect.cc` faces and presets, `test_scene_lights.cc` light documents saved before stages 6a and 6b, and the materials one (`materials_v1.h`) before scattering, drawn against ones made now, `test_scene_area.cc` area lights' units, their objects' scale, the warnings and soft shadows, `test_scene_hdr.cc` `hdrPath` and `transparent`, `test_scene_sky.cc` `environmentShadows`, `test_scene_bounced.cc` bounced light through `forgedcc::render` (its guide is `docs/rendering/bounced-light.md`), `test_scatter_split.cc` (`forgedcc_scatter_tests`) scattering's members, the main pass's split, and a network drawn scattering;
  `render/cut/`: the cut view's geometry, without a GPU (`forgedcc_cut`; `host/render/cut.cc` uses it): `cut.h` is the entry point (`WorldCut`, a render world and a plane in, meshes, areas and overlaps out, kept between calls),
  `clip.h` the plane and the kept triangles, `closed.h` what is left after open triangles are peeled off, `section.h` the segments and the filled face, `overlap.h` faces that meet, filled together,
  `copies.h` an object's copies sorted by the plane, and the lists that draw them in a cut (`docs/renderer/copies.md`), `arrange.h` crossing segments split and triangulated into cells, `sweep.h` the axis along which boxes are compared, `blocks.h` the parts they form, `cells.h` which objects fill a cell, `key_table.h` a flat hash that numbers keys.
  `RenderMesh::spaces` (UberTopo's regions, marked solid or empty) leaves rooms open: `cells.h`, `test_cut_spaces.cc`, and `cut_view/test_cut_rooms.cc` from a document.
  `tests/render/cut/`: its tests (`ctest -R render_cut`), against exact areas, solid angles and what a CSG tree says, `test_cut_copies.cc` copies against an object for each, `test_cut_arrange.cc` the triangulation's order and the sweeps, counted without a clock; `times.cc`, `forgedcc_cut_times`, its times, also of large scenes by name, run by hand.
  `render/gather/`: bounced light, gathered by rays on the CPU, without a GPU (`forgedcc_gather`): `gather.h` is the entry point (`LightGatherer`), `tree.h` the ray tree of objects' own triangles, `copies.h` those of copied meshes with a tree of the copies on top, `material.h` what a triangle reflects; `render/bounced_light.h` keeps it in two textures, which `shaders/gathered.slang` reads at full size. `docs/renderer/bounced-light.md` says how it works, and `render/network/average.cc` finds a network's average colors. `render/network/relief.cc` finds the images behind a Normal Map node, and the nodes and images behind a Bump's Height, which `emit.cc` writes four more times; `shaders/relief.slang` and `shaders/bump.slang` are the two nodes' code (`docs/renderer/lights.md`).
  `tests/render/gather/`: its tests (`ctest -R render_gather`), against known light and path tracing (`reference.h`), its worlds (`worlds.h`, `maker.h`), and `times.cc`, `forgedcc_gather_times`, its times and settings compared, run by hand. `copies/` (`ctest -R render_gather_copies`) has copies against an object for each (`scenes.h`), `test_rays.cc` ray by ray, and `times.cc`, `forgedcc_gathered_copies_times`, their times, run by hand.
  `tests/render/bounced/`: the renderer's (`ctest -R render_bounced`), full-size pictures against path tracing, what is kept between frames and documents, and bounced light with every other setting; `pictures.cc`, `forgedcc_bounced_pictures`, draws pictures and tells times, run by hand.
  `render/extract/smooth_normals.h`: averaged normals for objects that ask for them (`docs/rendering/smooth-shading.md`), without a GPU. `tests/render/smooth/` (`ctest -R "^smooth_"`): shapes against their exact normals, and documents (the limit, undo, shared data, copies, saving).
  `tests/render/bent/` (`ctest -R "^bent_"`): outlines and cavity on bent, twisted and smooth meshes (`shapes.h`), against rays (`judge.h`), with limits on false and missed pixels (`test_bent_lines.cc`).
  `tests/render/sun/`: the split sun map (`ctest -R render_sun`): `test_fit.cc` what the four maps cover, steady texels, the switch and the groups (no GPU), `test_same_fit.cc` the fits against a plain one (`plain_fit.h`) to the last bit (no GPU), `test_sun_shadows.cc` pictures against rays (`truth.h`) on worlds from `tile.h` (a road over hills, a tower), and `sun_times.cc`, `forgedcc_sun_times`, its errors and times, run by hand.
  `render/images/`: image files as a texture's pixels, without a GPU (C4b: `decode.h`, `files.h` with the process's files, `stb_decode.h`, `world_images.h` a world's images read for a picture), tested by `tests/render/images/`;
  `render/image_textures.h` their textures on the GPU and bind group 3, `render/frame_settings.h` a frame's settings and outputs (out of `renderer.h`); the Image Texture node's tests are `nodes_image*` in `tests/render/test_image_nodes.cc` (`node_bench.h` is the bench the node tests share), and `tests/node/image.test.ts` draws a brick house by script;
  `render/output/`: the output files (PNG and `.hdr` through `third_party/stb`, PFM, raw ids).
- `source/forgedcc/host/materials.h`: `forgedcc::objectMaterials`, which material each name of an object's mesh means, for scripts and `document.summary`. `host/node_types.h` (`ts/node_types.ts` for its answers): what a node type of graphs has, and the types that a document's graphs miss, without running a graph.
- `source/forgedcc/host/render_api.h`: `forgedcc::render`, `forgedcc::renderSheet`, `forgedcc::drawnObjects` (what a render would draw) and `forgedcc::compareRenders` for scripts (`docs/rendering.md`), which includes
  `host/render/`: `settings.h` (with `useCameraOf`, `hide`, `isolate`), `result.h` (pixels, ids and their colors, copies' keys, positions, the camera
  used, a sheet's tiles, the cut's areas and overlaps), `document.cc`, the render itself with the process's renderer and each document's render state,
  `views.cc` (named views, framing, `frameOn`, hiding), `sheet.cc` (several views in one picture) and `compare.h`
  (what changed between two renders, on the CPU), `cut.h` the cut view (`SceneCut` cuts the world for one frame and puts it back; the bits it adds to ids; its warnings); `frame.h` is what `document.cc`, `views.cc` and `sheet.cc` share. `tests/render/test_views.cc`:
  views, hiding and sheets through `forgedcc::render`; `tests/render/test_scene_compare.cc`: comparing renders; `test_scene_shadows.cc`: lights and objects left out of shadows.
  `tests/render/cut_view/` (`ctest -R cut_view`): the cut view through `forgedcc::render`, against rays through solids that `parts.h` describes as boxes less boxes, and against models made already cut, `test_cut_linked.cc` objects that share a complex; `pictures.cc` draws pictures for people, by hand.
  `render/output/readable.h`: id colors, the depth as grey and the back faces' 2×2 rule, without a GPU (`tests/render/test_output.cc`). `tests/render/test_extract.cc`: the extractor, without a GPU, and `test_read_mesh.cc` the reader on UberTopo's shapes and on `mesh_block.h`'s test block. `tests/render/test_network.cc`: networks compiled and drawn against the fixed material; `test_nodes.cc` each node against `node_reference.cc`, nodes.slang in C++. `test_extract_uvs.cc` and `test_uv_nodes.cc`: UV sets, extracted and drawn, with layouts written by `uv_layouts.h`.
  `tests/render/relief/` (`ctest -R relief`): normal maps and bumps, `test_normal_map.cc` the node against `relief_reference.cc`, `test_light.cc` light on a linked Normal, `test_frames.cc` whole frames (soft shadows, the sky's, bounced light, data outputs), `test_bump_step.cc` how far apart a Bump reads its heights, at flat angles, `test_bump.cc` a Bump against known slopes and against a normal map, `test_bump_stack.cc` a Bump with other nodes, odd inputs and notes (`bump_bench.h` is what the three share), `test_distance.cc` the roughness of relief smaller than a pixel, against a formula and against a plane drawn 16 times larger, and `pictures.cc`, `forgedcc_relief_pictures`, pictures for people, and `times.cc`, `forgedcc_relief_times`, what relief costs, both run by hand (`gallery.h` has their documents). `tests/render/image_bench.h` is `node_bench.h` with small images.
  `tests/render/materials/`: materials by name (`docs/materials.md`), `test_named_parts.cc` in the extractor (no GPU) and `test_scene_materials.cc` drawn and cut, against an object for each part.
  `tests/render/instances/`: lists of copies from a document's block (`copies_block.h`), `test_instances.cc` in the extractor (no GPU), `test_scene_instances.cc` drawn against an object for each copy, `test_which_copy.cc` which copy a pixel shows, against coredcc's `pick`, `test_cut_instances.cc` copies in the cut view (`scenes.h` has the documents of both), `instances_times.cc`, `forgedcc_instances_times`, their times, and `pictures.cc`, `forgedcc_cut_copies_pictures`, pictures of a cut through copies, both run by hand. `tests/render/extract_doc.h` is the document that it and `test_named_parts.cc` share.
- `kits/renderkit/`: the kit `render` (C3): neutral material, image, light and camera blocks that need only coredcc, so
  another host can load them; the attachments `render.MaterialSlot` (a single material, and one for each name such as `brick`,
  payload version 2; `src/slot.cc` has it and `render.material.assign`, `src/material_names.cc` which material a name means,
  `materialForName`, which the extractor and `forgedcc::objectMaterials` ask) and `render.ObjectShadows` (an object left out of
  shadows, `render.object.setCastShadows`) and `render.SmoothNormals` (the angle up to which an object's normals are averaged,
  `render.object.setSmoothNormals`, `src/smooth_normals.cc`). A light has a member for each kind's unit (`illuminance`, `luminousIntensity`,
  `luminance`; payload version 3), sizes for panels, spheres and spots, and `intensity`, without storage, for scripts (`src/light.cc`). Its own include root;
  `tests/renderkit/` runs it in a bare coredcc Runtime (`bare.h`, the harness; `test_light_units.cc` the light's
  units, version 1 files and `intensity`, `test_light_area.cc` version 2 files, `brightnessIn` and its undo; `test_material_names.cc`, an executable of its own,
  the slot's names, and `test_smooth_normals.cc`, another) and scans its sources for forgedcc or UberTopo includes. The host loads it (and `ubertopo`, then its own kit `forgedcc`)
  in `host.cc` and is strict: a registration outside a kit is refused.
- `third_party/stb/`: `stb_image_write.h` (PNG and `.hdr` output) and `stb_image.h` (reading PNG, JPEG and BMP), vendored.
- `tests/data/`: saved documents with a text of their values (lights written before the light block changes,
  materials before subsurface scattering, material slots before they held names), and `render_dump/`, the dump's pictures and hashes from the renderer before
  its pipeline, and all its hashes before scattering.
- `tests/node/`: the smoke test under plain Node, through coredcc's TS layer; with the GPU, it renders a box, `network.test.ts` a shading network made by script, `image.test.ts` an image texture and `uv.test.ts` an unwrapped model, `scatter.test.ts` subsurface scattering (`support.ts` is what the suites share). `topology.test.ts`, `geometry.test.ts`, `house.test.ts`, `object_save.test.ts`, `steps.test.ts`, `materials.test.ts`, `shading.test.ts` and `crossing.test.ts` (ctest `forgedcc_script_geometry`, `run.mjs --suites`) read complexes through views, make them from arrays, move their vertices, read and write their columns, build a house with the operators (drawn when the GPU is on), save a script's object type defined in a kit, group edits into undo steps, draw a script's object type with a material for each named part, draw a ball with averaged normals, and let sheets such as leaves cross, drawn against separate objects; `bent_shapes.test.ts` (ctest `forgedcc_procedural_bent`) twists a tower and bends a terrace in graphs, with `bent_maker.ts`, and `barrier.test.ts` in the same ctest has a crash barrier follow a road through a bend, with `barrier_maker.ts` and the clicks of `clicks.ts`, and `outlined_house.test.ts` makes an L-shaped house with a set-back floor and a pitched roof, with `outlined_house_maker.ts`; `bridge.test.ts` (ctest `forgedcc_procedural`) has a road cross a river on a bridge and a brook on a culvert, with `bridge_maker.ts`: clicks, cut views through the tunnel, and a brook that moves (`pictures/bridge.ts` draws it, run by hand); `gen_paths.ts` writes the typed paths. `plugin.test.ts` (ctest `forgedcc_plugins`) compiles `plugins/poke.cc` for the image, loads, replaces and removes it, and checks what other builds answer.
- `source/forgedcc/ts/`: forgedcc's TS library for scripts, `forgedcc-script` (`geometry.ts`: `makeComplex`, `box`, `prism`, `setPositions`, `extrude`, `cutHole`, `addFace`, the column helpers and `uvCoords`, views cached by complex; `pick.ts`: `pickKey`; `rows.ts`: `rowsOf`, the table rows of a clicked part of a generated object; `steps.ts`: `undoGroup`, `withInteractive`, `recover`; `materials.ts`: `objectMaterials`; `shading.ts`: `shadeSmooth`, `shadeFlat`; `crossing.ts`: `allowCrossing`, `forbidCrossing`), over UberTopo's `source/ubertopo/dcc/ts/` (`ubertopo-dcc`: keys, views, iterators). The guides are `docs/scripting-geometry.md`, `docs/scripting/procedural-graphs.md` and `docs/scripting/procedural-bridges.md`. `plugin_build.ts` is an entry point of its own that needs no bindings: `buildPlugin`, which compiles a C++ plugin (`docs/plugins.md`).
- `source/forgedcc/ts/headless/`: the headless mode, JSON-RPC over stdin and stdout, started by `tools/headless.mjs`: `front.ts` the process a client talks to, `supervisor.ts` its checkpoint and what replaces a worker that died, `worker.ts` the one that loads forgedcc, `document.ts` the open document and its copy in memory, `host_session.ts` making a document, `script/` running a client's script, `methods/` the table of methods, `render/` pictures, the renders kept for comparing and the lists of objects, `summary.ts` what `document.summary` lists, `values.ts` values as JSON, `style.ts` what differs between its two front ends, `notices.ts` what the next request has to be told, `recovered.ts` copies of documents that were not saved (the MCP server's only). The guide is `docs/headless.md`. `tests/node/headless.test.ts` and `tests/node/headless/` (ctest `forgedcc_headless`) drive it through its pipes. `tools/bundle-ts.mjs` has the bundling steps it shares with `tests/node/run.mjs`.
  `mcp/` is the other front end, started by `tools/headless.mjs --mcp`: a server of the same methods as tools for language models, on the official MCP SDK. `serve.ts` is its start and end, `session.ts` the queue of calls, forgedcc's process and what is written when the client goes, `cancelled.ts` what a cancelled call did all the same, `tools.ts` the methods as tools, `results.ts` answers as MCP content and `instructions.ts` what a model is told. `reference.ts` has the two tools that explain forgedcc and need no process: `guide` (`guide.ts` its topics, `guide_text.ts` sections of `docs/headless.md`, `docs/scripting-geometry.md`, `docs/scripting/procedural-graphs.md`, `docs/plugins.md` and `docs/plugins/graph-nodes.md` as their text) and `script_api` (`script_api.ts`, the search in the index that `tools/script-api.mjs` makes from the script libraries when the launcher bundles). The guide is `docs/mcp.md`. `tests/node/mcp.test.ts` and `tests/node/mcp/` (ctest `forgedcc_mcp`) drive it with the SDK's client.
  `plugins/` is C++ plugins in both front ends (`docs/plugins.md`): `compiler.ts` compiles one in the front process, `code_files.ts` keeps a plugin that was sent as text in a file, `diagnostics.ts` picks the compiler's messages for an answer, `loaded.ts` has the worker's plugins, which every document gets, and `records.ts` what the two processes tell each other. `methods/plugins.ts` has the methods, and `supervisor.ts` loads the plugins again after a crash. `tests/node/headless_plugins.test.ts` with `headless/plugins.ts` (ctest `forgedcc_headless_plugins`) and `tests/node/mcp_plugins.test.ts` with `mcp/plugins.ts` (ctest `forgedcc_mcp_plugins`) test them, with the plugins in `tests/node/plugins/` (`nodes.ts`: those with nodes for graphs, tested by `headless/plugin_nodes.ts`, which also compiles and runs the examples of their guide, `docs/plugins/graph-nodes.md`).
- `apps/viewer/`: a basic Electron viewer for `.forge` files over the headless mode (`docs/viewer.md`). Its window is not in ctest. `shown.mjs` asks for the document and decides when to wait after a crash, without Electron; `tests/node/mcp/viewer.ts` tests it (ctest `forgedcc_mcp_plugins`). `pnpm viewer` starts it; with `--mcp` it serves the MCP server over HTTP (`headless/mcp/http.ts`, tested by `tests/node/mcp/http.ts`).
- `tools/`: `devshell.cmd`, `cache.mjs` (the shared sccache), `install-node-api.mjs`, `s3.mjs` (`s3/parts.mjs` shares its tests out over CI's machines), `fp-report.mjs`, `fit_ltc/` (the area lights' table, run by hand; `docs/building.md`).

### Build and test
Details: `docs/building.md`. Through `tools\devshell.cmd` (VS 18; from Git Bash set `MSYS_NO_PATHCONV=1`).
- First: `node tools/install-node-api.mjs`, `node tools/cache.mjs setup`.
- Configure: `tools\devshell.cmd cmake --preset native-clang`
- **Tests compile only in RelWithDebInfo** (owner, 2026-12-16; every preset; `cmake/ForgedccTestPolicy.cmake`,
  `docs/plans/2026-12-16-tests-only-in-relwithdebinfo.md`). Debug builds libraries and `forgedcc.node` only; the one
  Debug test is UberTopo's `test_dcc_guard` (the write guard is on in Debug only; its target is `ut_tests_dcc_guard`).
  - **`SceneSettings::auditLookups` (on in Debug builds of the host) is checked only by a test compiled in Debug.**
    Build one by name: `cmake --build build/native-clang --config Debug --target <test>`, then run it with
    `ctest --test-dir build/native-clang -C Debug -R <test>`. Nothing else exercises it.
  - A new test executable goes through `forgedcc_add_test` and `forgedcc_test_targets` (the policy file), not
    `add_test`/`add_executable` alone.
  - **At most 200 test executables in the four repositories, and 10 minutes of ctest for `--full` on CI** (owner, 2026-12-29;
    `docs/building.md`, "Test programs and their time"). A new GPU case goes in a `forgedcc_gpu_test` batch, not a test of its own.
- Build: `tools\devshell.cmd cmake --build build/native-clang --config RelWithDebInfo -j 4`
- Test: `tools\devshell.cmd ctest --preset native-clang-release`. One test: `-R forgedcc_smoke`.
  `native-clang-debug` runs only `test_dcc_guard`.
- Everything, judged (a test that didn't run fails): `node tools/s3.mjs native-clang-release`.
  It and the `-release` test presets leave out the tests labelled `long`. When a pin moves, add `--full` (preset: `native-clang-release-full`).

## Default rules

### Subagents
- Give each stage of work to a fresh subagent with a short written brief. Don't send the next stage to one that has
  already finished: its whole old context is written to the cache again.
- A subagent's prompt cache lasts 5 minutes. While waiting for a long build or test run, it must not end its turn and
  sleep until the command finishes: wait in steps of under 5 minutes (for example a check with a 4 minute timeout)
  until the command is done. Say so in the subagent's brief.

### Code comments

- Ordinary code comments (not doc comments) are at most 5 lines.
  - Exception: about one longer comment per 200 lines of code is allowed, for things like a
    section overview or an explanation of a tricky algorithm.
- Doc comments (docstrings, JSDoc, Doxygen, `///`, and the like) have no length limit.
- Math-heavy comments (derivations, formulas, numerical reasoning) have no length limit.
- Temporary comments have no length limit, but must start with `CLAUDENOTE:` so they can be
  found and stripped later (`grep -rn "CLAUDENOTE:"`).

### Documentation and plans

- Documentation goes in `docs/`.
- Plans go in `docs/plans/` and must be committed to the repo, not left in a scratch folder
  or only in the conversation.
- Pressure-test every plan before implementing it, which means trying to falsify it. Always
  do this in a fresh subagent. Give the subagent the plan and the code, but withhold your own
  reasoning, so that the author's view does not steer the subagent's attempt. Tell it to:
  - List the claims the plan depends on (about the code, the data, performance, APIs) and
    try to prove each one false: read the code, run a quick experiment, or find a
    counterexample.
  - Construct concrete inputs or scenarios that would make the plan fail.
- Record in the plan file which claims survived, which broke, and how the plan changed.
- Keep a running debugging guide in `docs/debugging.md`. When a bug takes real effort to
  track down, add an entry: symptom, cause, fix, and how to spot it next time.

### File size

- When a source file grows past 35 KB, split it into smaller files.
  Split along real boundaries of responsibility, and give the pieces a subdirectory structure
  that reflects them (for example `parser/lexer.ts`, `parser/ast.ts`), not `foo1.ts` and
  `foo2.ts`.
- When a documentation file grows past 35KB split it into smaller files.  Try to create/use 
  an intelligent subdirectory tree.  When splitting plan files, create a master task list file that
  links to individual post-split files.  When spitting debugging.md create a docs/debugging/ folder
  and put split files there.
- Generated files, vendored code, lockfiles, and data files are exempt.
<!-- default-rules:end -->
