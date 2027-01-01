# Script geometry: what the API surfaces allow, and where they stop (2026-12-22)

The goal: a TypeScript script, running in forgedcc's host (`forgedcc.node`, through coredcc's TS layer), makes, reads
and edits UberTopo complexes with undo, saving and rendering. This report says what a script can do today and what is
missing or broken. It diagnoses; it does not plan.

- **Read at:** forgedcc master `119042f`; coredcc `01aa33a`; UberTopo branch `forgedcc/script-geometry` `bde3e51`
  (master `8780c56` plus the coredcc pin); litestl `818e036`.
- **How:** code and docs only. Nothing was built or run. A claim about runtime behaviour is marked "inferred" and gives
  the code path.
- **Paths** name their repository: `forgedcc:`, `coredcc:` (`extern/coredcc`), `UberTopo:` (`extern/UberTopo`),
  `litestl:` (`extern/UberTopo/source/litestl`). `dcc/` is `UberTopo: source/ubertopo/dcc/`, `bind/` is
  `coredcc: source/coredcc/bind/`.
- Each finding carries one of these status marks: **works**, **broken** (exists but fails), **missing**, **in flight** (forgedcc PR #64 or another
  branch) or **unverified**.
- **Two sweeps were done by subagents,** also by reading only: litestl's binding system (used in §2.5 and §4) and
  coredcc's script lifecycle (used in §2.2, §5 and §6). When this session did not itself read the lines behind a subagent's finding, it says "the litestl sweep" or "the coredcc sweep".

## 1. Summary

The gaps that matter most, most important first.

1. **A script can't make a complex with undo.** The only makers are forgedcc's spike facades (`addBox`, `addBoxAt`,
   `addSolid`). They create the block outside the history, flag it `Root` (the owner chose `FakeUser`), and fail inside
   a script command. UberTopo has no primitive operators or commands at all.
2. **A script can't change topology.** The datapath exposes two writable members, `Face.weight` and `Vertex.co`. The
   editor has about 30 primitives; apart from those two, none can be reached.
3. **There is no script-facing transaction.** The nearest thing is `ubertopo.complex.drag`: an interactive command over
   datapath members only, which applies every kept write again on each call. `EditCommand` has no mode for a
   transaction that a script fills step by step, and nothing gives a script ids for new elements.
4. **Each primitive is validated alone.** A block's editor runs in `ValidateMode::Local`, so the four corners of a
   quad can't be moved one write at a time: the first move leaves the face non-planar and is refused. No command
   validates once at commit.
5. **No bulk reads or writes.** A path reads one element. An integer index costs O(n). The datapath has no element
   keys as values, no face loops, no edges, no frame origin, no version, no columns, no UVs. coredcc has no
   `readGeometry`, and litestl can't return a typed array from C++.
6. **A pick can't be turned into an element's path.** A pick gives a row; the datapath is keyed by persistent id.
   Only `RenderResult.faceAt` maps a face, and only from a rendered pixel.
7. **`cdcc.set` on a complex is refused inside a script command without `redo`,** though the docs say `cdcc.set` is
   always allowed there. A `snapshotUndo` command can't cover a complex either (the block type has no `assign`).
8. **forgedcc's own facades are ungated.** No forgedcc code calls `script::hostGate` or coredcc's
   `geometryVersion(rt, g)`. PR #64 (in flight) adds guards of its own and names the gap it leaves.
9. **A document holding a script object type can't be saved or duplicated** (confirmed). Scripts can't register data
   block types or attachment types at all, so complexes are the only saved geometry a script could own. forgedcc's
   strict kits also seem to leave a refused object type half registered, so a retry inside a kit fails (unverified).
10. **forgedcc ships no TypeScript.** All TS is in `tests/node`. Commands are called as untyped invocation strings, the
    render types are declared by hand in a test file, and forgedcc's facades take a `Host` where coredcc's take a
    `Context`.
11. **Two written rules contradict this work** and need the owner: the strategy says "UberTopo gets no bindings of its
    own", and forgedcc's `CLAUDE.md` forbids changing UberTopo or coredcc through the submodule checkouts.
12. The submodule checkouts are at newer commits (coredcc `01aa33a`, UberTopo `bde3e51`) than forgedcc records:
    its gitlinks and `docs/tasklist.md` still say `868c6cf` and `8780c56`. Nothing has been built at the new
    pins.

## 2. What a script can reach today

### 2.1 The matrix

For UberTopo geometry (a complex). "Path" means coredcc's datapath (`cdcc.get`, `cdcc.set`).

| Surface | Create | Read | Edit | Undo | Save |
|---|---|---|---|---|---|
| coredcc TS, generic (`get`, `set`, `invoke`, `run`, `undo`, `saveLibrary`) | **missing**: no command makes a complex | **works**, one element per path | **works** for `weight` and `co` only | **works** | **works**: `ubertopo.Complex` is `Payload` |
| `forgedcc.node` facades (`addBox`, `addBoxAt`, `addSolid`) | **broken**: makes the block, but outside the history | none | none | **broken**: undo removes the object and leaves the block | n/a |
| `forgedcc.node` render (`render`, `renderSheet`, `compareRenders`) | n/a | pixels, ids, `faceAt` (a face's path) | n/a | n/a | n/a |
| Kit `ubertopo`, commands | only `newObject` (an object for an existing complex) | `listLayouts` | `setOccupancy`, `setOccupancyAt`, `unwrap`, `deleteLayout`, `renameLayout`, `drag` | **works** (journal transactions owned by the command) | n/a |
| Kit `ubertopo`, datapath | none | `faces`, `verts`, `weight`, `co`, `occupancyFront`, `occupancyBack` | `weight`, `co` | **works** (`ubertopo.complex.set`) | n/a |
| Kit `ubertopo`, capabilities (Spatial, Invalidation, RenderGeometry) | n/a | `pick` reaches Spatial; RenderGeometry is read from C++ only | n/a | n/a | n/a |
| litestl bindings exported for UberTopo | **missing** | **missing** | **missing** | n/a | n/a |
| Script object type with `renderGeometry` (not a complex) | the script's own arrays | the script's own | the script's own | the host's own | **broken**: the save is refused |

### 2.2 coredcc's TS layer

- **What it is:** `bind/ts/index.ts` and its modules. `get`, `set`, `write`, `invoke`, `run`, `undo`, `redo`,
  `beginGesture`, `beginInteractive`, `writeInteractive`, `commitInteractive`, `cancelInteractive`, `defineCommand`,
  `defineObjectType`, `defineTransformType`, `defineKit`, `pick`, `saveLibrary`, `loadLibrary`, `PathReader`
  (`coredcc: source/coredcc/bind/ts/index.ts:154-264`, `run.ts:138-165`, `library.ts:87-118`, `scene.ts:556`).
- coredcc's script library knows nothing of UberTopo, because `bind/` may not depend on UberTopo. A complex is reached only as a block with a datapath
  and commands.
- **What a script can register** (the bound `register*` and `new*Def` facades, `bind/manager.cc:194-629`,
  `bind/tool_facades.cc:584-605`, `bind/kit_facades.cc:208`): commands, graph node types, transform types, object
  types, tools, stroke brushes and kits. **Missing:** data block types, attachment types and structs. Only
  `bind/foreign_object.cc` makes a `BlockTypeInfo`. So "a script's block" today always means an object of a script
  object type.
- **Undo groups are native only** (`coredcc: docs/script-hosts.md:493`). A script makes one undo step out of several
  edits only with a gesture (same member) or a script command with sub-commands.
- **The element interfaces aren't reachable from TS** (the coredcc sweep): `ElementAccess`
  (`coredcc: source/coredcc/scene/capabilities.h:226-230`), `TransformableElements` and `Symmetry`
  (`source/coredcc/tool/elements.h:66-94`). A search of `bind/ts` for `setPositions`, `TransformableElements`,
  `ElementAccess`, `elementsInRegion` and `closestElements` finds nothing. UberTopo implements none of the three for
  complexes either (`dcc/complex_api.h:337-347` registers Spatial, Invalidation and RenderGeometry only).
- **Which gate each facade calls** (the coredcc sweep, all in `bind/facades.cc`):
  - `set`, `invoke`, `run`, `pick`, `evaluateScene`, `willChange`: only outside slots or from a command's `exec`;
  - `write`, `notifyChanged`: also from `undo`, `redo` and `writeInteractive`;
  - `undo`, `redo`, `saveLibrary`, `loadLibrary`, `newForeignObject`, the interactive calls: never from a slot;
  - `get` and the other reads: refused only inside an object model, transform model or graph kernel;
  - `registerForeignCommand`, `registerForeignTransformType`, `registerForeignNodeType`: no gate at all.

### 2.3 What `forgedcc.node` adds

- **Bound functions** (`forgedcc: source/forgedcc/host/host.cc:251-258`): `newDocument`, `newEmptyDocument`,
  `useFirstScene`, `context`, `addBox`, `addBoxAt`, `addSolid`. With `FORGEDCC_GPU`: `render`, `renderSheet`,
  `compareRenders` and their types (`host/render/document.cc:592-605`).
- **`forgedcc::Host` is bound as an empty struct** (`host.cc:202-210`): no methods, no members.
- **The document root** adds `complexes`, the complex blocks by name (`host.cc:62-94`, `:112`). It is a read-only
  collection: nothing adds or removes through it.
- **The makers are spike code** (`forgedcc: source/forgedcc/host/box.cc:1-2`, "Spike and test code"):
  - **broken, undo:** the block is made with `create_complex_block`, a bare `Library::create` (`box.cc:49`;
    `UberTopo: dcc/complex_block.h:555-565`). Only the object goes through a command (`box.cc:56-64`). `host.h:67`
    says "as one undoable step". Undo removes the object and leaves the complex in `complexes`. Inferred from code;
    no test undoes `addBox` (searched `tests/` for `addBox` with `undo`: `tests/host/test_host.cc` has one case,
    `testKits`).
  - **broken, inside a script command:** `box.cc:64` calls `executor()->run`, which is refused while a command runs
    ("only exec may call runSub", `coredcc: source/coredcc/command/executor/executor.cc:148-153`). The block was
    already created, and a script command that makes a block directly is refused anyway (`executor.cc:342-351`).
    Inferred from code.
  - The block gets the `Root` flag instead of `FakeUser` (`box.cc:53`). The owner chose `FakeUser`. A duplicate keeps `FakeUser` and drops
    `Root` (`coredcc: source/coredcc/lib/duplicate.cc:161`).
  - **Ids come from the block's name** (`box.cc:75`, `:105`), so two solids of one name and shape share ids.
  - **A failed build says only** "the box's complex didn't build" (`box.cc:38`): the Builder's report is dropped.
  - None of them calls `script::hostGate`, so nothing gates them (§3.5).
- **Render to script:** `RenderResult.faceAt(x, y)` gives a face's path as text, looked up through UberTopo's
  `render_face_ref` (`forgedcc: source/forgedcc/host/render/document.cc:259`, `result.cc:28`;
  `UberTopo: dcc/complex_render.h:208-226`). It needs a GPU render with `faces` on.

### 2.4 The kit `ubertopo` as a script sees it

All registered by `register_complex` (`UberTopo: dcc/complex_api.h:352-463`).

| Command | Inputs | What it does | Evidence |
|---|---|---|---|
| `ubertopo.complex.set` (Private) | made from an instance by the undo handler | one datapath write as one journal transaction; folds per gesture and member | `complex_api.h:193-305`, `:450-452` |
| `ubertopo.complex.drag` (Interactive) | `block` | a drag over datapath members as one transaction | `complex_drag.h:30-138` |
| `ubertopo.complex.newObject` | `data`, `type`, `name`, `parent`, `select` | `core.object.new` as a sub-command, at the frame origin | `complex_object.h:57-127` |
| `ubertopo.complex.setOccupancy` | `face`, `side`, `value` | marks a region solid, empty or unknown | `complex_occupancy.h:109-227` |
| `ubertopo.complex.setOccupancyAt` | `object`, `point`, `value` | the same, by a world point | `complex_occupancy_at.h:259-276` |
| `ubertopo.complex.unwrap` | `block`, `layout`, and packing options | a named UV layout, one undo step | `complex_unwrap.h:186-251` |
| `ubertopo.complex.listLayouts` (NoUndo) | `block` | layout names and the active one | `complex_layouts.h:258-280` |
| `ubertopo.complex.deleteLayout`, `renameLayout` | `block`, `layout`, `name` | one undo step each | `complex_layouts.h:282-299` |

- **Datapath** (`complex_api.h:358-449`):
  - `ubertopo.Complex` (parent `coredcc.ObjectData`): collections `faces` and `verts`.
  - `ubertopo.Face`: `weight` (float, writable), `occupancyFront` and `occupancyBack` (read-only).
  - `ubertopo.Vertex`: `co` (vec3, writable).
  - Keys are 32 lowercase hex digits of the persistent id. An integer index is the n-th live element, found by a scan
    from the start (`nth_live`, `:112-128`), so reading n elements by index costs O(n²).
  - **Missing:** edges, loops and coedges, regions; an element's key as a value; a face's vertices; the frame origin;
    the complex's version or content hash; attribute columns other than `weight`; UV values; curves and surfaces;
    validity.
  - **`weight` must exist already.** Without the column a read gives 0 and a write is NotFound
    (`complex_api.h:364-366`, `:379-382`). forgedcc's makers add it (`box.cc:46`). No command adds a custom column.
  - **A raw `cdcc.write` is refused:** "a complex is written only through an EditCommand: use setValueUndo"
    (`complex_api.h:88-96`).
- **Capabilities** (`complex_api.h:337-347`): Spatial, Invalidation and RenderGeometry.
  - Spatial names elements by row (`dcc/complex_spatial.h:11-12`); RenderGeometry's `face` attribute is the row
    (`complex_render.h:15`).
  - RenderGeometry has `version` and `fill` and no `changes` (`complex_render.h:18`, `:195-200`).
- **Attachments:** the kit registers none. The active UV set is coredcc's (`activeAttributes.uvSet` on the data
  block; `coredcc: docs/render-geometry.md:336-339`).
- Only the `double` complex is covered: `ubertopo.Complex` is its block type (`complex_api.h:22`).
- **Tests of these from a script** (`forgedcc: tests/node`): `weight` set, undone and redone (`smoke.test.ts:41-61`);
  `co` read (`:63-72`); `unwrap` with undo (`uv.test.ts:136-229`); a save and load compared by pixels
  (`smoke.test.ts:301-357`, GPU only). **No script test** writes `co`, runs `drag`, `setOccupancy`, the layout
  commands, or reads a complex's paths after a load (searched `tests/node/*.ts` for `beginInteractive`,
  `writeInteractive`, `setOccupancy`, `Layout`: no matches).

### 2.5 What litestl's binding system exports for UberTopo

- **Nothing script-facing. Missing.** Every `defineBindings` in UberTopo is in `dcc/` and binds a coredcc interface:
  command slots, the block provider, and the Spatial and RenderGeometry adaptors (searched UberTopo outside
  `source/litestl` for `defineBindings`, `BIND_FUNCTION`, `BIND_STRUCT_METHOD`, `BindingManager`: only `dcc/`, two
  test files and docs).
- **UberTopo builds no addon.** No CMake file outside litestl names N-API or a `.node` target (searched `*.txt`,
  `*.cmake`, `*.json`). So "tested under N-API only" (the owner's answer 7) can only mean tests in forgedcc's
  `tests/node`.
- **litestl binds no attribute types.** Nothing in `litestl: attr/` has bindings, so no column can be read as an array.
- **What the binding system can carry** (the litestl sweep; inferred from code):
  - **works:** numbers, bool, strings, enums; structs by pointer, reference or value; owned returns (`returnsOwned`);
    `util::Vector<T>` arguments from a JS array (copied; `forgedcc::addSolid` takes three);
    `std::span<T>` arguments from a matching typed array with no copy under N-API
    (`litestl: binding/napi/napi_runtime.cc:877-889`; `binding/binding.h:117-119`).
  - **works, the one bulk path out of C++:** the script allocates a typed array and C++ fills it through a mutable span
    (`coredcc: source/coredcc/bind/geometry_facades.h:55-57`).
  - **missing:** a typed array or `ArrayBuffer` returned from C++. A returned `Vector<T>` is a plain JS array built
    item by item, except `Vector<uint8_t>` (`napi_runtime.cc:1039-1077`).
  - **missing:** integers wider than 64 bits (`litestl: binding/binding_base.h:25-32`). A persistent id is 128 bits.
  - **missing:** JS functions as arguments. The substitute is a foreign object with slots.
  - **missing:** an error channel. A bound function can't throw; it returns a `Status`, and coredcc's TS turns that
    into a `ScriptError` (`coredcc: source/coredcc/bind/ts/core.ts:139-156`).
  - **missing:** liveness. A borrowed wrapper is a raw pointer; if C++ frees the object, the wrapper dangles
    (`litestl: binding/napi/napi_runtime.h:38-49`).
  - **unverified, a possible bug:** a `std::span` returned by value seems to reach JS as an empty object, though its
    generated type is `ArrayLike` (`napi_runtime.cc:1028-1079`; `binding/generators/typescript.cc:730-732`).

## 3. Transactions

### 3.1 How UberTopo's transactions meet coredcc

- **The editor.** `Editor<C>` journals edits. Each primitive is its own transaction; `begin`/`commit` group
  primitives, and a nested `begin` is a savepoint (`UberTopo: source/ubertopo/topo/edit/editor.h:6-11`, `:157-161`).
- **Barriers** are whole transactions that can't run inside another: `rebuild_regions`, `compact`, `edit_columns`
  (`editor.h:272-278`, `:328-338`; UberTopo `CLAUDE.md`, "Changing columns is its own undo step").
- **The block.** `ComplexBlock<C>` holds the complex, its editor and its journal. All three are private; only
  `EditCommand`, `EditSession` and the provider are friends (`dcc/complex_block.h:304-308`). In builds with the write
  guard, a write from elsewhere aborts.
- Only `EditCommand<C, Self>` (`dcc/edit_command.h:212-834`) writes:
  - `exec` runs `Self::edit(EditSession&, ctx)`. Each `EditSession::txn` is one journal transaction, and the command
    keeps a `{generation, id}` handle for it (`:114-145`, `:196-204`).
  - `undo` undoes its handles newest first, `redo` oldest first, each by `undo_expect`/`redo_expect` (`:310-382`).
  - `checkUndo`/`checkRedo` answer before anything acts; a lost history is `HistoryLost`, which coredcc turns into a
    barrier (`:402-413`, `:727-788`).
  - `discard` releases the transactions when coredcc drops the record (`:528-547`).
  - A failed `exec` undoes what it committed (`:275-292`).
- **Interactive commands** (`kInteractive`): `exec` opens an outer transaction; each `update` rolls back the last
  savepoint and runs the edit again from the drag's start; `finishInteractive` commits; coredcc's cancel rolls back
  (`:254-265`, `:423-473`, `:476-521`, `:673-690`).
- **Datapath writes.** `setValueUndo` on a complex member goes to the block type's handler, `complex_set_undo`, which
  runs `ubertopo.complex.set` (`complex_api.h:256-305`). A setter writes only inside the write scope an
  `EditCommand` opened (`:88-96`; `edit_command.h:64-85`).
- **Change notices.** Every exec, undo, redo and live update notifies the ChangeBus for the block
  (`edit_command.h:693-708`). The render version is the complex's version (`complex_render.h:101`).

### 3.2 What of this a script can reach

| Want | Today | Status |
|---|---|---|
| One write, one undo step | `cdcc.set(ctx, path, value)` on `weight` or `co` | **works** |
| Many writes of one member as one step | `cdcc.set(..., gesture)`; folds only on the same member (`complex_api.h:232-243`) | **works**, one member only |
| Open, write, commit or abort | `beginInteractive('ubertopo.complex.drag', {block})`, `writeInteractive(path, value)`, `commitInteractive`, `cancelInteractive` | **works** for `weight` and `co`; untested from a script; see the limits below |
| Several edits as one undo step | a script command whose `exec` calls `cdcc.set`/`cdcc.invoke`, with a `redo` slot | **works** only with a `redo` slot (§3.3); each sub-command is still its own journal transaction |
| A transaction of editor primitives | nothing | **missing** |
| A transaction validated once at commit | nothing; the mode is fixed to `Local` (`complex_block.h:320-330`) | **missing** |
| Rebuild regions after an edit | only inside `setOccupancy` and `setOccupancyAt` | **missing** as a script's own step |

- **Limits of `drag` as a transaction** (`complex_drag.h:42-67`, `:112-125`; inferred from code):
  - It takes datapath members only, and every path must be in the dragged complex.
  - Each `writeInteractive` rolls back the savepoint and sets every kept path again. n paths cost n² setter calls.
  - Each setter call is one primitive, validated alone, so a quad's corners still can't move together.
  - While it is open no other command runs, and a save of the block is refused as Busy (`complex_block.h:390-395`).

### 3.3 Nesting inside a coredcc or script command

- **An `EditCommand` may run as a sub-command,** if every parent on the stack has a `redo` slot. coredcc refuses a
  sub-command that has `redo` and isn't `RerunSafe` under a parent without `redo`
  (`coredcc: source/coredcc/command/executor/executor.cc:180-201`). No `ubertopo.complex.*` command is `RerunSafe`.
  - **So `cdcc.set` on a complex is refused in a script command without `redo`.** UberTopo's own test says so
    (`UberTopo: source/ubertopo/tests/dcc/test_dcc_datapath.cc:155-157`). The docs say otherwise (§6).
  - A script command with a no-op `redo` works: coredcc redoes the sub-commands.
- **Two `EditCommand`s can't nest on one block:** "another edit command is running on this complex"
  (`edit_command.h:238-240`). Sub-commands that run one after another are fine.
- **A datapath write inside an `EditCommand`'s own transaction joins it;** from any other command it is refused
  (`complex_api.h:272-287`).
- **An interactive command can't start inside a command** (`executor.cc:838`, `refuseNested`).
- **A script command can't own a journal transaction.** It can only run sub-commands. One coredcc undo step then holds
  n journal transactions, each validated on its own.
- **`snapshotUndo` can't cover a complex.** `willChange` needs the block type's `assign`
  (`coredcc: source/coredcc/command/block_snapshot.h:88`), and `ComplexProvider` binds none
  (`complex_block.h:480-491`). Inferred from code.
- **A script command with `folds` never folds a complex edit:** folding needs `snapshotUndo`, and a run with
  sub-commands doesn't fold (`coredcc: docs/script-hosts.md:394`, `:401`).

### 3.4 Undo steps, refusals and errors

- **One undo step per top-level record.** Folding: `ubertopo.complex.set` by gesture and member; `drag` is one
  transaction; a parent command is one step for all its sub-commands.
- **Every editor refusal is one status code.** `edit_status` maps any `EditCode` to `FailedPrecondition`, with the
  code's name and the report's detail in the text (`edit_command.h:51-60`). A script can tell `NonPlanarFace` from
  `DuplicateId` only by parsing the message. The element the report names doesn't reach the script as a path.
- **Histories that disagree clear the journal.** A transaction committed without a command, a write from outside the
  editor, or a refused undo clears the complex's journal; older steps then answer `HistoryLost`
  (`edit_command.h:244-249`, `:792-805`; `UberTopo: docs/plans/2026-11-29-delegated-undo.md`, §3.6). A script sees
  it through `historyNotice`.
- **Undo and redo set a sticky error,** since those slots return nothing (`edit_command.h:711-725`, `:802-805`).

### 3.5 `hostGate`

- **Built in coredcc, used by nobody in forgedcc.** `script::hostGate(ctx, what, kind)` is at
  `coredcc: source/coredcc/bind/facades.cc:181-198`. A search of forgedcc's `source`, `kits` and `tests` for
  `hostGate` finds nothing, on master and on PR #64's branch.
- **What it would refuse:** `Read` and `Write` inside any `ObjectModel`, `TransformModel` or `GraphKernel` slot;
  `Write` also under a `StrokeBrush` slot or a `Command` slot other than `exec`.
- **What is ungated today:** `addBox`, `addBoxAt`, `addSolid`, `useFirstScene`, `render`, `renderSheet`. A script's
  `renderGeometry.fill` can call `addBox` on master.
- **Commands and paths are already gated.** `cdcc.invoke`, `run`, `set` and `beginInteractive` go through coredcc's
  facades, which call `slotGate` (`bind/run_facades.cc:287`). A script API made of commands and paths inherits that. A
  new bound function that edits does not, and must call `hostGate(Write)` itself.
- **The gate needs a `Context`;** forgedcc's facades take a `Host`. `h.context()` gives it.
- **It is per Runtime.** A render of another document isn't seen (`coredcc: docs/script-hosts.md:311-312`).

### 3.6 A throw in the middle of an edit

| Where the script throws | What happens | Status |
|---|---|---|
| In a script command's `exec`, after sub-commands edited a complex | coredcc undoes the sub-commands, so the complex goes back. Each sub-command's commit had dropped the journal's redo side, which coredcc's history still holds; a later redo then refuses and clears the journal (`delegated-undo.md`, §3.6, "A composite command that fails after an `EditCommand` sub committed") | **works**, with a loud loss of redo |
| Between `beginInteractive` and `commitInteractive` | The command stays open. Nothing cancels it: the TS functions are plain calls with no dispose (`coredcc: source/coredcc/bind/ts/run.ts:138-165`). Every other command is Busy and the block can't be saved until the script cancels, or the document closes (`executor.cc:120-136`) | **broken** for a script that doesn't catch |
| Inside one datapath setter | The transaction rolls back (`edit_command.h:135-138`) | **works** |
| Inside C++ | There are no exceptions. An `EditCode` or a `Status` comes back | **works** |

- **litestl gives no "must close" helper.** An owning wrapper's destructor runs on `[Symbol.dispose]()` or at GC,
  and nothing warns when one is collected undisposed. A transaction object that a script forgets would stay open until
  GC.

### 3.7 Threads

- **One thread.** coredcc allows one env per process (`coredcc: docs/script-hosts.md:25-26`). litestl has no
  thread-safe functions and no async work (the litestl sweep: no `threadsafe`, `async_work` or `uv_` in `binding/`).
- **A block has an owning thread:** the one coredcc calls its slots from. The editor's triangle cache is flushed
  there (`complex_block.h:289-296`; `UberTopo: source/ubertopo/topo/tess_cache.h:46-51`).
- **UberTopo uses worker threads inside a call** (edge flattening, `dcc/complex_spatial.h:202`), and returns when
  they are done.
- No code checks which thread a call from JS into C++ runs on.

### 3.8 What a TS binding for UberTopo would sit on

Three places it could sit. They are not exclusive.

| Layer | What exists | What is missing beneath it |
|---|---|---|
| **Commands and paths** (the strategy's rule) | The executor, undo, gates, `gen-paths` types, List, Struct and Bytes values | Native `EditCommand`s for making, editing and bulk reads; values are coredcc's kinds only, so ids travel as hex strings or Bytes and arrays as Lists |
| **Bound functions in forgedcc** (as `addSolid`) | `Vector` and span arguments, `Status` returns | An undoable path beneath them (they must run commands), `hostGate`, typed-array returns, a `Context`-taking form |
| **Bindings on UberTopo's own types** (`defineBindings`) | litestl's binding system; UberTopo's `CLAUDE.md` names it for TS glue | Any UberTopo binding at all; an addon or a manager that forgedcc adds them to; a rule for `dcc/` types, which need coredcc; lifetime checks for wrappers of a block's data |

- **Whatever the layer, writes end in an `EditCommand`.** The block's editor is private to it.
- **`EditCommand` lacks three things a script transaction needs:**
  1. **A transaction filled step by step.** `update` rolls the last savepoint back on every call
     (`edit_command.h:442-445`). The choices today are one `edit()` that runs a whole batch, or replaying every step on
     each call as `drag` does.
  2. **A choice of validation.** The mode is set once, in `hold()`. `EditSession::editor()` gives the editor, so a
     command could switch to `OnCommit` for its own transaction; nothing does, and the deleted plan's pressure test
     found that this breaks inside an outer transaction (`eb3656f` plan, §10).
  3. **Ids.** `make_vertex` and `make_face` take the id from the caller (`editor.h:191`, `:209-215`). `ident::derive`
     and `derive_generator` are C++ only.
- **Rotations.** The deleted plan says a rigid rotation done in floating point is refused under any mode, because
  faces must be exactly planar unless the complex allows projectable faces (`UberTopo: source/ubertopo/topo/builder.h:21-23`).
  **Unverified** here beyond the Builder's comment.

## 4. Gap table

The "Matters" column rates each gap against the goal: a **high** gap blocks the goal, a **medium** gap limits it, and a **low** gap is only a wart.

| # | Area | What exists | What is missing or broken | Evidence | Status | Repos a fix touches | Matters |
|---|---|---|---|---|---|---|---|
| G1 | Make a complex | `addBox`, `addBoxAt`, `addSolid` over `Builder` | No command; block made outside the history; fails in a script command; `Root` not `FakeUser`; build errors dropped | `forgedcc: host/box.cc:30-64`; `complex_block.h:555-565` | broken | UberTopo, forgedcc | high |
| G2 | Primitive solids | none | UberTopo has no box, cylinder or extrude function (searched `source/ubertopo` outside tests for `make_box`, `make_cylinder`, `extrude`) | `box.cc:1-2`; strategy §8, the owner's answer 1 | missing | UberTopo | high |
| G3 | Topology edits | about 30 editor primitives | Only `set_position` and `set_attr` are reached, through `co` and `weight`; none has a command | `editor.h:191-323`; `complex_api.h:450-462` | missing | UberTopo | high |
| G4 | Script transaction | `EditCommand`, `drag` | No step-by-step transaction; `drag` is datapath only and quadratic | `edit_command.h:423-473`; `complex_drag.h:112-125` | missing | UberTopo, forgedcc | high |
| G5 | Validation per transaction | `ValidateMode::OnCommit` in the editor | Block editors are fixed to `Local`; a quad's corners can't move together | `complex_block.h:320-330`; `editor.h:78-83` | missing | UberTopo | high |
| G6 | New element ids | `ident::derive`, `derive_generator` | Not reachable from a script; no default seed rule built | `editor.h:191`, `:209-215`; `box.cc:75` | missing | UberTopo | high |
| G7 | Bulk positions | `Vertex.co` by path | One command per vertex; no bulk move | `complex_api.h:405-438` | missing | UberTopo | high |
| G8 | Element keys and topology by path | keys inside paths | No key as a value, no face loops, no edges, no origin, no version | `complex_api.h:358-449` | missing | UberTopo | high |
| G9 | Index access | `faces[i]`, `verts[i]` | O(n) per index; each element reached leaves an entry in the block's `items` map, never removed | `complex_api.h:112-128`; `complex_block.h:275-282`, `:316` | works, slow | UberTopo | medium |
| G10 | Columns | `weight` hard-coded | No list, add, read or write of other columns; `weight` must pre-exist | `complex_api.h:54`, `:364-382` | missing | UberTopo | medium |
| G11 | UV values | `unwrap`, layout commands, `uv:<layout>` in RenderGeometry | A script can't read or write a UV | `complex_layouts.h`; `complex_render.h:16-17` | missing | UberTopo, coredcc | medium |
| G12 | Read render geometry | `GeometryBuffers::update` in C++; the test app's `geometryUpdate` returns text | No `readGeometry` for scripts | searched coredcc `source`, `tests`, `apps`, `docs` (not plans) for `readGeometry`, `GeometryRead`: none; `coredcc: source/coredcc/testapp/host.cc:535` | missing | coredcc or forgedcc | medium |
| G13 | Typed arrays out of C++ | caller-supplied spans | No typed-array return | `litestl: binding/napi/napi_runtime.cc:1039-1077` | missing | litestl, or designed around | medium |
| G14 | Number lists in | `listOf` | A list that mixes whole and fractional numbers goes one item a call, also from a `Float64Array`. A list of positions that all happen to be whole becomes an Int list | `coredcc: source/coredcc/bind/ts/core.ts:440-460` | works, slow | coredcc | medium |
| G15 | Pick to path | `pick` gives `domain` and `element` (a row) | No way from a row to a path; `faceAt` only from a render | `coredcc: source/coredcc/bind/ts/scene.ts:480-499`; `complex_render.h:208-226` | missing | UberTopo or coredcc, forgedcc | high |
| G16 | Other spatial queries | `nearestInScene`, `pickRegion` in C++ | No script facade (only `coredcc::pick` is bound) | `coredcc: source/coredcc/bind/manager.cc:657`; `scene/nearest.h:138`; `scene/pick_scene.h:63` | missing | coredcc | low |
| G17 | `cdcc.set` in a script command | the re-run rule | Refused on a complex without a `redo` slot; docs say it is allowed | `executor.cc:180-201`; `test_dcc_datapath.cc:155-157` | broken (docs) | coredcc docs, or UberTopo | medium |
| G18 | Snapshot undo | `snapshotUndo`, `willChange` | A complex has no `assign` | `block_snapshot.h:88`; `complex_block.h:480-491` | missing | UberTopo | low |
| G19 | Error detail | `edit_status` | One status code for every refusal; no element path | `edit_command.h:51-60` | missing | UberTopo | medium |
| G20 | `hostGate` | built in coredcc | forgedcc calls it nowhere | `facades.cc:181-198`; search of forgedcc | missing | forgedcc | medium |
| G21 | Open drag after a throw | `cancelInteractive` | No dispose wrapper; the document stays Busy | `run.ts:138-165` | broken | coredcc or forgedcc TS | medium |
| G22 | Object for a shared complex | `newObject` | No `location` input: two objects of one complex land together | `complex_object.h:116-126` | missing | UberTopo | medium |
| G23 | Frame origin | `newObject` adds it | `core.object.new(data=complex)` doesn't; a script can't read the origin | `complex_object.h:6-17` | missing | UberTopo | medium |
| G24 | Keep flag from a script | `Root`, `FakeUser` in C++ | No script-visible command, member or facade sets either (searched coredcc for `core.block.*` ids and `fakeUser`; the coredcc sweep searched for `BlockFlags::Root` and `BlockFlags::FakeUser`) | `coredcc: source/coredcc/command/block_commands.h:82-83`, `block_edits.h:19-20` | missing | coredcc or UberTopo | low |
| G25 | Changes for a renderer | `version`, `fill` | No `changes`: every new version is read whole | `complex_render.h:18` | missing | UberTopo, forgedcc | low |
| G26 | Script object geometry drawn | skipped on master | PR #64 draws it | `forgedcc: source/forgedcc/render/extract/extract.cc:304-310` | in flight | forgedcc | low for complexes |
| G27 | Save with a script object type | `saveLibrary` | The whole save is refused | `coredcc: source/coredcc/bind/foreign_object.cc:347`; `lib/io/save.cc:288-334` | broken, by design | coredcc | medium |
| G28 | forgedcc TS library | `tests/node/support.ts` | No shipped TS; no typed commands or paths; render types by hand | `forgedcc: tests/node/support.ts:45-184`; `run.mjs:79-84` | missing | forgedcc | medium |
| G29 | Coordinate types | `double` | The other two aren't registered | `complex_api.h:22` | missing | UberTopo | low |
| G30 | Strict kits and script types | `defineKit`; the host is strict | A `defineObjectType`, `defineTransformType` or `defineStrokeBrush` refused for being outside a kit has already stored its interface table, so the same id is then refused inside a kit too (AlreadyExists). Commands and tools are clean. From the coredcc sweep; this session checked only the order of the calls in `foreign_object.cc` | `coredcc: source/coredcc/bind/foreign_object.cc:262-268`, `:292-300`, `:341`; `bind/foreign_transform.cc:226-254`; `bind/tool_facades.cc:280-287` | broken, **unverified** (no test covers it) | coredcc | medium |
| G31 | Element tools on a complex | `TransformableElements`, `ElementAccess` in coredcc | A complex implements neither, and TS reaches neither | `complex_api.h:337-347`; `coredcc: source/coredcc/tool/elements.h:66-94` | missing | UberTopo, coredcc | low for scripts |
| G32 | A file without its kit | placeholders | A block whose type isn't registered loads as a placeholder; no kit version is checked on load | `coredcc: source/coredcc/lib/io/load.cc:125-129`; `docs/kits.md:86-98` (the coredcc sweep) | works; version check missing | coredcc | low |

## 5. Lifecycle of what a script registers or makes

Three things are compared: an object of a **script object type** (`defineObjectType`), a **script command**
(`defineCommand`), and a **complex made by a script** through today's facades.

| Aspect | Script object type | Script command | Script-made complex (today) |
|---|---|---|---|
| **Save and load** | **broken**: storage is `Unspecified` and there is no serialize slot, so the save fails: "these types neither serialize nor are Transient: …" (`foreign_object.cc:347`; `save.cc:288-334`; `docs/script-hosts.md:273-276`). No script-facing way to choose a storage | not data; the script defines it again each session | **works**: `Payload`, through `topo::write` (`complex_block.h:381-441`, `:546-547`). Tested in C++ with a UV layout and a custom column (`UberTopo: source/ubertopo/tests/dcc/test_dcc_serialize.cc:183`); from a script only by pixels |
| **Undo and redo** | never an undo step: `newForeignObject` is refused in every command slot, `exec` included, and records nothing (`foreign_object.cc:387-390`; `script-hosts.md:248`). The host follows with `markHostDestroyed`/`markHostRestored`. Commands on the object undo and redo, and its slots hear of it. A `snapshotUndo` command can't name one: no `assign` | `undo` required, `redo` optional; without `redo` its `exec` runs again and may run only `RerunSafe` or redo-less sub-commands (`script-hosts.md:316-336`); it may not make blocks directly (`:412-423`) | **broken** for the making (§2.3); **works** for edits |
| **Copy and duplicate** | **broken**: `core.object.duplicate` fails with Unsupported, "has no serialize and deserialize" (`script-hosts.md:274-276`) | n/a | **works**: `ComplexProvider::duplicate`, with an empty journal (`complex_block.h:365-380`); the copy keeps `FakeUser` and loses `Root` (`duplicate.cc:161`) |
| **Delete** | `release(key)` runs once, when the block is destroyed for good; it can run inside `invoke` or `clearHistory` (`script-hosts.md:284-290`) | `discard` | `core.block.delete`; a command that outlives the block finds nothing to release (`complex_block.h:9-12`). A delete cascades along strong references, so re-point objects first (deleted plan, stage 2; **unverified** here) |
| **Render** | **in flight** (PR #64); skipped on master (`extract.cc:304-310`) | n/a | **works** |
| **Pick** | its bounds only: the element is always -1, since the shim's Spatial has no domains and no `pick` slot (`foreign_object.cc:112-118`, the coredcc sweep). Without `localBounds` it can't be picked (`script-hosts.md:259`) | n/a | **works** to a row; no path from it (G15) |
| **Datapath** | its struct inherits `coredcc.SceneObject`; channels come from its transform type; no members of its own (`foreign_object.cc:340-342`) | inputs and outputs as specs | `faces`, `verts`, `weight`, `co`, occupancy (§2.4) |
| **Change notice and version** | `notifyChanged` only; `invalidateData` isn't bound, though `script-hosts.md:253` offers it. `renderGeometry.version` is asked again whenever the Library's epoch moves (`foreign_object.cc:348`) | n/a | ChangeBus on every edit; the version isn't readable by path (G8) |
| **Kits** | must be defined inside `defineKit` in forgedcc: the host is strict (`forgedcc: host.cc:145-146`; `coredcc: source/coredcc/base/kit.cc:376-382`; PR #64's outcome says the same). A refusal seems to leave the type half registered (G30) | the same, and a refusal leaves nothing behind (`coredcc: tests/wasm/kit.test.ts:216-239`, the coredcc sweep) | the kit `ubertopo`, native |

- **The other kinds a script registers** (the coredcc sweep; none holds geometry):

  | Kind | Saved | Strict kits |
  |---|---|---|
  | Transform type | its objects are native `coredcc.Object` records, with a `version` and an `upgrade` slot (`coredcc: source/coredcc/bind/foreign_transform.h:16-18`, `:47-49`); **unverified** by a test | **broken, unverified** (G30) |
  | Node type | graphs are native; a node whose type isn't registered is kept as a plain node (`source/coredcc/graph/api.h:19`); **unverified** by a test | clean |
  | Tool | runtime only | clean |
  | Stroke brush | runtime only; its undo is its own | **broken, unverified** (G30) |

- **Loading a file whose types aren't registered** keeps the blocks as placeholders (`coredcc: source/coredcc/lib/io/load.cc:125-129`;
  `listPlaceholders`, `resolvePlaceholders`, `library.ts:114-141`). forgedcc always loads the kit `ubertopo`, so a
  complex is never one there.
- **`Root` and `FakeUser` come back from a file** (`load.cc:113-123`, the coredcc sweep).
- **The owner's example, stated exactly:** a script can't register a custom *data block* type at all. It can register
  an *object* type, whose objects are blocks. Those are what can't be saved or duplicated.

## 6. Mismatches between layers

**Docs against code**
- **`cdcc.set` and the re-run rule.** `coredcc: docs/script-hosts.md:321` says "`cdcc.set` runs `core.property.set`,
  which is RerunSafe", and `bind/ts/index.ts:291` says "(`cdcc.set` is)". On a complex member `cdcc.set` runs
  `ubertopo.complex.set`, which is not (`complex_api.h:450-452`), and is refused.
- **`addBox` is "one undoable step"** (`forgedcc: source/forgedcc/host/host.h:67`). Only its object is.
- **`addBox` says "The block is a root"** (`host.h:66`); the owner's decision is `FakeUser`.
- **`register_complex`'s comment names four commands** (`complex_api.h:349-351`); it registers nine.
- **`invalidateData` is offered to scripts** (`coredcc: docs/script-hosts.md:253`) and isn't bound (searched `bind/`;
  the one hit is a comment, `bind/foreign_object.h:19`). `docs/embedding.md:805-806` has it right: scripts use
  `notifyChanged` (the coredcc sweep).
- **"A refused registration leaves nothing behind"** (`coredcc: source/coredcc/bind/foreign_transform.h:56`;
  `bind/foreign_object.cc:238-239`). Under strict kits it seems to (G30).
- **"The blocks' types need an `assign` slot; coredcc's all have one"** (`coredcc: docs/script-hosts.md:365`). Script
  object types and complexes have none, so `snapshotUndo` covers neither.
- **The deleted plan says forgedcc runs `gen-paths`,** so `ubertopo.complex.*` is typed (`eb3656f` plan, §2.6).
  `forgedcc: tests/node/run.mjs` only aliases `gen_paths.ts`; no suite calls `generatePaths`, `apiCatalog` or
  `typed` (searched `tests/node`). Commands are invocation strings with casts (`uv.test.ts:169`, `:248`).
- **The strategy, §7:** "UberTopo gets no bindings of its own. Scripts reach it through commands and datapaths."
  UberTopo's `CLAUDE.md` says "TypeScript/Python glue goes through litestl's binding system". The owner now expects a
  TS binding API for UberTopo. These need one rule (§7).
- **forgedcc's `CLAUDE.md`:** "never change those projects through forgedcc's submodule checkouts". The UberTopo
  checkout is already on a branch, `forgedcc/script-geometry`, with a commit.

**TS types against native bindings**
- **Render types are written by hand** in a test file (`forgedcc: tests/node/support.ts:45-184`), because the
  bindings exist only with `FORGEDCC_GPU`. Nothing checks them against `host/render/*.cc`.
- **`faceAt` is typed `string`** and holds a path with a struct suffix (`…faces["<32 hex>"] : ubertopo.Face`,
  `smoke.test.ts:476`). A script must parse it to use it as a path.
- **litestl's generated types** call a vector member `(T)[]` where the value is a Proxy with `length`, indexing and
  iteration only, and say nothing of who owns a return (the litestl sweep; `typescript.cc:682-693`, `:744`).
- **`Host` and `Context`.** forgedcc's facades take the `Host`. A script gets it from the context by a property that
  coredcc's `Session` defines on its own wrapper, `__host` (`coredcc: source/coredcc/bind/ts/core.ts:281`;
  `smoke.test.ts:44`). Whether the `ctx` a command's `exec` receives has it is **unverified**.

**Tests against what they claim**
- **`smoke.test.ts:3`** says "editing an UberTopo complex by datapath with undo and redo". It edits `weight` only.
  No script test writes a position.
- **The save and load case** (`smoke.test.ts:301-357`) checks pixels and four kit values, not the complexes' paths,
  and runs only with the GPU.
- **Nothing undoes `addBox`** (§2.3).
- **UberTopo's `dcc/` commands are tested in C++ only.** The owner's answer was "tested under N-API only" for the new
  half; UberTopo has no N-API harness (§2.5).

**Pins and versions**
- **forgedcc's gitlinks** are coredcc `868c6cf` and UberTopo `8780c56` (`git ls-tree HEAD`); the checkouts are at
  `01aa33a` and `bde3e51`, uncommitted in forgedcc. `docs/tasklist.md:26-27` records the old pins.
- **UberTopo `bde3e51`** moves `UBERTOPO_COREDCC_TAG` to `01aa33a` and says it is "not yet built or tested at this
  pin". forgedcc's CMake check (the tag is an ancestor of `extern/coredcc`) holds for the checkouts.
- **`868c6cf..01aa33a` changes code** in `bind/facades.cc`, `bind/foreign_command.h`, `scene/geometry_buffers.cc`,
  `scene/render_geometry.{h,cc}` and the test app: `hostGate` and `geometryVersion`. The rest is docs.
- **PR #64 was built on `868c6cf`** and asks for `hostGate` and `geometryVersion` "once pinned". It has its own
  `extract::geometryVersion(lib, data)` (`forgedcc: source/forgedcc/render/extract/read_mesh.cc:43`), a different
  function from coredcc's `geometryVersion(rt, g)`.
- UberTopo's and coredcc's gitlinks both point to the same litestl commit, `818e036`.

## 7. Decisions for the owner

The first two are the ones the strategy leaves open.

1. **Pick to element path.** A forgedcc helper over new UberTopo reads (row to id), or a new optional slot on
   coredcc's `Spatial` that names an element as a path for every host? Rows are reused after edits, so either needs
   the version the pick was made at.
2. **Saving a document that holds a script object type.** Leave the save refused, or make such types `Transient` with
   a way to remake them after a load? faberforge saves its own objects, so `Transient` would turn its loud failure
   into a silent omission.
3. **Where the TS API for UberTopo sits.** Commands and paths only (the strategy's rule), bound functions in
   forgedcc, or litestl bindings on UberTopo's types? The strategy's sentence "UberTopo gets no bindings of its own"
   needs to change or stand.
4. **Who may edit UberTopo and coredcc from forgedcc's checkouts.** `CLAUDE.md` forbids it; this work's brief allows
   it on branches. Should `CLAUDE.md` change, and do the branches merge to those repositories' masters by PR?
5. **The shape of a script transaction.** One batch command (a list of ops, validated at commit), or a transaction a
   script holds open and fills call by call? The second blocks every other command while open and needs an answer
   for a script that throws or forgets to close.
6. **Validation inside a script transaction.** `OnCommit` for the whole transaction (in-between states may be
   invalid), or `Local` with bulk primitives only?
7. **Ids from scripts.** Does a script ever supply ids, or always a seed? The recorded answer covers a batch's default
   seed (content hash and op index) only.
8. **How ids and arrays cross.** Ids as 32-hex strings, as 16-byte Bytes, or as two 64-bit numbers? Positions as
   coredcc Lists (copied, item by item when mixed) or as typed arrays through bound functions (no copy in, a
   caller-supplied array out)?
9. **The spike facades.** Remove `addBox`, `addBoxAt` and `addSolid` once commands exist, or keep them as wrappers?
   29 files under `tests/` use them.
10. **Where forgedcc's TS lives,** and whether it is typed by `gen-paths` at build time. The deleted plan recommended
    `source/forgedcc/ts/`.
11. **Edges.** Are edges addressable (a collection, ids, picks) in the first version? Two edges can join the same two
    vertices, so a pair of vertex keys doesn't name one.
12. **Error detail.** Should an editor refusal carry its code and element as data, or is the message enough for an
    agent?
13. **PR #64.** Merge it before this work, or fold `hostGate` and `geometryVersion` into it first? It touches the
    extractor that script-made complexes are drawn through.
14. **Testing.** UberTopo's new commands "under N-API only" means forgedcc's `tests/node` is their only test. Is that
    intended, given UberTopo's own C++ `tests/dcc` suite and its CI?
15. **Faults found on the way** in coredcc and litestl (the strict-kit leftovers, G30; the span return, §2.5; the doc
    errors of §6). Fix them on this work's branches, or hand them to those sessions?
16. **The pins.** When are forgedcc's gitlinks and `docs/tasklist.md` moved to coredcc `01aa33a` and UberTopo
    `bde3e51`: now, unbuilt, or with the first build of the implementation?

**The owner's answers** (2026-12-22):
- **#2:** fix it. A document that holds objects of a script's object type saves and loads.
- **#3:** no TS binding API for UberTopo for now. The strategy keeps the option open (coredcc `139b12c`, branch
  `forgedcc/script-geometry`). Scripts read a few elements live, by key, through the datapath, and walk many
  through copied topology views (§11), with the TS iterators in UberTopo's `dcc/ts/`.
- **Views:** copied first. Zero-copy page views come only if the copies prove costly (§11).
- **Scope:** "avoid fine grained topology editing inside TS itself". Topology algorithms are C++: UberTopo's
  operators now. Later, perhaps C++ plugins that coredcc compiles from source with the host's own compiler, so that
  no intermediate C API is needed. Not in this work.
- **#5 and #6:** an edit is one command, whose transaction is checked once at commit. A script never holds a
  transaction open.
- **#11:** edges are addressable. **#13:** this work doesn't depend on PR #64.

## 8. What was not checked, and why

- This research ran no code. Every behaviour above is read from the source. The ones most worth a first experiment: `addBox`
  inside a script command; `cdcc.set` on a complex in a redo-less script command; a quad corner moved by path;
  `drag` from a script; a redo after a script command threw.
- **The subagents' findings were spot-checked, not re-read.** Checked here: the save refusal, the duplicate's flags,
  the strict-kit message, the order of calls in `registerForeignObjectType`, `invalidateData`'s absence from `bind/`,
  `listOf`, the pick result, and that only `pick` is bound. Not checked here: the litestl sweep's line numbers, the
  gate of each facade, the transform type and stroke brush halves of G30, and the saving of script transform and node
  types.
- **The new pins were not built.** Whether UberTopo's `dcc/` compiles and passes against coredcc `01aa33a` is unknown.
- **PR #64** was read through its plan, its diff's file list, `frame.h` and its test's outline, not line by line.
- **UberTopo's editor internals:** the cost and exact refusals of each primitive, `OnCommit`'s coverage, and the
  claim about rotations were taken from comments and the deleted plan.
- **`topo::write`'s format** and what an older file does with new columns.
- **litestl's `io/`** (out of scope) and its WASM runtime (UberTopo is N-API only).
- **coredcc's test app, path.ux, faberforge:** not read.
- The session was told not to read `C:\dev\coredcc` or `C:\dev\UberTopo`, and did not. Other sessions may have newer work there.
- **Performance numbers:** none measured. "O(n)" and "quadratic" are from the code's shape.

## 9. Checked after the report

The session that commissioned this report re-read these claims against the code, also without running anything.

- **Confirmed:**
  - The spike makers, G1: `lib.create` outside the executor, `Root`, then `executor()->run` (`forgedcc: host/box.cc:30-64`).
  - The re-run refusal behind G17 (`coredcc: executor.cc:180-201`), with UberTopo's own test comment saying the same
    (`test_dcc_datapath.cc:155-157`), against `coredcc: docs/script-hosts.md:321`.
  - `Local` fixed in `hold()`, G5 (`complex_block.h:320-330`). Its comment gives the reason: under `OnCommit`, a bad
    update inside an open drag would lose the whole drag (plan `2026-12-21-dcc-edit-validation`).
  - `update` rolls back on every call, G4 (`edit_command.h:442-445`).
  - Script object types' `Unspecified` storage, G27 (`foreign_object.cc:347`, commented "the host saves them"), and
    the save's check (`save.cc:288-293`).
  - No `hostGate` in forgedcc's `source`, `kits` or `tests`, on master or on PR #64's branch, G20.
  - The strategy's rule, at `coredcc: docs/plans/2026-12-01-dcc-host-integration-strategy.md:426`.
- **Corrected, G5 and §10, found by the plan's author** (`docs/plans/2026-12-22-script-geometry.md`):
  `set_position` itself refuses a move that leaves a planar face non-planar, in every validation mode
  (`UberTopo: topo/edit/editor_impl_vertex_edge.h:127`). So `OnCommit` doesn't let a quad's corners move one at a
  time, and the fixed `Local` mode isn't what stops it. Moving them together needs a bulk primitive in the editor.
- **Corrected, G13:** litestl *can* return one typed array. A returned `Vector<uint8_t>` becomes a `Uint8Array` over a
  fresh `ArrayBuffer` (`litestl: binding/napi/napi_runtime.cc:1044-1052`). So bulk values can leave C++ as bytes today,
  which a script views as a `Float64Array` without a copy. Only typed returns of other element types are missing.
- **Stronger than "unverified", G30:** `registerForeignObjectType` registers its interface tables before `api.add` and
  `blocks.add` (`foreign_object.cc:296-345`). Those two are where strict kits refuse (`coredcc: api/struct.cc:156`,
  `lib/registry.cc:88`), and nothing between them rolls the tables back. A retry inside a kit then meets the
  "interfaces are registered … already" check at the function's top (`:262-268`). Still not run.

## 10. Batch edits without a TS binding API (checked 2026-12-22)

The owner asked whether batch edits need UberTopo bindings. They don't: every piece goes through commands and the
datapath. The batch is the deleted plan's `ubertopo.complex.edit(block, ops: List of Struct, seed)` (`eb3656f`, §4.6).
Read from code only, at the pins in the header.

- **Ops in.**
  - A native command can declare a list of structs: `PropertyDef::listProp(name, item)` and `structProp`
    (`coredcc: props/def.h:176-181`).
  - A struct field may be Optional, so one op struct with optional fields covers every op kind. A field may itself
    be a list (`def.h:370-375`).
  - In TS, `cdcc.run(ctx, id, inputs)` turns a plain object into a struct, an array into a list and a `Uint8Array`
    into Bytes (`coredcc: bind/ts/core.ts:427-470`, `:513`).
  - `coerce` makes an Int into a Float for a Float item (`def.h:417`), so positions that happen to be whole (G14)
    still arrive as Floats.
  - Caps: 2^24 list items and 64 MiB of Bytes (`props/value.h:34-36`).
- **Results out.** Outputs are declared with `CommandDef::output` (`coredcc: command/command.h:248`), and `run`
  returns them as JS values (`bind/ts/run.ts:69-79`). So `made`, the keys each op made, reaches the script.
- **One transaction, checked once.**
  - A non-interactive `EditCommand`'s `exec` opens no outer transaction. So no transaction encloses any `EditSession::txn`
    (`UberTopo: dcc/edit_command.h:111-145`, `:266-273`).
  - `EditSession::editor()` gives the editor (`:97`), and `options()` is mutable (`topo/edit/editor.h:151`).
  - Primitives add to `txn_touched_` in every mode (`topo/edit/editor_impl_txn.h:722-736`, `:786-788`).
  - The per-primitive check runs only under `Full` or `Local` (`:588`).
  - The outermost commit checks `txn_touched_` under `OnCommit` (`:161-170`).
  - So a command that sets `OnCommit` before its first primitive and restores `Local` after the commit checks the
    batch once.
  - **But this doesn't let a quad's corners move one at a time** (found by the plan's author, see §9). The check
    runs once, yet `set_position` refuses a move that bends a planar face, in every mode.
  - The case the deleted plan's pressure test broke, an outer transaction, can't arise here. While a drag is open,
    coredcc runs no other command, and a second `EditCommand` on the block is refused (`edit_command.h:238-240`).
    The command still refuses when `depth()` isn't 0.
- **Undo.** The command keeps a handle for each transaction it commits, so the batch and a following
  `rebuild_regions` are one undo step (§3.1).
- **Making a complex.** A native command creates a block undoably through coredcc's `CreatedBlocks`
  (`coredcc: command/block_commands.h:29-48`): undo moves the block to the history, and redo brings it back with
  its id.
- **Gates and throws.** `run` already goes through `slotGate` (§3.5). The batch is one call, so a script that throws
  while building its ops has sent nothing, and nothing stays open (unlike G21).
- **Reads for the TS iterators** need no binding either. A member is `ApiStruct::add(PropertyDef, ValueAccessor)`,
  whose getter returns any `PropValue` (`UberTopo: dcc/complex_api.h:405-438`). A `bytesProp` member returning
  `PropValue::ofBytes` reaches TS as a `Uint8Array` (`core.ts:396-399`). A large complex may need its snapshot
  split across members to stay under the 64 MiB cap.
- The following limits apply, and none of them comes from the bindings:
  - A script command that runs the batch needs a `redo` slot (a no-op is enough), because of the re-run rule (G17).
  - Building the ops costs about one N-API call per field of each op (`structOf`, `core.ts:463-470`). This hasn't
    been measured. Bulk moves of positions should go as Bytes, in a separate `setPositions`.
  - A script can't read what op n made before op n+1 runs. It names op n's results as `$n.k`, inside the batch.
  - An edge named by its two vertex keys is ambiguous (decision 11).

## 11. Topology views for the TS iterators (2026-12-22)

From the session's discussion with the owner. A **topology view** is a copy of one complex's topology at one
version, held in TS as typed arrays. The TS iterators walk the view, never the live complex. (This document avoids the word
"snapshot" for a view, because coredcc's `snapshotUndo` and UberTopo's copy-on-write `Complex` copies already use that word.)

- **How it is read:** `cdcc.get` of read-only Bytes members on `ubertopo.Complex`, written by UberTopo's C++
  from the live columns (§10, "Reads"). Each arrives as a fresh `Uint8Array`, viewed as `Uint32Array` and
  `Float64Array`.
- **What it holds, by row,** only what the walks of `topo/complex.h` need:

  | Domain | Columns | Bytes per row | Rows per face* | Bytes per face |
  |---|---|---|---|---|
  | Coedge | the 7 links, `.c.flags`, live | 30 | 4 | 120 |
  | Edge | `.e.vs`, `.e.disk`, `.e.c`, live, id | 45 | 2 | 90 |
  | Face | `.f.l`, `.f.region`, `.f.shell`, `.f.flags`, live, both sides' `.fs.shell_next`, id | 46 | 1 | 46 |
  | Loop | `.l.c`, `.l.f`, `.l.next`, `.l.size`, live, id | 33 | 1 | 33 |
  | Vertex | `.v.e`, live, id | 21 | 1 | 21 |

  \*For a closed, mostly-quad complex: about 310 bytes per face, 230 without ids, and 24 more for positions.
  Architectural models (n-gons with openings, non-manifold walls) have more coedges per face: say 300 to 400.
  About 10k faces make 3 MB, 100k make 31 MB, and 1M make 310 MB, over the 64 MiB cap of one Bytes value.
- **Loaded lazily, by column group.** A walk from faces to their vertices needs only faces' `.f.l`, loops' `.l.c`
  and `.l.next`, and coedges' `.c.next` and `.c.v`: about 50 bytes per face. Ids are read when an element leaves the
  view. Groups also keep each member under the cap.
- **Rules:**
  - Rows never leave a view. A row means one element only at one version: rows of killed elements are reused, and
    `compact` renumbers them. Anything that leaves (an edit's input, a path, a kept value) names the element by key.
  - A pick (a row of the current complex) becomes a key only when the view's version is the current one.
  - A command given elements chosen from a view may take `expectVersion` and refuse if the complex has moved on.
  - After its own edits, the TS module drops that block's views; the next read makes new ones.
- **Why not read the live complex per step:** coredcc measured about 1.5 µs per call from TS into C++ ("the
  gizmo's 3 µs is the fixed cost of two calls", `coredcc: docs/plans/2026-11-28-p6a-napi-addon.md:465`). A walk of
  100k faces reads about 1.2M links: about 2 s, against milliseconds for a copied view. Estimated, not measured.
- **The later option, zero-copy page views.** litestl's Dense pages are reference-counted buffers, and a write
  copies a page first whenever it is shared (`buf.unique()`, `litestl: attr/paged_store.h:204`, `:242`, `:277`).
  A view that holds a reference to each page therefore stays frozen at its version without a copy.
  - The cost moves to the editor: later edits copy the 4096-element pages they touch that a view holds, and old
    pages live until the view is disposed.
  - Debug builds catch a write into a shared page (`LITESTL_ATTR_CHECKS`, `paged_store.h:24-28`); release builds
    don't. The arrays would stay private to the TS module.
  - Needs a new N-API path in litestl (an external ArrayBuffer per Dense page) and so the binding API the strategy
    keeps open. Absent and Constant pages have no buffer; TS fills them.
  - Some embedders refuse external ArrayBuffers: Electron since v21, under V8's memory sandbox
    (`napi_no_external_buffers_allowed`). Whether NW.js (DEC-006) allows them must be checked first.
- Callers of the iterators see the same interface whichever storage is underneath. The storage stays private to the module.
