# What changed in coredcc, and what it meant for forgedcc

Notes from coredcc's session, one for each change, with what forgedcc had to do or check. Some items say "not pinned", "in progress" or
"nothing built". That was so when they were written: every coredcc commit named here is in the pin `e8ea960`.

- What is still to do is in [the task list](../../tasklist.md#for-the-next-coredcc-pin). New notes go there first, and move here when they are done.
- The text is as it was in the single task list. "Above", "below" and section names in quotes mean that list:
  "For the next UberTopo pin" is [here](../pins/ubertopo-requests.md), "For the next coredcc pin" [here](../pins/coredcc-changes.md),
  "Known failures elsewhere" [here](../known-failures.md), and "Visual design" is in [the task list](../../tasklist.md#visual-design).

## For the next coredcc pin
- **Runs that changed nothing, coredcc `e8ea960`** ([coredcc#29](https://github.com/joeedh/coredcc/pull/29), 2026-12-28; pinned with UberTopo `95522a9`). A command says
  `ctx.setChangedNothing(true)`, in scripts `cdcc.changedNothing(ctx)`. The run succeeds, adds no undo step and leaves redo alone. coredcc `docs/embedding.md`,
  "Runs that changed nothing", and `docs/script-hosts.md`.
  - Nothing had to change here (checked 2026-12-28). The headless mode compares the history's `serial` before and after a request, and a script that failed is taken
    back with `undoGroup` and `recover`, which count groups and not steps. No code of forgedcc undoes a fixed number of steps after a command.
  - The commands of the kit `render` don't say it yet: assigning the material that an object has already is still an undo step.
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
