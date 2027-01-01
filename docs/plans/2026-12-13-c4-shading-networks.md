# C4: shading networks

Status: plan, revised after its pressure test ("Pressure test", near the end), which found that the node types
wait on coredcc's G3, that exposure and positions can't be handled on the CPU as the fixed material handles
them, and that programs, Slang modules and the values buffer would grow or clash across documents. The owner
answered its questions on 2026-12-13 ("Decided by the owner"). Nothing is built.

Track C, step 4 of [the host integration strategy](https://github.com/joeedh/coredcc/blob/master/docs/plans/2026-12-01-dcc-host-integration-strategy.md)
(§8, "Shading networks"). With coredcc's step 6 it makes milestone 3: "Shading networks, edited from scripts".
coredcc's side is its plan `docs/plans/2026-12-13-a6-compiled-graphs.md` (at `12446c6`; G1 and G2 built).

## Goal and non-goals

**Goal:** a script builds a shading network as a coredcc graph, attaches it to a `render.Material`, and the
renderer draws the material with a shader compiled from the network. Editing a value in the network doesn't
recompile; editing its structure does, in about 100 ms on the GPU.

**Not in C4** (each item below is later work, and is listed so that no stage of C4 waits on that item by accident):
- Image textures, UV sets and the image block. They need an image block with a color-space field
  (`docs/color.md`), texture upload, and UVs from the geometry source. That is C4b.
- Normal and bump inputs, displacement, alpha, transparency and volumes. The prepass and shadow pass stay as
  they are.
- A material's own parameters exposed from the network's interface. A root `graph.input` takes its defaults.
- Functions per group in the generated code. coredcc's view expands groups.
- A node editor (milestone 4), and compiling off the script's thread (the window's, milestone 4).

## What exists

Checked in the code on 2026-12-13 (forgedcc `51abeaa`, coredcc `12446c6` for G1 and G2).

- **The renderer has a program hook** (`render/renderer.h:131`, `addProgramForTest`): a main-pass fragment
  shader in WGSL with the fixed material's bindings, made into two pipelines (1 and 4 samples,
  `renderer.cc:357-359`). `RenderMaterial::program` picks it (`render/world.h:113`); 0 is the fixed material. A
  program that's missing or failed draws as 0, and the frame counts it.
- **Draw lists are one per program** (`render/cache.h`). Per-object values go through `ObjectData`
  (`render/shaders/frame.slang:32`), so lists need no change when materials share a program
  (`cache.cc:275-323`).
- **Bind group 1 is the renderer's one `materialGroup_`** (`renderer.h:225`), bound into bundles when they are
  encoded (`passes.cc:107`). A bundle's key is the view's generation and the pipeline (`passes.cc:18`).
- **Exposure and ranges are applied on the CPU:** the extractor multiplies emission by strength and exposure,
  and clamps every value to its range with a warning (`render/extract/extract.cc:46-65`).
- **Positions on the GPU are relative to the camera** (`render/view.h:6-7`). A complex's positions are
  tile-local; the object's matrix carries its frame's origin (`render/extract/extract.h:45-49`).
- **Shading is a function:** `shade(view, ..., Surface s)` in `shaders/lighting.slang`, a sum of terms per
  surface. The 65000 clamp is in `mainFragment` (`mesh.slang:56`).
- **`mesh.slang` isn't a module:** its bindings and `VertexOut` are declared inline (`mesh.slang:7-28`).
- **Slang compiles at run time** in one long-lived session (`renderer.cc:149`). `compileSource` loads each
  module into it with no way to unload it (`gpu/shader_compiler.cc:464`). `PipelineSet` can't release one
  pipeline (`gpu/pipelines.h`). S2 measured an edited network ready to draw in 84 ms on the GPU with one
  pipeline (`docs/plans/2026-12-01-s2-slang-wgsl-dawn.md`, "Outcome"); a reused module name can return the
  cached module (S2's spike used nonces, `spikes/s2/timing.cc:96`).
- **One renderer for the process,** a cache per document (`host/render_api.h:7-12`).
- **`render.Material`** (`kits/renderkit/include/renderkit/renderkit.h:46`) has plain fields written as a bag
  (`kits/renderkit/src/fields.h`), with unread entries kept and their references reported by `forEachRef`.
  `BagRefs` supports pointer entries (`coredcc/lib/bag_refs.h:30-55`); the material passes an empty one today.
- **coredcc after G1 and G2:** a compiled kind, node types of it with no kernel and no outputs,
  `newGraph(lib, name, kind)`, `core.graph.new` with `kind`, `nodeTypes(ctx, kind)`. **Not yet:** the `color`
  socket type and the conversions (G3; before it `output(name, "color")` fails, `graph/node_type.cc:505-508`),
  the flattened view (G4), `valueParam`, the key, the hash and `values` (G5).
- **The host loads the kit `render` before it registers `coredcc.GraphDef`** (`host.cc:130`, `:100`).

## The design

### 1. Where things live

- **The kit `render` (`kits/renderkit/`) owns the network's data:** the kind `render.shader`, the closure
  payload type, every shader node type, and the material's pointer to its network. They need only coredcc,
  like C3's blocks, so another host that loads the kit can open, edit and save a network without forgedcc.
- **forgedcc owns the meaning:** the compiler (`render/network/`), each node's Slang body
  (`render/shaders/nodes.slang`), the program cache and the renderer's changes.
- **The kit calls `registerGraphCommands` to register coredcc's graph commands.** The call is idempotent, so the kit
  works in a bare Runtime and in a host that loads the kit before registering those commands.
- The kit's source scan (`tests/renderkit/`) keeps checking that it includes nothing of forgedcc's.

### 2. The kind, the closure and the node types

- **Kind:** `render.shader`, registered in the kit's scope.
- **Closure:** `render.Closure`, an empty struct registered with `addPayloadType`. It has no literal and links
  only to a closure (coredcc's rule).
- **Node types**, all of kind `render.shader`, with no kernel. A param marked *code* changes the generated
  code; every other param and every unlinked literal is a *value*, read at draw time.
  - Until coredcc's G5 the compiler keeps this split in its own table per node type. From G5 the node types say
    it themselves (`NodeTypeDef::valueParam`).

| Node type | Inputs | Outputs | Params |
|---|---|---|---|
| `render.shader.output` (Material Output) | Surface (closure) | none | Active (bool) |
| `render.shader.principled` (Principled BSDF) | Base Color (color), Metallic, Roughness (float), Emission Color (color), Emission Strength (float) | BSDF (closure) | none |
| `render.shader.mixShader` (Mix Shader) | Factor (float), A, B (closures) | Shader (closure) | none |
| `render.shader.math` (Math) | A, B (float) | Value (float) | Operation (enum, *code*) |
| `render.shader.vectorMath` (Vector Math) | A, B (vec3), Scale (float) | Vector (vec3), Value (float) | Operation (enum, *code*) |
| `render.shader.mixColor` (Mix Color) | Factor (float), A, B (color) | Color (color) | Blend (enum, *code*), Clamp (bool, *code*) |
| `render.shader.colorRamp` (Color Ramp) | Factor (float) | Color (color), Alpha (float) | Stops (list of {position, color, alpha}, `maxCount` 32), Interpolation (enum, *code*) |
| `render.shader.geometry` (Geometry) | none | Position, Normal, Object Position (vec3) | none |
| `render.shader.noise` (Noise Texture) | Vector (vec3), Scale, Detail, Roughness (float) | Factor (float), Color (color) | none |
| `render.shader.value` (Value) and `render.shader.rgb` (RGB) | none | Value (float) / Color (color) | the constant, a *value* |

- The defaults of Principled's inputs are `render.Material`'s defaults, so a new Principled node draws like a
  new material.
- The compiler treats **Detail** as a value. The shader uses Detail as its loop count, capped at 15, and the compiler warns when Detail is above 15.
- **A ramp's stops** are a value with a largest length of 32 (`maxCount`), so moving a stop never recompiles.
  A file or another host with more is cut to 32, with a warning.
- **Geometry:**
  - *Position* is in the world. The camera's origin goes in `ViewData`, since the GPU's positions are relative
    to it. Far from the world's origin it has float's precision.
  - *Object Position* is the mesh's own coordinates as stored. For a complex those are tile-local, so a change
    of its frame's origin moves the pattern, as editing the mesh would.
- UI names and descriptions follow "Visual design" in `docs/tasklist.md`.
- **Why `value` and `rgb` of our own:** a node type has one kind, and coredcc's `value.*` nodes are evaluated.

### 3. The material's pointer

- **`render.Material` gets `network`**, an Optional `OptStrong` pointer to a `coredcc.GraphDef`, kept in a
  `BagRefs` beside the material's bag (coredcc's pattern for a bag with pointers), set through its cell so
  that the write is undoable. Empty means the material's own fields, as today.
- **A file from before C4** has no `network` entry, and reads as empty.
- **The pointer accepts any graph** (coredcc can't limit a pointer to a kind). The extractor checks the kind;
  a graph of another kind draws with the fixed fields and a warning.
- **A command for agents, `render.material.newNetwork`:** makes a network with an Output and a Principled node
  linked, Principled's literals copied from the material's fields, and points the material at it. One undo
  step. The pointer keeps the network alive; a network a script makes with `core.graph.new` and never assigns
  can be purged, as any unused block can.

### 4. Closures

- **A closure is a weighted set of Principled lobes, decided at compile time,** one entry per Principled node
  of the view. A Principled node is weight 1. Mix Shader scales A's weights by 1 − factor and B's by factor,
  and adds weights of the same node, so a chain of mixes that read one node twice stays one lobe per node.
- **The output's radiance is Σ wᵢ · shade(sᵢ),** clamped at 65000 after the sum. `shade` returns a sum of
  terms per surface, so this is a mix of the shaders' results, as Blender's Mix Shader is.
- **At most 8 lobes;** more draws with the fixed fields and a warning. Each lobe calls `shade`, so the sun's
  shadow visibility is computed once and passed to each call.
- **A closure input with nothing linked is black:** an Output with no Surface draws black (with no warning, as
  in Blender), and an unlinked side of a Mix Shader adds nothing.

### 5. The compiler

`render/network/compile.h`: from coredcc's flattened view (G4) to Slang source and the material's values. It
runs in the extractor, which has no GPU: its result is text and numbers.

- **Root: the active output** (the owner, 2026-12-13, after Blender, which draws the output selected last).
  - An output's `isActive` param (named `active` until N3, which coredcc reserves) says which. `render.shader.setActiveOutput(network, node)` sets it on one output
    and clears it on the others, as one undo step; milestone 4's editor calls it when an output is selected.
    The nodes aren't reordered.
  - `newNetwork`'s output is active. An output that is added later isn't active, unless that output is the only one in the network.
  - With no active output, or several (after a paste), the first added among them (node order) draws, with a
    warning. Node ids are random, so the lowest id would be an arbitrary one (changed in N4).
  - Only the chosen output is passed to `flattenGraph` as the root, so `active` never changes the program. From
    G5 it is a `valueParam`, which keeps it out of the structure key (forge-planner, 2026-12-13).
  - With no output node, the fixed fields and a warning.
- **The walk** is the view's order: each node becomes calls to its Slang function in `nodes.slang`, each link a
  local variable, each cast of a link's chain a call to the cast for that pair (coredcc's table in its plan's
  §3). The luminance weights come from `ViewData`, divided by their sum: coredcc's color to float is a
  weighted mean, `R + (wg/s)(G − R) + (wb/s)(B − R)`, so a gray stays that gray.
- **An unlinked input, a value param, a root interface default:** a read from the material's values, at an
  offset the compiler assigns in the view's order.
- **A code param:** written into the source as a constant.
- **Principled clamps its inputs on the GPU** to the fixed material's ranges (base color, metallic and roughness
  to 0 to 1, strength to 0 and up), and multiplies emission by exposure there.
- **What falls back to the fixed fields, with a warning naming the material and the node:** a node of unknown
  type or of another kind, an error in the view's list, more than 8 lobes, a Slang or pipeline failure.
- **The compiler's version is written into the source,** so a new compiler gives new text.
- **A network shared by several materials** is compiled once a frame, not once per material.

### 6. The renderer

- **Exposure moves to the GPU for every material,** the fixed one too, as a value in `ViewData`. The extractor
  stops multiplying emission by it, so a network's linked emission and the fixed material's get the same
  exposure in the same place. `ViewData` also gets the camera's origin and the luminance weights (the
  document's Runtime setting, coredcc G3).
- **The world gets a materials table:** each material once, with its program's source text and its values.
  An object refers to its row. `RenderMaterial` stays small, since it is copied into every object.
- **The values buffer is the document's:** a storage buffer of `float4` in bind group 1, owned by the
  `RenderCache` as the objects' buffer in group 2 is. `ObjectData.id.y` is the first `float4` of the object's
  material.
  - It has one layout for every program; the fixed material's shader doesn't read it, and the layout check
    looks only at bindings a program uses (`gpu/layouts.cc:271-304`).
  - When it grows, its bind group is made again and its generation joins the bundle key, so no bundle binds a
    destroyed buffer. An empty world still has 16 bytes.
  - A material's values are compared before they are written, so an unchanged frame writes 0 bytes.
- **The shared shader interface moves into a module:** the bindings of groups 0 and 2, `VertexOut` and the
  vertex shader, in `shaders/mesh_interface.slang`, which `mesh.slang` and every generated program import. The
  vertex shader adds the object-space position.
- **Programs are found by their source text, in the renderer:** a map from the full text to a program id, so
  documents share programs and two texts can't collide. `RenderMaterial::program` takes that id.
- **Compiling:**
  - synchronous, in `render()`, the first time a program is drawn;
  - only the pipeline for the frame's sample count is made, the other when it is needed;
  - generated modules go to a Slang session of their own, with a unique module name each, which is replaced
    after 64 modules so its memory is returned. The renderer's own modules keep their session;
  - a failure is kept by its text, so a failed network isn't compiled again every frame.
- **Programs are released when unused for 8 renders of any document** (least recently used first), with their
  pipelines and modules. `PipelineSet` gets a release, and a released pipeline's index isn't reused while a
  bundle may hold it. Alternate renders of two documents, an undo to a structure seen recently and an object
  hidden for one frame don't recompile.
- **`FrameCounts`** gets the programs compiled and the time spent.

### 7. The extractor

- For a material with a network of kind `render.shader`: flatten (G4), compile to text and values (§5), and
  put both in the world's materials table. Each network once a frame.
- Until coredcc's G5 lands, the extractor flattens the view and generates the text every frame. G5's `current` and `structureHash`
  let it skip both when nothing changed.
- A block a pointer names is out of scope until images (C4b).

## Stages

| Stage | What | Waits on |
|---|---|---|
| N1 | The kit: the kind, the closure, `network` on the material with its `BagRefs`, the kind check, `registerGraphCommands`. Pin coredcc at G2 or later. | coredcc G1, G2 |
| N2 | The renderer: exposure, origin and luminance in `ViewData`; the world's materials table; the document's values buffer and its bundle generation; `mesh_interface.slang`; programs from Slang by text, with their own session, release and failure cache; `test_rules.cc`'s WGSL hook ported. | nothing |
| N3 | The node types, `render.material.newNetwork`, `render.shader.setActiveOutput`. | coredcc G3 (built, `018dd52`) |
| N4 | The compiler for Output and Principled, the extractor's use of it, the fallbacks. | coredcc G4, N2, N3 |
| N5 | The other node types' code, and Mix Shader's lobes. | N4 |
| N6 | The script test and the times. | N5 |
| N7 | `valueParam`, `structureHash` and `current`. | coredcc G5 |

## Tests

- **N1:** the kind registered by the kit, in a bare Runtime too; `network` set, cleared, undone, saved and
  loaded, and its reference reported; a file from before C4 loads; a graph of another kind refused at draw
  with a warning; the kit's source scan.
- **N2:**
  - the default scene's pixels unchanged with exposure on the GPU, against `reference.cc` as before;
  - a hand-written Slang program that reads the fixed material's values from the document's buffer draws the
    same pixels as program 0;
  - two documents rendered in turn share a program and keep their own values;
  - growing the values buffer between two frames with bundles; an unchanged frame writes 0 bytes;
  - a program unused for 8 renders is released; a failed text isn't compiled twice;
  - 70 structural edits in a row don't grow the process past one Slang session's worth.
- **N3:** each node type with its kind; a network refuses other kinds' nodes; `newNetwork` and its undo.
- **N4, equality with the fixed path:** a material and a Principled network with the same values draw the same
  pixels as the fixed material, with emission and at an exposure other than 1; then with out-of-range values
  (clamped the same); then with Principled's inputs through casts and a group.
- **N4, fallbacks:** each case in §5 draws the fixed fields and gives its warning; an unlinked Output is black.
- **N5, per node:** each node computes, through Emission Color with lights off, a value at interior pixels that
  a C++ port of its function gives, to 1e-3. Noise against a C++ port of the same noise; Position doesn't move
  with the camera.
- **N5, Mix Shader:** a factor of 0 gives A's pixels, a factor of 1 gives B's pixels, and a factor of 0.5 gives the
  mean of A's and B's pixels. A chain of 20 mixes that read one node twice compiles to one lobe.
- **N6:** a script under Node, through coredcc's TS graph API, builds a network, assigns it, renders a picture
  to `c:/dev/artifacts`, edits a value (no compile, counted) and a structure (one compile, timed). The time is
  reported, not a gate: S2's 84 ms on the GPU was one pipeline, and WARP took 87 ms.

## Claims this plan depends on

As written for the pressure test, before it ran. Claims 4 (partly), 7 and 9 broke, and the test found gaps
beyond them; "Pressure test" says how, and the sections above are the revised design.

1. Node types of a compiled kind can be registered from a portable kit's scope, as C3's commands are.
2. An `OptStrong` pointer member can be added to `render.Material`, whose other values are a bag, and a file
   without it reads as empty.
3. A pointer member whose target struct is `coredcc.GraphDef` can be set from scripts and through the datapath.
4. coredcc's G4 view gives, for every input of a node in the view, enough to generate code: the node and output
   it reads with the chain of types, or its value.
5. `shade()` is linear in its result, so a weighted sum of lobes is a mix of shader results.
6. One storage buffer in group 1 can serve every program, and adding it doesn't change program 0's pixels.
7. Slang compiles a generated module that imports `frame` and `lighting` from the embedded session, at about
   the time S2 measured.
8. A list param of structs with a fixed largest length is enough for a ramp, and its stops can be values.
9. Generating text each frame for each network material costs little next to a frame, until G5.
10. Draw lists keyed by program need no change when several materials share one program with different values.

## Open questions for the owner

1. **Node types in the portable kit (`render`), or in forgedcc's own?** Recommended: the kit, so a network
   opens in any host with the kit. forgedcc keeps the code.
2. **The first node set** (§2): enough for a procedural material without images. Images and UVs are C4b.
3. **Should Mix Shader blend the two shaders' results rather than their parameters?** (§4) Recommended: yes, because Blender does.
4. **Several output nodes:** the lowest id draws, with a warning. Blender uses the active one, which coredcc
   doesn't have.

## Decided by the owner

On 2026-12-13:
- **The node types are in the portable kit `render`;** forgedcc keeps the code (question 1).
- **Mix Shader mixes the shaders' results** (question 3).
- **Exposure moves to the GPU for every material,** the fixed one too (question 5).
- **Several outputs: the one selected last draws,** as in Blender, without reordering the nodes (question 4).
  coredcc graphs have no selection or active node, so it is the output's `active` param, set by
  `render.shader.setActiveOutput` (§5). If coredcc gives graphs an active node for milestone 4's editor, C4
  moves to it.
- Question 2, the node set, had no objection.
5. **Exposure moves to the GPU for the fixed material too** (§6). Recommended: one place for it, so a network
   and the fixed material agree. The fixed path's pixels may change in the last bit.

## Pressure test

Run on 2026-12-13 by a fresh agent with the plan and the code, and without the author's reasoning. It read
the code and ran nothing. Its verdict: sound with changes. Its main findings were checked in the code before
this revision (exposure in `extract.cc:46-65`, camera-relative positions in `view.h:6-7`, Slang's
`loadModuleFromSourceString` at `shader_compiler.cc:464`, the renderer's `materialGroup_` and the bundle key).

**Survived**
- Claim 1: kinds, node types and payload types record their kit (`graph/kind.cc:49-51`,
  `node_type.cc:275,293`, `socket_type.cc:159-169`).
- Claim 2: `BagRefs` holds pointer entries; a missing entry reads as its default (`lib/bag_refs.h:30-55`).
- Claim 3: a pointer's cell gives undoable writes, as the slot's does.
- Claim 5: `shade()` sums terms per surface. The 65000 clamp goes after the sum.
- Claim 6: the layout check looks only at bindings a program uses; 2 of 8 fragment storage buffers.
- Claim 8: list params have `minCount` and `maxCount` (`props/def.h:82-86`).
- Claim 10: values per object go through `ObjectData`; lists need no change.

**Broke, and what changed**
- **N1 can't hold the node types before G3:** a `color` socket is unknown until then. The node types moved to
  N3, after G3; N1 keeps what G1 and G2 allow.
- **Code and value params need G5** (`valueParam`, `values`). The compiler keeps its own table until then (§2).
- **Exposure and ranges are applied on the CPU,** which a linked input can't get. Both move to the GPU (§5, §6).
- The shader also needs the luminance weights, which the plan had not provided. The weights now go in `ViewData` (§6).
- **Programs dropped after one unused render would thrash** between documents, and one values buffer in the
  renderer would mix documents' offsets. The buffer is the document's, and programs are released after 8
  unused renders (§6).
- **Memory grew without bound:** Slang can't unload a module, and `PipelineSet` can't release a pipeline. A
  session of its own, replaced after 64 modules, unique module names, and a release (§6).
- **Claim 7 gave the compile time for one pipeline,** but C2 makes two pipelines for a program. So only the pipeline for the
  frame's sample count is made, and the time is reported, not a gate.
- **A 32-bit hash as the program id could collide.** The full text maps to the id (§6).
- §7 of the plan said that the extractor would compile the shader. That was wrong, because the extractor has no GPU. The extractor makes text and values, and the renderer compiles them.

**Found unwritten, now in the design**
- Position is camera-relative on the GPU (the origin goes in `ViewData`); Object Position is tile-local.
- A grown values buffer must not leave bundles bound to the old one (its generation in the bundle key).
- Mix Shader chains enumerated lobes exponentially; weights are now added per Principled node.
- A failed compile is cached by its text.
- An unlinked closure is black.
- More than 32 stops or a Detail above 15 from a file is cut, with a warning.
- A network shared by several materials is compiled once a frame.
- `mesh.slang` declares the interface inline; it moves into a module the generated programs import.
- The world needs a materials table; `RenderMaterial` is copied into every object.
- The kit must register coredcc's graph commands itself.
- `test_rules.cc:279-289` uses the WGSL hook and is ported.
- The sun's shadow taps are hoisted out of the lobes.

**Not checked by anything yet**
- Slang's memory for 64 modules in a session, and the time to replace a session.
- Whether coredcc `12446c6` builds in forgedcc: it is past UberTopo's tag, which configure allows.

## Results

### N1 (2026-12-13, on master)

**Built**
- The kit registers coredcc's graph commands (idempotent), the kind `render.shader` and `render.Closure` (an empty
  struct, `addPayloadType`), in `kits/renderkit/src/network.cc`.
- `render.Material::refs`, a `BagRefs` with one cell, `network`. The material's bag gets a last def, `network`, never
  set in the bag: `BlockWriter::bag` and `BlockReader::bag` take the pointer from the cell. `forEachRef` reports it.
- The datapath member `network` (Optional, target `coredcc.GraphDef`), with `get`, `set` and `cell`.
- `renderkit::materialNetwork(lib, material, &state)`: None, Network, or WrongKind for a graph of another kind or a
  block that isn't a graph.
- Test `renderkit_network`: the kind and closure registered; the pointer set, undone and redone; a driver graph is
  WrongKind; the link saved and loaded. `renderkit_save` (a material without `network`) still passes.

**Where it differs from the plan**
- The plan's `BagRefs` is kept beside the values, not beside a bag: the material's values stay plain fields, and only
  the cell lives in `BagRefs`. The bag is built for each save, as before.
- Nothing refuses a graph of another kind when it is set; `materialNetwork` reports it, as §3 says.

**Checked:** S3 native-clang-debug 480 of 480; MSVC RelWithDebInfo without warnings; CI run 49173984073 green.

### N2, step 1 (2026-12-13, on master, 6b2c10a)

**Built**
- `RenderWorld::shading` (`RenderShading`): the exposure and coredcc's luminance weights. The extractor sets both; a
  material's emission stays in nits.
- `GpuView`/`ViewData` gain `origin` (the camera's origin) and `shading` (x: exposure; yzw: the weights over their
  sum), 992 bytes. `mesh.slang` multiplies emission by `view.shading.x`. Lights stay pre-exposed on the CPU.

**Checked:** S3 480 of 480; MSVC without warnings; CI run 49175768511 green.

### N2, step 2 (2026-12-13, on master)

**Built**
- `RenderWorld::shaders` (`RenderShader`: Slang source and whole `float4`s of values); `RenderMaterial::shader`
  is a row, -1 for the fixed material. `RenderMaterial::program` and `addProgramForTest` (WGSL) are gone.
- `shaders/mesh_interface.slang`: the bindings of groups 0 to 2, `VertexOut` (with the object-space position,
  `local`), `transformVertex` and `shadeSurface` (the fixed material's shading and its 65000 clamp). It
  re-exports `frame` and `lighting`, so a program needs only `import mesh_interface;`.
- The values buffer is the `RenderCache`'s, group 1 (`materialValues`), from one `float4`, doubling; only the
  `float4`s that changed are written. `ObjectData.id.y` is where the object's material starts.
- `render/programs.cc`: programs by text (hash, then the whole text), compiled in `render()` in Slang's
  `SessionKind::Generated` session (replaced after 64 modules), a pipeline only for the frame's sample count,
  a failure kept by its text, released after 8 renders unused (`PipelineSet::release`, whose indices are never
  reused). `FrameCounts::programsCompiled` and `compileMilliseconds`; `Renderer::programStats()` for tests.
- Tests `render_programs_*` (WARP and hardware): `equal` (a hand-written program reading the fixed values from the
  buffer draws the fixed material's bytes, exposure 1.7 and emission included; one value changed in the buffer
  changes the image), `share` (two documents, one compile, their own values), `values` (an unchanged frame writes
  0 bytes, an edit 16 and encodes nothing, growth re-encodes), `release` (kept for 7 renders unused, released
  at the 8th, compiled again after), `sessions` (70 edits: 2 sessions, 8 programs live; about 3 s on WARP).
  `rules_program` and `rules_membership` use a text that isn't Slang in place of the WGSL hook.

**Checked:** S3 490 of 490; MSVC without warnings; CI run 49185329928 green.

**Where it differs from the plan**
- The values buffer's generation is in the lists' signature, as the object buffer's is, not the bundle key:
  the effect is the same.
- The 70-edit test counts sessions rather than measuring the process's memory.

### N3 (2026-12-13, on master)

**Built**
- coredcc pinned at `75edc97` (G5), so the node types say which params are values: `valueParam` for Output's
  `isActive`, the ramp's `stops`, Value's `value` and RGB's `color`; `param` for the enums and Mix Color's `clamp`.
- `kits/renderkit/src/nodes.cc`: the eleven node types of §2, kind `render.shader`, no kernel. Socket names are
  camelCase (`baseColor`, `emissionStrength`, `bsdf`, `surface`, `objectPosition`); the names are in
  `renderkit.h` (`kShaderOutputNode` and the rest, `kClosureType`, `kMaxRampStops`).
  - Math: Add, Subtract, Multiply, Divide, Power, Minimum, Maximum, Absolute, Floor, Fraction, Sine, Cosine.
  - Vector Math: Add, Subtract, Multiply, Divide, Scale, Dot, Cross, Normalize, Length, Distance.
  - Mix Color: Mix, Add, Multiply, Subtract, Screen, Overlay, Darken, Lighten. Color Ramp: Linear, Constant, Ease;
    stops from 1 to 32 (`countRange`), black at 0 and white at 1 by default.
  - Noise's Vector, unlinked, is to mean the Object Position (the compiler's job, N5).
- `render.material.newNetwork(material)`, output `network`: `core.graph.new` of kind `render.shader` named
  "<material> Network", then one `runGraphEdit` (Principled with the material's values, linked to an active
  Output), then `setValueUndo` on `materials["<name>"].network`. All sub-commands: one undo takes all back.
- `render.shader.setActiveOutput(graph, node)`: one graph edit that sets `isActive` on that output and clears it
  on the others; refused for a node that isn't an Output.
- Tests `renderkit_nodes` (every type registered with its kind and no kernel; an evaluated graph refuses a
  Principled node) and `renderkit_newNetwork` (the network's two nodes, link, literals and name; undo and redo;
  a second output made active and undone; Principled refused as an output).

**Where it differs from the plan**
- The Output's param is `isActive`, not `active`: coredcc reserves `active` in datapaths.
- coredcc was pinned at G5 in N3, not N7, so there is no table of value params in the compiler.

**Checked:** S3 497 of 497; MSVC without warnings; CI run 49187605534 green.

### N4 (2026-12-13, on master)

**Built**
- `source/forgedcc/render/network/compile.{h,cc}`, `compileNetwork(def)`: the active output's flattened view as a
  Slang module that imports `nodes` and defines `mainFragment`, and the values it reads. Compiler version 1 is
  in the text's first line.
  - Values are laid out in the order of `FlatGraph::values()`, packed so a float3 never crosses a float4; Value
    inputs are read as their own type, RootInterface inputs as `chain[0]` and converted along the chain in code.
  - Casts follow coredcc's table: a color to a number through `castLuminance` (the weights from `ViewData`), a
    vector to a number by the mean, a number to a vector by splatting, to int by `trunc`, to bool by `!= 0`.
  - Output and Principled only; any other node in the view is a fallback until N5. One lobe draws through
    `shadeSurface`; an unlinked Surface is black.
- `render/shaders/nodes.slang`: the casts and `principled(position, normal, …)`, which clamps as the extractor
  clamps the fixed material and applies the exposure there.
- The extractor (`extract.cc`): a material with a network gets a row of `world.shaders`, one per network a frame
  however many materials share it; its fixed fields stay for the other passes and a failed program. Every
  fallback and note is a warning that names the material: no output, a node it can't draw, an error in the
  view, a graph of another kind; several active outputs or none.
- Tests `network_compile` (no GPU: the text and values, a shared network compiled once, each fallback) and, on
  WARP and hardware, `network_equal` (emission at an exposure: difference 0), `network_clamped` (0),
  `network_casts` (a color into Metallic and a number into Base Color through the root's interface: 0),
  `network_group` (Principled inside a group, its Roughness set on the group node: 0) and `network_black`.

**Where it differs from the plan**
- With several or no active outputs, the first added draws, not the lowest id (§5): ids are random.
- `principled` takes the position and normal, not `VertexOut`: Slang's WGSL for a function parameter of that
  struct carries its `nointerpolation` field's `@interpolate` without a `@location`, which Dawn refuses
  (docs/debugging.md).
- More than 8 lobes is checked, but can't happen before N5's Mix Shader.

**Checked:** S3 native-clang-debug passed, with the 11 new tests; MSVC RelWithDebInfo without warnings, and
`network_compile` and `network_casts` pass in that build. CI 49197151191 green.

### N5 (2026-12-13, on master)

**Built**
- `render/shaders/nodes.slang`: every node's code. A code param (an operation, a blend, Clamp, an
  interpolation) is a constant in the call, so Slang folds the switch.
  - Math and Vector Math as listed in N3; a division by 0 gives 0; a negative base gives a real power only for
    a whole exponent. Vector Math's Vector is 0 for the operations that give a Value, and the reverse.
  - Mix Color: Blender's blends, with Factor clamped to 0 to 1.
  - Color Ramp: its stops in the values, sorted by position on the CPU: a count, 32 float4s of (position, rgb),
    and the alphas four to a float4 (41 float4s, so changing a stop never recompiles). The first stop's color
    before it, the last's after it.
  - Geometry: Position is `i.position + view.origin`, the world's; Object Position is the vertex shader's local
    position.
  - Noise Texture: Perlin's gradient noise hashed by pcg3d, summed over octaves; Detail's fraction blends one
    more octave in. Factor is from 0 to 1; Color is three noises apart. Unlinked, Vector is the Object Position.
- Mix Shader (§4): each closure is a list of lobes (a Principled node, a weight). Mix Shader writes
  `w = wA · (1 − f) + wB · f` per Principled node, as a local, so a chain of mixes grows linearly.
  `lighting.slang`'s `shade` is split into `sunVisibility` and `shadeLit`, and `mesh_interface.slang` gains
  `sunAt`, `radianceOf` and `finishRadiance`, so the sun's shadow taps run once for every lobe and the clamp
  comes after the sum. One lobe of weight 1 still goes through `shadeSurface`.
- The compiler is split by job: `compile.cc` (the output, the view's checks), `layout.cc` (the values),
  `emit.cc` (the code), `common.cc` (casts and messages). Compiler version 2.
- Notes: a ramp of more than 32 stops (drawn with the first 32 by position), a Detail above 15 (drawn as 15).
- Tests, each on WARP and hardware, through `forgedcc_network_tests nodes_*` (`tests/render/test_nodes.cc`
  against `tests/render/node_reference.cc`, the same code in C++): geometry (Position from two camera
  positions, Normal), math (12 operations), vector (10), mixcolor (8 blends and Clamp), ramp (3
  interpolations and alpha, stops given out of order), noise (Color and Factor; Vector unlinked equals Object
  Position linked, exactly), values (Value and RGB), mix (factor 0, 1 and 0.5 against the expected emission;
  lit, factor 0 equals A alone exactly). `network_compile` adds a chain of 20 mixes of two nodes (2 lobes) and
  nine Principled nodes (refused, drawn with the material's own values).
- Largest difference, beyond the readback's rounding: 5.6e-4 (Mix Color), the same on WARP and the RTX 5050.

**Where it differs from the plan**
- The 1e-3 is beyond the readback's rounding, not absolute: the main pass's target and the tone-mapped image
  are half floats, each rounding to 2^-11 of the value, so a value near 1 can't be read back to 1e-3. The tests
  allow 2^-10 of the expected value on top. They read the image through Reinhard at a post exposure of 0.25,
  undone in the test.
- A Constant ramp is compared away from its steps (1e-3 either side): there the GPU's factor and the CPU's may
  fall on either side.
- Object Position isn't compared with a value: it is tile-local for a complex (§2). The noise test checks that
  unlinked Vector is the same as Object Position linked.

**Checked:** S3 native-clang-debug passed with the 16 new tests (the fixed material's tests too, after the split of
`shade`); MSVC RelWithDebInfo without warnings, and `compile`, `nodes_noise` and `nodes_mix` pass in that build.

### N6 (2026-12-14, on master)

**Built**
- `tests/node/network.test.ts`, a second suite of `forgedcc_smoke`: a script makes two boxes, a material, a sun, a
  sky and a camera with the kit's commands, gives the material a network (`render.material.newNetwork`), and adds
  Noise into a Color Ramp into Base Color with coredcc's TS graph API (`addGraphNode`, `addGraphLink`, and
  `set` on `nodes[#id].inputs` and `.params.stops[i].color`).
  - The first render compiles one program; the same frame again compiles none and draws the same pixels.
  - A value edit (Noise's Scale, a stop's color) compiles nothing and changes the picture.
  - A structural edit (a link to Roughness) compiles one program; removing the link compiles nothing, as the
    earlier program is still kept, and draws the picture from before the link.
- `RenderResult` gains `programsCompiled` and `compileMs`, the renderer's counts made visible to scripts.
- The suites share `tests/node/support.ts`: the addon, a session, and `forgedcc::render`'s types.
- The picture: `c:/dev/artifacts/network_forgedcc_forgedcc-1_2026-12-14.png`.

**Times** (reported, not a gate; MSVC RelWithDebInfo, three runs each, 256×192)

| | WARP | RTX 5050 |
|---|---|---|
| Value edit, whole render | 8 to 23 ms | 6 to 7 ms |
| Structural edit, whole render | 338 to 409 ms | 200 to 229 ms |
| of which Slang | 73 to 91 ms | 60 to 75 ms |

- The rest of a structural edit is making the pipeline (Dawn's WGSL to HLSL, then D3D12's compile), within the
  renderer's time. S2's 84 ms was Slang for one module; this program imports `nodes`, `lighting` and `frame`.
- The first render of a process is 1.2 to 1.9 s: the renderer's start, its own pipelines and the program.

**Checked:** `forgedcc_smoke` passes in Debug and MSVC RelWithDebInfo, on WARP and the RTX 5050; MSVC without
warnings.

### N7 (2026-12-14, on master)

**Built**
- `network::updateNetwork(def, KeptNetwork *)` (`render/network/compile.{h,cc}`): a network's last view, its
  `structureHash` and its result, kept between frames. `compileNetwork` is a fresh `KeptNetwork` updated once.
  - **Kept:** `FlatGraph::current(def)` holds: nothing is flattened or made; the text, values and notes are
    last frame's.
  - **Refilled:** flattened again to the same hash: `layOut` alone makes the values and their notes; the text is
    kept.
  - **Compiled:** The compiler compiles the whole network again when its hash changes. It also does so on the first frame, and when it refused the network before.
- A note that depends on a value is made in `layOut`, so a refill makes it again: Noise's Detail moved there from
  `emit.cc`, which makes no notes now.
- The extractor keeps a `KeptEntry` per network handle and drops those an extract didn't draw. `ExtractCounts`
  and `RenderResult` count `networksKept`, `networksRefilled` and `networksCompiled`.
- Tests: `network_kept` (no GPU): unchanged and a node moved are kept; a Base Color, a Value node's value and a
  Detail are refilled with the same text; a link compiles new text; a network without an output is refused and
  drawn once it has one again. `forgedcc_smoke`'s network suite checks the counts: an unchanged frame keeps, a
  value edit refills, a link compiles.

**Where it differs from the plan**
- Moving a node doesn't change the network's content version, so `current()` holds and the network is kept, not
  refilled.
- coredcc clamps a literal to its input's range when it is set, so Detail can't be set above 15 and its note is
  unreachable from a Value input. It stays, made in `layOut`.
- A refused network is compiled again each frame: with no output there is no view to ask `current()`. It costs
  a walk of the nodes.

**Checked:** S3 native-clang-debug passed (525 of 525); MSVC RelWithDebInfo without warnings, and
`network_compile`, `network_kept` and `forgedcc_smoke` pass in that build on WARP and the RTX 5050. There the
whole extract of the two-box scene takes 0.04 to 0.14 ms with its network kept, and 0.08 to 0.09 ms with it
refilled.
CI 49371611844: debug and MSVC green; native-clang-release failed only on coredcc's flaky `testapp_napi`
(see For forge-planner, fixed upstream in litestl `20b5e1d`, not yet in forgedcc's pins).

## For forge-planner (coredcc)

- **testapp's `reset()` sometimes finds a foreign handle left over** (2026-12-14). In forgedcc's CI at coredcc
  `75edc97`, `testapp_napi` failed in TA1's `beforeEach` before "reset() gives a fresh document":
  `{foreignCountBetween: 1}` where 0 was expected. The test that ran just before it was "A1: a command that runs itself fails at the
  nesting cap".
  - It failed in all four runs of commit 95dc484 (run 49199565065, attempts 1 and 2, with and without coredcc's
    own litestl). It passed on the commits before (49197151191) and after (49335111440), with the same pin.
  - forgedcc's changes don't reach the test app (`coredcc_testapp.node` is coredcc's own), so it looks
    intermittent, perhaps on when a handle from the nesting-cap test is freed.
  - The logs are in the run's artifact `logs-native-clang-release` (`native-clang-release.xml`, line 1313).

- **`test_scene_growth` failed on a timing check** (2026-12-15). In forgedcc's CI at coredcc `6d29ef0`
  (run 49487848038, native-clang-release; debug and MSVC passed), the case "a budget that drops as many deletions"
  took 0.5897 ms at 400 and 39.93 ms at 6400, about 68 times for 16 times the objects.
  - The case came with relations S5 (`95f836b`), in forgedcc's pin since `4bf9b13`, whose run passed. On a shared
    runner a growth bound on times this short may be too tight. The log is the run's artifact
    `logs-native-clang-release` (`native-clang-release.xml`, line 107).
  - forge-planner (2026-12-15): routed to coredcc-2, who wrote the case. The bound is 64 × the 400 time + 2 ms
    (39.74 ms), missed by 0.2 ms; both times are already the best of 8, so it can fail again on a slow runner and
    a passing rerun doesn't show it fixed.

## For ubertopo

- **Please move UberTopo to coredcc `4bf9b13` and litestl `20b5e1d` (or later)** (2026-12-14).
  - litestl `20b5e1d` (litestl PR #51) fixes a foreignHandle leak when a call runs out of stack. According to forge-planner's
    diagnosis, that leak causes the intermittent `testapp_napi` failure above.
  - coredcc `4bf9b13` pins that litestl. UberTopo `ed7bdea` still has litestl `319ba7d` and
    `UBERTOPO_COREDCC_TAG` `8f2ee35`.
  - forgedcc builds against UberTopo's litestl, so it gets the fix only once UberTopo moves. forgedcc then moves
    its UberTopo and coredcc pins together.
  - **Done:** UberTopo `015b0b0` (ubertopo-1); forgedcc pinned it with coredcc `4bf9b13` on 2026-12-14.
