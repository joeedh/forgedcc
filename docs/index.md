# forgedcc documentation

## Guides
- [Profiling the build](build-profiling.md): where compile time goes, how to measure it without being fooled by other builds, what has been found.
- [Building and testing](building.md): prerequisites, presets, the S3 run, the build cache, CI.
- [Rendering from a script](rendering.md): calling `forgedcc::render`, every setting, the result, and the presets.
  - [Views, sheets, hiding and cutting](rendering/views.md)
  - [Lights and shadows](rendering/lights.md), with averaged samples
  - [Showing shapes](rendering/shapes.md): back faces, ambient occlusion, faces, outlines, cavity and sharpening
  - [Averaged normals for bent shapes](rendering/smooth-shading.md): when to use them, which angle, and objects that share their data
  - [Materials, images and objects of scripts](rendering/surfaces.md)
  - [Files and pixel data](rendering/outputs.md): ids and their colors, depth, positions, `.hdr` files and transparent backgrounds
  - [Comparing renders](rendering/comparing.md)
- [Bounced light](rendering/bounced-light.md): light that goes from surface to surface: the setting, what it costs, exposure for rooms, comparing renders, and what it doesn't do.
- [Several materials in one object](materials.md): which material the name of a part means, assigning one to a name, asking what is drawn, and the warnings.
- [Color spaces](color.md): what stored colors mean (linear Rec. 709), the renderer's working space and output.
- [Geometry from scripts](scripting-geometry.md): making, reading and editing UberTopo complexes from TS: keys, views, the operators, bending and twisting, columns, picks, undo groups and drags, saving script object types, and what to do when no command fits.
- [Procedural graphs from scripts](scripting/procedural-graphs.md): objects that a graph makes, such as buildings: values and lists, materials, face keys, the table rows of a clicked part, wires, repeated bodies, errors, twisting and bending a shape, parts that follow it, barriers along a bend, and houses with their own outline and a pitched roof.
  - [Lakes and rivers](scripting/procedural-water.md): the order of the steps, roads and trees near water, and a whole graph as an example.
  - [Bridges and culverts](scripting/procedural-bridges.md): a road over a river on a bridge, and over a brook that flows through a tunnel: the order of the steps, a whole graph, clicks and cut views.
- [C++ plugins](plugins.md): new commands and nodes in C++, compiled and loaded while forgedcc runs: a whole example, the methods of the headless mode and the MCP server, editing a complex, compiler errors and crashes; then building one by script, which builds of forgedcc can, and how the image exports its symbols.
- [Nodes for procedural graphs in C++ plugins](plugins/graph-nodes.md): when to write one, a whole plugin and a script that shows what it makes, reading and making values, changing a node, documents that need a plugin, and crashes.
- [Headless mode](headless.md): forgedcc without a window, driven by another program over stdin and stdout: a whole session, scripts, and checking an edit with pictures. [Methods, values and errors](headless/methods.md) is its reference.
- [MCP server](mcp.md): the headless mode as tools for language models: adding it to Claude Code, the tools, what a script can do, and allowing or denying single tools.
- [The viewer](viewer.md): an Electron window that opens a `.forge` file, to orbit it, hide objects and switch presets; with a model over MCP, and what it does after a crash.

## How it works
- [The renderer, inside](renderer/README.md): passes, the target pool, many copies of a mesh, shadows, lights, readable data, and the rules for a change.

## State
- [Task list](tasklist.md): the plans, their state, what is open, and the pins forgedcc builds against.
  - Notes on the plans, stage by stage: [rendering](tasklist/plans/rendering.md), [scripting, the headless mode and tools](tasklist/plans/scripting-and-headless.md).
  - Earlier pins, what each brought and what was checked: [from 2026-12-30](tasklist/pins/from-2026-12-30.md), [from 2026-12-24 to 2026-12-30](tasklist/pins/from-2026-12-24.md), [from 2026-12-16 to 2026-12-23](tasklist/pins/from-2026-12-16.md), [from 2026-12-02 to 2026-12-15](tasklist/pins/from-2026-12-02.md).
  - [What forgedcc asked UberTopo for](tasklist/pins/ubertopo-requests.md) and [what changed in coredcc](tasklist/pins/coredcc-changes.md).
  - [Known failures elsewhere](tasklist/known-failures.md): tests of other repositories that fail now and then.
- [Debugging](debugging.md): problems that took effort to find, and techniques worth reusing. The entries are in `debugging/`, one file for each area.

## Strategy
- The shared map is coredcc's
  [DCC host integration strategy](https://github.com/joeedh/coredcc/blob/master/docs/plans/2026-12-01-dcc-host-integration-strategy.md)
  (`C:\dev\coredcc\docs\plans\2026-12-01-dcc-host-integration-strategy.md`). forgedcc owns its Tracks C and D.

## Design
Designs that no plan exists for yet.
- [Animation and rigging for coredcc](design/animation/README.md): a proposal to coredcc and UberTopo, not built: driven values for any property, curves and actions in layers, skeletons and rigs compiled to flat programs, deformation on the CPU and the GPU, a pose cache, targets, and the decisions it asks of the owner.

## Plans
Each is pressure-tested by a fresh agent before it is implemented, and records what survived and what broke.
- [S3: one native image as a `.node`](plans/2026-12-01-s3-one-native-image.md): coredcc, UberTopo and one litestl in `forgedcc.node`, loaded under plain Node.
- [S2: Slang to WGSL through Dawn](plans/2026-12-01-s2-slang-wgsl-dawn.md): the shader language and the native WebGPU, and how both come into the image.
- [S4: what of sculptcore's `gpu/` to keep](plans/2026-12-01-s4-sculptcore-gpu.md): ideas kept, code dropped; webgpu.h is the interface, Dawn natively, a recording layer for the page later.
- [C2: the offscreen PBR renderer](plans/2026-12-01-c2-offscreen-pbr.md): a render world, an extractor and a renderer on webgpu.h; PBR with a shadowed sun and IBL; depth, normal and id outputs; `forgedcc::render` from scripts.
- [C4: shading networks](plans/2026-12-13-c4-shading-networks.md): coredcc graphs of kind `render.shader` in the kit `render`, compiled to Slang by forgedcc; values without recompiling.
- [Subsurface scattering](plans/2026-12-21-subsurface-scattering.md): the implementation plan for the pipeline's item 9, draft 2, pressure-tested; the owner answered its questions; done (stages 0 to 3, 2026-12-22).
- [Open items after scattering](plans/2026-12-22-open-items.md): eight items set aside, handed to forge-planner to distribute (2026-12-22).
- [Point light shadows: fewer draws, faster tests](plans/2026-12-22-cube-shadow-speed.md): the cube tests' checking code made faster with the same results, and each cube face drawing only the casters it sees. Draft 2, pressure-tested.
- [The renderer's pipeline](plans/2026-12-17-renderer-pipeline.md): the approved high-level design: a configurable list of passes, AO, cavity, sharpening, scattering, point and area light shadows, accumulated frames.
- [Bounced light](plans/2026-12-24-bounced-light.md): global illumination: light gathered by rays on the CPU before the frame, compared with bounce lights. Draft 3; stages 0 to 3 are done ([how to use it](rendering/bounced-light.md), [how it works](renderer/bounced-light.md)).
- [The cut view](plans/2026-12-19-cut-view.md): a plane cuts the scene for one render; solids show filled cut faces, with areas and overlaps. Built.
- [The cut view leaves rooms open](plans/2026-12-20-cut-view-open-rooms.md): spaces marked empty aren't filled. Built.
- [C4b: image textures](plans/2026-12-20-c4b-image-textures.md): image files on materials, with box mapping first. Stages 1 to 3 built: reading files, Box and Flat projections drawn, and the guide (rendering.md, "Image textures"). Stage 4: UV sets, the UV Map node, and a model unwrapped by script (rendering.md, "UVs").
- [Drawing through coredcc's render geometry](plans/2026-12-21-render-geometry-source.md): the extractor asks any block for its triangles, in place of its own reader of complexes. Built.
- [The active UV set](plans/2026-12-22-active-uv-set.md): an empty UV Map (or Flat with nothing linked) reads each model's active UV set. Built.
- [UberTopo geometry editable by script](plans/2026-12-22-script-geometry.md): reads, topology views and TS iterators, making a complex from arrays, bulk positions, columns, the first operators, and saving script object types, across forgedcc, UberTopo and coredcc. Draft 2, pressure-tested once, approved (2026-12-23); done: stages 0 to 8 built, merged to UberTopo's and coredcc's masters (2026-12-23).
- [Drawing script objects' own geometry](plans/2026-12-22-script-object-geometry.md): objects of a script's type with `renderGeometry` are drawn, their errors skip only them, and a render or an edit from inside their slots is refused. Built.
- [A basic viewer for `.forge` files](plans/2026-12-29-forge-viewer.md): Electron over the headless mode. Pressure-tested and built (2026-12-29).
- [The viewer shows what the model renders](plans/2026-12-29-viewer-camera.md): the scene's camera and exposure in the window; `width`, `height`, `ev100` and `pointShadowSize` in `render`. Pressure-tested and built (2026-12-29).
- [`pnpm viewer --mcp`](plans/2026-12-29-viewer-mcp.md): the viewer serves an MCP server and shows what the model does. Pressure-tested and built (2026-12-29).
- [Headless mode with a remote protocol](plans/2026-12-23-headless-mode.md): forgedcc without a window, driven by another program over stdin and stdout; later an MCP server. Pressure-tested, approved and built (2026-12-23).
- [forgedcc as an MCP server](plans/2026-12-24-mcp-server.md): the headless mode's methods as tools for Claude Code and other MCP clients, with pictures, documentation and unsaved work kept. Stages 1 to 3 are built.
- [Large scenes: faster headless requests](plans/2026-12-23-large-scene-speed.md): saves to memory that reuse what didn't change, across coredcc, UberTopo and forgedcc; lists and cuts of thousands of objects. Pressure-tested, with times before and after.
- [Packing meshes into shared GPU buffers](plans/2026-12-24-mesh-gpu-packing.md): meshes as ranges in a few large buffers, for faster first cuts and less memory with thousands of objects. Draft 2, pressure-tested, approved without merged draws (2026-12-23); both stages built, with the times and memory reached.
- [Several materials in one object](plans/2026-12-24-object-materials.md): which material a name such as `brick` means, and drawing an object whose triangles have different materials. Pressure-tested, approved and built (2026-12-25); how to use it: [materials.md](materials.md).
- [Generated buildings in forgedcc](plans/2026-12-25-generated-output.md): objects that UberTopo's procedural graphs make, drawn, changed and picked by scripts. Stages 3 and 4 of UberTopo's plan, built (2026-12-25), and the wires of stage 5 (2026-12-26).
- [Repeated bodies as copies: outcome](plans/2026-12-27-bodies-as-copies-outcome.md): the insulators of a power line and other detailed bodies that a graph places often, drawn as copies of one mesh. Stage 4 of UberTopo's plan, built (2026-12-27), with times off and on, the limit of the cut view and the pictures compared.
- [Drawing many copies of one mesh](plans/2026-12-25-draw-instances.md): power lines, fences and forests: a block's list of instances drawn with one call for up to 256 copies, and which copy is at a pixel. Draft 2, pressure-tested, approved; all 5 stages, the renderer, the lists of a document's blocks, which copy is at a pixel, the cut view and bounced light, are built (2026-12-26; [how it works](renderer/copies.md), [what a user sees](rendering/surfaces.md#many-copies-in-one-object)).
- [Copies in the cut view](plans/2026-12-26-copies-in-the-cut-view.md): stage 4 of drawing many copies, built (2026-12-26): what was measured, what differs from the plan, and what bounced light needs to know about a cut's lists.
- [A faster cut view](plans/2026-12-26-faster-cut.md) for many separate outlines and many copies: what is slow, what areas count twice, the changes and their goals. Draft 2 (2026-12-26), built.
  - [Pressure test](plans/2026-12-26-faster-cut/pressure-test.md): why the triangulation and the faces are slow, what counting each cell once changes, and what the limit costs (2026-12-26).
  - [Outcome](plans/2026-12-26-faster-cut/outcome.md): both parts as built, with times, memory, what was compared and the faults tried (2026-12-27).
- [Copies in bounced light](plans/2026-12-26-copies-in-bounced-light.md): stage 5 of drawing many copies: one ray tree for each mesh, shared by its copies. Built (2026-12-26), with what was measured and what differs from the plan.
- [Normal maps and height maps](plans/2026-12-26-normal-and-height-maps.md): relief from image files and from noise, with two shader nodes that work with `BOX` and with UVs. Approved and built (2026-12-26); the guide is in [surfaces.md](rendering/surfaces.md#relief-from-normal-and-height-maps).
- [Sun shadows on large objects](plans/2026-12-26-sun-shadows-on-large-objects.md): why a large terrain shows dark patches and loses shadows when the sun is low, and four shadow maps by distance in place of one, in the same memory. Pressure-tested, approved and built (2026-12-26).
- [Smaller RelWithDebInfo builds](plans/2026-12-29-smaller-builds.md): what takes the space, tests on shared libraries with clang-cl and MSVC, and which symbols those export. Built and pressure-tested (2026-12-29).
- [Nodes of procedural graphs from C++ plugins](plans/2026-12-31-plugin-graph-nodes.md): plugins add, replace and remove nodes; what coredcc, UberTopo and forgedcc need for it. Pressure-tested; stages 1 to 5 are built, stage 6, a trial with a model, is open (2026-12-31). [The guide](plugins/graph-nodes.md) says how to use them.
- [Bridges and culverts in forgedcc](plans/2026-12-31-bridges-in-forgedcc.md): what the cut view, clicks and overlaps show of a bridge and a culvert, times, and a fault at the edge of a tile, since repaired (2027-01-01).
- [Twisting and bending in graphs](plans/2026-12-29-graph-bending-in-forgedcc.md): twisted towers and curved terraces. forgedcc's part of UberTopo's plan, built (2026-12-29): what pictures show, the angle for smooth shading, and two faults found. Balconies, lamps and other placed parts that follow the shape (2026-12-30).
- [Sheets that cross](plans/2026-12-29-crossing-sheets.md): leaves, grass and cloth, whose faces may cross each other. forgedcc's part of UberTopo's plan, built (2026-12-29): the script functions, what pictures and cuts show, and known limits.
- [Bent, twisted and smoothed meshes](plans/2026-12-28-shading-bent-meshes.md): why the `inspect` view shows false dots and black faces, a line rule without them, and averaged normals for objects that ask for them. Pressure-tested, approved and built (2026-12-28).
  - [Outcome](plans/2026-12-28-shading-bent-meshes/outcome.md): both parts as built, with what differs from the plan and what was measured.
- [A faster first picture](plans/2026-12-23-renderer-startup.md): what the renderer compiles is kept on disk between processes; the first picture of a process takes 0.6 to 1.1 s in place of 6 to 8. Pressure-tested and built.
- [The agent harness](plans/2026-12-23-agent-harness.md): modeling tasks with geometric checks. Put off by the owner (2026-12-23); the headless mode comes first.
- [D1: path.ux's model hook](plans/2026-12-15-d1-pathux-model-hook.md): a native model under a path prefix in path.ux, one undo record per drag, and the model's own unit text.
- [Tests only in RelWithDebInfo](plans/2026-12-16-tests-only-in-relwithdebinfo.md): the build policy that keeps the build folder small; Debug builds no tests but `test_dcc_guard`.

- UX model language, interaction behaviour model and the DCC interaction-standards survey moved to path.ux (`C:/dev/path.ux/documentation/plans` and `documentation/research`, 2026-12-03); see `C:/dev/path.ux/resume.md`.

## Research
- [C++ plugins: an experiment](research/2026-12-25-cpp-plugin-experiment.md): an UberTopo operator compiled, loaded, replaced and undone while forgedcc runs: what works, what crashes, times, and what the plan had to settle. [C++ plugins](plugins.md) is what was built.
- [Packing many meshes into shared GPU buffers](research/2026-12-24-mesh-gpu-packing.md): design report (steps 1 and 2 are built since, step 3 was turned down): where pictures and cuts of thousands of objects spend their time and memory, the options with a prototype's numbers, a recommendation in stages, and questions for the owner.
- [Renderer pipeline: experiments and test results](research/renderer-pipeline/README.md): the measurements behind the renderer's choices, and each stage's errors, times and memory.
- [Script geometry: what the API surfaces allow, and where they stop](research/2026-12-22-script-geometry-api-gaps.md): what a script can do with UberTopo complexes today, UberTopo's transactions against coredcc, 32 gaps with evidence, and the owner's decisions.
- [Boundaries between the repositories](research/2026-12-16-repository-boundaries.md): litestl, coredcc, UberTopo and forgedcc; where procedural systems belong; recommendations.
- [S4 survey: sculptcore's GPU layer](research/2026-12-01-s4-sculptcore-gpu-survey.md): what exists, with file and line.
