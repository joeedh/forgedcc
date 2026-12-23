# UberTopo geometry editable by script: the implementation plan

Draft 1, 2026-12-22. Not yet pressure-tested. Written from reading code only: nothing was built or run for it.

- **Inputs:**
  - the report [`docs/research/2026-12-22-script-geometry-api-gaps.md`](../research/2026-12-22-script-geometry-api-gaps.md)
    ("the report"), its gaps G1 to G32, the owner's answers in §7, and §9 to §11;
  - the strategy, coredcc `docs/plans/2026-12-01-dcc-host-integration-strategy.md`: §7 (UberTopo needs no bindings of
    its own so far, and may get a TS binding API if one becomes necessary), §8 "Geometry from script objects", and
    §10 "C++ plugins (before the window)";
  - the deleted coredcc plan (`eb3656f`), for its owner answers and its pressure test (§10 there).
- **Checkouts read:** UberTopo `bde3e51` (branch `forgedcc/script-geometry`), coredcc `9ce40e5` (branch
  `forgedcc/script-geometry`, on coredcc master `fc4d1f0`), litestl `818e036`. forgedcc's committed gitlinks are
  still UberTopo `8780c56` and coredcc `868c6cf`.
- **Notation:** `U:` is UberTopo `source/ubertopo/`, `C:` is coredcc `source/coredcc/`, `F:` is forgedcc. A key is
  an element's persistent id as 32 lowercase hex digits, high word first (`U:dcc/complex_block.h`, `id_key`).

## 1. Goal and scope

**Goal:** a script running in forgedcc can make an UberTopo complex, edit it with coarse commands, read it, and pick
into it. Every edit is undoable, and the document saves and loads. Agents model buildings and terrain this way.

**In scope:**
- **Making a complex:**
  - one undoable command from arrays (`ubertopo.complex.make`);
  - the first primitive solids, `box` and `prism`, as UberTopo operators with commands;
  - the spike facades `addBox`, `addBoxAt` and `addSolid` rebuilt on `make`.
- **Editing:**
  - bulk positions (`setPositions`), checked once at commit;
  - attribute columns: list, add, read and write;
  - a first set of modeling operators, `extrude` and `cutHole` (the owner's choice, §7 D1).
- **Reading:**
  - a few elements live, by key, through new datapath members (G8);
  - many elements through copied topology views, walked by TS iterators in UberTopo's `dcc/ts/` (report §11);
  - pick to key (G15).
- **Undo and safety:** several commands as one undo step from a script (G17), `hostGate` in forgedcc's facades (G20),
  and an interactive command left open by a throw (G21).
- **Saving and duplicating objects of a script's object type** (G27), and the strict-kit fault G30.
- **forgedcc's TS library** (G28): where it lives, typed paths and commands through `gen-paths`, and its tests.
- **The doc faults of report §6.**

**Out of scope:**
- **Fine-grained topology editing from TS.** The editor's primitives are not given to scripts as commands or ops.
  The deleted plan's `ubertopo.complex.edit` batch is dropped.
- **A TS binding API for UberTopo.** The strategy keeps the option open; nothing here needs one.
- **Zero-copy page views** (report §11, "The later option"). The iterators' interface is kept independent of storage
  so they can come later.
- **C++ plugins** (strategy §10). Nothing here blocks them: an operator is a plain C++ function with a thin command,
  the shape a plugin adds.
- **forgedcc PR #64** (script object geometry drawn, G26). This work doesn't depend on it.
- **The other gaps:** G11's UV writes (UVs are readable through columns, §3.6), G12 `readGeometry`, G16 other spatial
  queries, G18 snapshot undo for complexes, G25 render changes, G29 other coordinate types, G31 element tools, G32
  the kit version check on load.
- **Saving script transform types, stroke brushes and node types.** G27 is about object types only.
- **WASM.** UberTopo is native only (DEC-005).

## 2. The owner's decisions this builds on

| # | Decision | Date | Source |
|---|---|---|---|
| O1 | No TS binding API for UberTopo for now; the strategy allows one later if necessary. Scripts reach UberTopo through commands and the datapath | 2026-12-22 | report §7; strategy §7 (coredcc `139b12c`) |
| O2 | No fine-grained topology editing in TS. Topology algorithms are C++, as UberTopo operators. A need that no coarse command meets is a candidate operator; until it exists, C++ plugins are the intended answer, not the editor's primitives | 2026-12-22 | report §7; strategy §10 (coredcc `9ce40e5`) |
| O3 | One command per edit. Its transaction is checked once at commit (`ValidateMode::OnCommit`). A script never holds a transaction open | 2026-12-22 | report §7, #5 and #6 |
| O4 | Few elements are read live by key; walks use copied topology views loaded lazily by column group; the iterators live in UberTopo `U:dcc/ts/`; zero-copy views later, if copies prove costly | 2026-12-22 | report §7 and §11 |
| O5 | A pick becomes a key through a view at the current version. No new `Spatial` slot in coredcc | 2026-12-22 | report §11, "Rules" |
| O6 | Edges are addressable | 2026-12-22 | report §7, #11 |
| O7 | A document that holds objects of a script's object type saves and loads. Dropping them silently is not a fix | 2026-12-22 | report §7, #2 |
| O8 | This work doesn't depend on PR #64 | 2026-12-22 | report §7, #13 |
| O9 | C++ plugins come later: not planned here, not blocked | 2026-12-22 | strategy §10 |
| O10 | UberTopo owns primitive commands such as box and cylinder | before 2026-12-22 | deleted plan §9 |
| O11 | Faces are not snapped to a plane: `projectable` and the script's own rounding are enough | before 2026-12-22 | deleted plan §9 |
| O12 | A complex made by a script is kept with `FakeUser`, not `Root` | before 2026-12-22 | deleted plan §9 |
| O13 | A batch's default seed is the complex's content hash and the op's index | before 2026-12-22 | deleted plan §9 |

- **O13 applied here:** there are no batches, so an operator's default seed is the content hash and the command's
  id (§3.7; §7 D6 asks whether that cost is acceptable).
- **"Tested under N-API only"** in the deleted plan answered N-API against WASM. UberTopo's C++ `tests/dcc` suite
  still tests every new command here, and forgedcc's `tests/node` tests the script side.

## 3. The design

### 3.1 Where things live

| Repository | Path | What |
|---|---|---|
| UberTopo | `U:ops/` (new library `ubertopo_ops`, links `ubertopo_topo` and `ubertopo_ident` only) | The run part of the operators: `MeshArrays`, `build_from_arrays`, `box_arrays`, `prism_arrays`, `extrude_faces`, `cut_hole`. No coredcc (DEC-027) |
| UberTopo | `U:topo/edit/editor_impl_positions.h` (new) | `Editor<C>::set_positions`, the bulk primitive (§3.5) |
| UberTopo | `U:dcc/complex_members.h` (new) | The live members (§3.3) |
| UberTopo | `U:dcc/complex_views.h` (new) | The view members (§3.4) |
| UberTopo | `U:dcc/complex_make.h` (new) | `create`, `make`, `box`, `prism` |
| UberTopo | `U:dcc/complex_positions.h` (new) | `setPositions` |
| UberTopo | `U:dcc/complex_columns.h` (new) | `listColumns`, `addColumn`, `setColumn` |
| UberTopo | `U:dcc/complex_ops.h` (new) | `extrude`, `cutHole` |
| UberTopo | `U:dcc/ts/` (new): `topology.ts`, `source.ts`, `pick.ts`, `keys.ts`, `index.ts` | The views and iterators in TS (§3.4) |
| coredcc | `C:bind/foreign_object.{h,cc}`, `C:bind/ts/object.ts` | `save` and `load` slots for script object types (§3.10) |
| coredcc | `C:bind/foreign_object.cc`, `C:bind/foreign_transform.cc`, `C:bind/tool_facades.cc` | G30 (§3.10) |
| coredcc | `docs/script-hosts.md`, `C:bind/ts/index.ts` | The doc faults (§3.11) |
| forgedcc | `F:source/forgedcc/ts/` (new): `index.ts`, `geometry.ts`, `steps.ts`, `pick.ts` | forgedcc's TS library (§3.9) |
| forgedcc | `F:source/forgedcc/host/box.cc`, `host.cc`, `host.h` | The spike facades on `make`; `hostGate` |
| forgedcc | `F:tests/node/` | `gen_paths.ts`, new suites, `run.mjs` |

- **Sizes:** `U:topo/edit/editor.h` is 37.6 KB against UberTopo's 40 KB limit, so only the declaration of
  `set_positions` goes there. `U:dcc/complex_api.h` (21 KB), `U:dcc/edit_command.h` (31 KB) and
  `U:dcc/complex_block.h` (23.7 KB) get registration calls only. `U:tests/dcc/test_dcc_datapath.cc` (31.7 KB) and
  `dcc_rig.h` (34.9 KB) get nothing: every new test is a new file.
- **`ubertopo_ops` joins UberTopo's shared test library** (`UT_SHARED_MEMBERS`, `U:tests/CMakeLists.txt:43-46`), or
  `ut_test` refuses it.

### 3.2 Ids, keys and element inputs

- **An id on the wire is 16 bytes:** the key's 32 hex digits as bytes, in order (high word big-endian, then the low
  word). TS turns 16 bytes into a key with a hex table, and back. The C++ packs and unpacks explicitly; it never
  copies a `PersistentId`'s memory.
- **Many elements as an input:** each command that takes elements takes exactly one of:
  - `keys`: List of String, for a few elements, readable in a log;
  - `ids`: Bytes, 16 bytes an element, for many (from a view or an earlier output).
  - Neither or both: InvalidArgument. A malformed key or a byte count not a multiple of 16: InvalidArgument naming
    the index. An unknown id: NotFound naming the key. A repeated element: InvalidArgument naming the key.
- **One element as an input** is a Pointer, as `setOccupancy` does today, or a single `key`.
- **New ids:**
  - `make`: the root is `ident::derive(tag::GeneratorEmit, "ubertopo.complex.make", seed)`. Vertex `i` gets
    `derive_generator(root, "v", i)` and face `f` gets `derive_generator(root, "f", f)`. Edges get the Builder's
    default (`edge_id(va, vb)`), loops theirs.
  - `seed` defaults to the `name` asked for. Two complexes made from one seed have the same ids. That is harmless, as
    ids are unique per complex, and it is what makes a regeneration keep its keys.
  - Operators: §3.7.
- **Rows never leave a view** (report §11). Inputs, outputs, paths and kept values name elements by key or id.

### 3.3 Live reads: datapath members (G8)

Read-only members, added in `U:dcc/complex_members.h` and registered from `register_complex`.

| Struct | Member | Type | What |
|---|---|---|---|
| `ubertopo.Complex` | `edges` | collection of `ubertopo.Edge` | Found by key, as `faces` and `verts` are. `at(i)` is O(n), as theirs is |
| `ubertopo.Complex` | `origin` | Vec3 | The frame's origin, in the object's parent space (G23) |
| `ubertopo.Complex` | `version` | Int | `Complex::version()`: moves on every column change, undo included |
| `ubertopo.Vertex` | `key` | String | The vertex's key |
| `ubertopo.Vertex` | `edgeKeys` | List of String | The edges at the vertex, in disk order |
| `ubertopo.Face` | `key` | String | |
| `ubertopo.Face` | `loopSizes` | List of Int | Corners per loop: the outer loop first, then the holes |
| `ubertopo.Face` | `vertKeys` | List of String | Every loop's corners in loop order, concatenated in `loopSizes` order |
| `ubertopo.Face` | `edgeKeys` | List of String | Parallel to `vertKeys`: entry `i` is the edge from corner `i` to the next corner of its loop |
| `ubertopo.Edge` | `key` | String | |
| `ubertopo.Edge` | `vertKeys` | List of String | Two: the edge's own start and end (`.e.vs`) |
| `ubertopo.Edge` | `faceKeys` | List of String | One per coedge, in radial order. A face that uses the edge twice appears twice |

- **Positions stay where they are:** `verts[k].co` (local to the frame) and `faces[k].weight`.
- **Live reads are for a few elements.** Each element reached by key leaves an entry in the block's `items` map
  (G9). A walk over many elements uses a view.

### 3.4 Topology views and the TS iterators

**C++ side.** A nested struct `ubertopo.Topology`, reached as `<complex>.topology`. Every member is read-only.
Columns are Bytes, little-endian, in row order, with dead rows included. Each column is its own member, so a walk
loads only what it reads, and each value stays under the 64 MiB cap of one Bytes value.

| Member | Bytes a row | From |
|---|---|---|
| `version` (Int) | | `Complex::version()` |
| `vertRows`, `edgeRows`, `coedgeRows`, `loopRows`, `faceRows` (Int) | | each domain's row count, dead rows included |
| `vertLive`, `edgeLive`, `coedgeLive`, `loopLive`, `faceLive` | 1 | `.live` |
| `vertEdge` | 4 | `.v.e` |
| `vertPositions` | 24 | `pos` (f64x3) |
| `vertIds`, `edgeIds`, `loopIds`, `faceIds` | 16 | `.id`, packed as in §3.2 |
| `edgeVerts` | 8 | `.e.vs` |
| `edgeDisk` | 16 | `.e.disk` (U32x4; `disk_edge(p) = p >> 1`, `disk_slot(p) = p & 1`) |
| `edgeCoedge` | 4 | `.e.c` |
| `coedgeEdge`, `coedgeVert`, `coedgeLoop`, `coedgeNext`, `coedgePrev`, `coedgeRadialNext`, `coedgeRadialPrev` | 4 each | `.c.e`, `.c.v`, `.c.l`, `.c.next`, `.c.prev`, `.c.radial_next`, `.c.radial_prev` |
| `coedgeFlags` | 1 | `.c.flags` (`coedge_flags::Sense = 1`) |
| `loopCoedge`, `loopFace`, `loopNext`, `loopSize` | 4 each | `.l.c`, `.l.f`, `.l.next`, `.l.size` |
| `faceLoop`, `faceRegion`, `faceShell` | 4 each | `.f.l`, `.f.region`, `.f.shell` |
| `faceFlags` | 1 | `.f.flags` |
| `faceShellNext` | 8 | both sides' `.fs.shell_next` |
| `values` | collection of Bytes, keyed `"<domain>:<column>"` | a dynamic column's values (§3.6) |

- **A column over 64 MiB is refused** with a message that gives its size and the cap: about 2.79M vertices for
  `vertPositions`, 4.19M elements for ids, and 16.7M rows for a 4-byte column. A range read comes later if needed
  (§7 D9).
- **The column names come from `U:topo/schema.h`.** One template, `view_column<Grp, Slot>`, writes every member.
- **If a Bytes member doesn't work end to end** (claim 11), the fallback is one NoUndo command,
  `ubertopo.complex.readView(block, columns: List of String) -> version, columns: List of Bytes`. The TS interface
  doesn't change.

**TS side**, in `U:dcc/ts/`:
- **`source.ts`:** the seam between the iterators and the storage. `DatapathSource` implements it with `cdcc.get`
  on `<block>.topology.*`. A later zero-copy source would implement the same interface.

  ```ts
  export interface TopologySource {
    /** The complex's version now: one call. */
    currentVersion(): number
    /** One column at the view's version, as bytes. Throws StaleView if the complex has moved on. */
    column(name: ColumnName): Uint8Array
  }
  ```
- **`topology.ts`:** `class Topology`, made at one version.
  - `faces()`, `verts()`, `edges()` iterate the live rows.
  - Handles: `FaceView` (`key()`, `loops()`, `verts()`, `edges()`, `coedges()`), `LoopView` (`size`, `isOuter`,
    `coedges()`, `verts()`), `VertView` (`key()`, `position()`, `edges()`, `faces()`), `EdgeView` (`key()`,
    `verts()`, `faces()`, `coedges()`), and `CoedgeView` (`vert()`, `edge()`, `loop()`, `face()`, `next()`,
    `prev()`, `radialNext()`, `sense`).
  - A handle holds its view and a row. The row is not public.
  - The walks mirror those of `U:topo/complex.h` (`for_each_loop`, `for_each_coedge`, `for_each_radial`,
    `for_each_disk_edge`, `end_vert` through the sense flag).
  - Columns are loaded on first use. Each load first compares `currentVersion()` with the view's version and throws
    `StaleView` if they differ. Columns already loaded stay usable: the view is a copy.
  - `isCurrent()` asks the version once.
- **`keys.ts`:** ids to keys and back, over a `Uint8Array`.
- **`pick.ts`:** `keyOfPick(view, pick)` maps a pick's `domain` (Point 0, Edge 1, Face 2,
  `C:scene/element_domain.h`) and `element` (a row of the complex, `U:dcc/complex_spatial.h`) to a key. It throws if
  the view isn't current.
- **Imports:** `coredcc-script` only, resolved by the bundler of whoever imports the module (forgedcc's `run.mjs`).

**forgedcc's cache** (`F:source/forgedcc/ts/geometry.ts`):
- `topology(ctx, block)` returns the block's cached view if it is current, or a new one.
- forgedcc's own edit helpers drop the edited block's view.
- A script that edits by `cdcc.run` directly gets a stale view, which throws on the next column load. It doesn't give
  wrong answers.

### 3.5 Bulk positions (G5, G7)

**The finding that shapes this:** `set_position` checks every face at the vertex itself, after writing the position
(`U:topo/edit/editor_impl_vertex_edge.h`, `set_position`):
- a zero-length edge refuses with `DegenerateLoop`;
- a face without a projection axis whose corners are no longer exactly planar refuses with `NonPlanarFace`;
- `resort_face_edges` can refuse too.

These are the primitive's own refusals, not validation, so `ValidateMode::OnCommit` doesn't relax them. A quad's
corners can't move one at a time, in any mode. The report's §10 and the deleted plan's claim 12 missed this.

**So UberTopo gets a bulk primitive:**

```cpp
/** Writes every position, then checks each face at any of the vertices once, as set_position checks one
 * vertex's faces: zero-length edges, planarity (or the projection, for a projected face), radial order.
 * All or nothing. One journal op (OpKind::SetPositions) and, outside a transaction, one undo step. */
EditCode set_positions(std::span<const VertRef> verts, std::span<const Point> positions);
```
- **Refusals:** BadArgument for spans of different lengths or a repeated vertex, DeadElement for a dead vertex, and
  the codes of `set_position`. The report names the first face that failed.
- **Caches:** marks the faces it changed, as `set_position` does.
- **Journal:** records the old positions. A redo runs it again with the recorded arguments.
- **Where:** `U:topo/edit/editor_impl_positions.h`, a new `OpKind` at the end of `U:topo/edit/edit_types.h`'s list,
  and the declaration in `editor.h` (about 1 KB, which leaves `editor.h` under 40 KB).

**The command:** `ubertopo.complex.setPositions`.

| Input | Type | Notes |
|---|---|---|
| `block` | Pointer to a complex | |
| `keys` or `ids` | §3.2 | the vertices |
| `positions` | Bytes | f64 little-endian, 3 per vertex, in the frame's space (as `co`) |
| `expectVersion` | Int, optional | refuse unless the complex is at this version |

- **Output:** `version`, the complex's version after the edit.
- **Refusals:**
  - InvalidArgument: a block that isn't a complex; a byte count that isn't 24 per vertex; a non-finite value.
  - FailedPrecondition: `expectVersion` doesn't match ("the complex moved on: version 12, expected 9").
  - FailedPrecondition: the block's editor has a transaction open (`depth() > 0`; a drag holds one). A nested
    commit only pops (`U:topo/edit/editor_impl_txn.h`), so the check would be skipped.
  - The editor's code otherwise, with the face's key in the message (§3.8).
- **Validation (O3):** `EditSession` gets `on_commit()`. It sets `ValidateMode::OnCommit` around the command's own
  outermost transaction and restores the block's mode (`Local`, from `ComplexBlock::hold`) after it. Every command
  in this plan that edits a complex uses it. For `setPositions` alone, one primitive, `Local` would check the same
  rows; the operators need `OnCommit`.
- **Rotations** go through the object's transform. A rotated planar face is rarely exactly planar in floating point,
  so it is refused unless the complex was made `projectable` (O11).

### 3.6 Columns (G10, and G11's reads)

| Command or member | Inputs | Outputs | Undo |
|---|---|---|---|
| `ubertopo.complex.listColumns` (NoUndo, like `listLayouts`) | `block` | `columns`: List of Struct `ubertopo.ColumnInfo {domain, name, type, size, builtin, writable}` | none |
| `ubertopo.complex.addColumn` | `block`, `domain`, `name`, `type`, `default` (Bytes, optional) | `added` (Bool) | its own step: `edit_columns` is a barrier transaction |
| `ubertopo.complex.setColumn` | `block`, `domain`, `name`, `keys` or `ids`, `values` (Bytes), `expectVersion` | `version` | one step, through `set_attr_bulk` |
| `<complex>.topology.values["<domain>:<name>"]` | | Bytes, in row order | read |

- **Domains:** `verts`, `edges`, `coedges`, `loops`, `faces`, `regions`.
- **Types:** litestl's value keys (`litestl/attr/type_key.h`): the first set is `f32`, `f64`, `i32`, `u32`,
  `f32x2`, `f32x3`, `f64x2`, `f64x3` and `bool` (§7 D2). Others are refused with the list.
- **`addColumn`:**
  - If the column exists with the same type, it is left out and `added` is false; nothing enters the history.
  - Refused (InvalidArgument): another type under that name, an unknown domain or type, a `default` of the wrong
    size, or a name that starts with `.` (topology) or names a builtin.
- **`setColumn`:** `set_attr_bulk` already refuses builtin, Topo and pool-ref columns, and a byte count that is not
  rows times the element size (`U:topo/edit/editor.h:256-271`).
  - It doesn't validate, and marks no cache.
  - `writable` in `listColumns` is false for those columns and for UberTopo's own families (`uv.`), which
    `setColumn` refuses too (§7 D3).
- **UVs are readable:** a layout's corners are the coedge column `uv.<layout>.coord` (`f32x2`) and its seams the
  edge column `uv.<layout>.seam` (`bool`) (`U:uv/layout.h:98-118`). So `values["coedges:uv.UVMap.coord"]` reads them.

### 3.7 Making a complex, and the operators

**`make`, from arrays (G1, G6, G24):**

| Input | Type | Default | Notes |
|---|---|---|---|
| `positions` | Bytes | required | f64 little-endian, 3 per vertex, relative to `origin` |
| `loops` | List of Int | required | vertex indices of every loop, concatenated |
| `loopSizes` | List of Int | required | corners per loop |
| `faceLoops` | List of Int | one loop each | loops per face: the outer loop, then its holes |
| `origin` | Vec3 | (0, 0, 0) | the frame's origin |
| `name` | String | `"Complex"` | |
| `seed` | String | `name` | §3.2 |
| `projectable` | Bool | false | `BuildPolicy::allow_projectable_faces` |
| `weld` | Bool | false | `weld_equal_positions` |
| `object` | Bool | true | also make an object |
| `parent`, `select`, `location` | as `newObject`'s | | `location` is a world target; it defaults to the origin |

- **Outputs:** `complex` (Pointer), `object` (Pointer, empty when `object` is false), `vertIds` and `faceIds` (Bytes,
  16 bytes each, in input order; after a weld, an input vertex gets the id of the vertex that survived).
- **Refusals (InvalidArgument):**
  - zero vertices or zero faces;
  - a byte count that isn't 24 per vertex, or a non-finite value;
  - `loopSizes` that don't add up to `loops`' length, or `faceLoops` that don't add up to the loop count;
  - an index out of range;
  - every Builder error, named by its `build_code_name` and the face's input index (`BuildReport` issues carry the
    face key, `U:topo/builder.h:68-125`).
- **What it makes:**
  - the Builder's complex, with the origin set;
  - its regions (`build_regions`);
  - the `weight` face column, which `faces[k].weight` needs;
  - a block flagged `FakeUser` (O12), which a duplicate keeps and `Root` would lose.

**How it is built, because of the order of redo.** A record redoes its sub-commands first, oldest first, and then the
command's own `redo` (`C:command/record.h`). A single command that made the block in its own exec and the object in
a sub-command would redo the object before the block exists. So:
- **`ubertopo.complex.create`** (Private) takes the arrays, builds the complex, makes the block, and holds it in a
  `CreatedBlocks` (`C:command/block_commands.h:42-51`): its `undo`, `redo` and `discard` are `CreatedBlocks`'.
- **`ubertopo.complex.make`** has a `redo` that does nothing. Its exec runs `create`, then `newObject` when `object`
  is set, both as sub-commands. Redo then makes the block before the object, and undo removes them in reverse.
- `make` needs a `redo` slot of its own because its subs have one (claim 3).

**Primitive solids (G2, O10).** The run part, in `U:ops/`:
- `struct MeshArrays { positions; loops; loop_sizes; face_loops; }`, the same arrays `make` takes.
- `MeshArrays box_arrays(double3 size)`: 8 corners, 6 quads, from the origin to `size`.
- `MeshArrays prism_arrays(int sides, double radius, double height)`: an n-gon prism, a cylinder for large `sides`.
  Its side quads are vertical, so their corners are exactly coplanar; the caps are flat at z = 0 and z = height.
- `bool build_from_arrays(Builder<C> &, const MeshArrays &, PersistentId root, BuildPolicy, BuildReport &)`, which
  `create` uses.

The commands `ubertopo.complex.box(size: Vec3, …)` and `ubertopo.complex.prism(sides: Int, radius, height, …)`
take `make`'s other inputs except the arrays. Each runs `create` with the operator's arrays, then `newObject`.
Their default seed is the name, as for `make`.

**Modeling operators (O2; the first set is the owner's choice, §7 D1).** Each is a plain function over `Editor<C>`
in `U:ops/`, with a thin command in `U:dcc/complex_ops.h` on the `EditCommand` pattern of `complex_occupancy.h`
(OnCommit, regions rebuilt when dirty).

| Command | Inputs | Outputs | What |
|---|---|---|---|
| `ubertopo.complex.extrude` | `block`, `keys` or `ids` (faces), `offset` (Vec3), `seed` (optional), `expectVersion` | `sideIds`, `capIds` (Bytes), `version` | Moves each face by `offset` and joins it to where it was with side quads. Adjacent selected faces move as one region |
| `ubertopo.complex.cutHole` | `block`, `key` (a face), `polygon` (Bytes, f64x3 a corner), `seed`, `expectVersion` | `loopId`, `version` | Adds a hole to the face. The polygon must lie in the face's plane and inside its outer loop, clear of other holes |

- **Planarity, for `extrude`:** an offset along an axis keeps the side quads exactly planar. Another offset is
  refused with `NonPlanarFace` unless the complex is `projectable` (claim 33). Tilted caps need `projectable` too.
- **Planarity, for `cutHole`:** the polygon's corners must be exactly coplanar with the face. A script gets that by
  its own rounding on axis-aligned faces (O11); otherwise the complex must be `projectable`.
- **Default seed (O13):** `content_hash(k)` before the edit, with the command's id. Undo restores the hash, so a
  re-run makes the same ids. It costs O(n) each run (claim 35; §7 D6).
- **New ids:** `derive_generator(root, "<role>", <input index>, …)`, with roles `side` and `cap` for extrude, and
  `hole` for cutHole.

**Needs that no coarse command meets** (O2). Each is a candidate UberTopo operator. Until it exists, C++ plugins
(strategy §10) are the intended answer, not the editor's primitives:
- splitting an edge or a face along a path, welding chosen vertices, joining loops;
- an opening through a wall (a hole in each face and the sides between them);
- inset, bevel, and offset of a face's outline;
- booleans, through UberTopo's `csg/`;
- writing UVs with their charts and pins kept consistent;
- moving vertices so that the faces stay planar (a "snap to plane", which O11 declined for now).

### 3.8 Errors (G19)

- An edit command's refusal names the `EditCode` and the element by key, for example
  "ubertopo.complex.setPositions: NonPlanarFace at face 3f2a…". The code stays FailedPrecondition, as
  `edit_status` gives today (`U:dcc/edit_command.h:51-60`).
- No structured error data (§7 D10).

### 3.9 forgedcc's TS library (G28) and its typing

- **Where:** `F:source/forgedcc/ts/`, imported as `forgedcc-script`.
  - `geometry.ts`: `makeComplex`, `box`, `prism`, `setPositions`, `addColumn`, `setColumn`, `readColumn`,
    `extrude`, `cutHole`, and the view cache. Each takes typed arrays, turns them into Bytes, and returns keys or
    `Uint8Array`s of ids.
  - `steps.ts`: `inOneStep` and `withInteractive` (§3.12).
  - `pick.ts`: `pickKey(ctx, x, y, opts)`: `cdcc.pick`, then UberTopo's `keyOfPick` on a current view, with no edit in
    between.
  - `index.ts`: exports, and re-exports UberTopo's `dcc/ts`.
- **Typing:** `F:tests/node/gen_paths.ts` (new) opens a host with its kits, runs coredcc's
  `generatePaths(apiCatalog(ctx))`, and writes `<out>/gen/forgedcc/paths.ts`. `run.mjs` bundles and runs it before
  `tsc`, as coredcc's `tests/wasm/run.mjs:107-110` does. The library imports those types only (`import type`).
- **`run.mjs` gains:** the gen step; aliases `forgedcc-script`, `forgedcc-gen` and `ubertopo-dcc`; and `--suites`,
  so that one ctest can run some suites.
- **Tests:** a second ctest, `forgedcc_script_geometry`, runs the new suites, so `forgedcc_smoke` stays within its
  300 s limit (`F:tests/CMakeLists.txt:6-14`). Both go through `forgedcc_add_test`.

### 3.10 coredcc: saving script object types (G27) and strict kits (G30)

**G27, the design:**
- **`ObjectTypeSpec` gains two optional slots:** `save(key): Uint8Array` and `load(bytes, version): key`, plus
  `version` (default 1). Both slots or neither, or the type is refused when it is defined.
- **`ForeignObjectProvider` gains `serialize`, `deserialize` and `duplicate`** when the slots are present, and the
  type's storage becomes Payload. Its payload holds:
  - the type's `version`;
  - the parent, through `BlockWriter::ref`;
  - flags and locks;
  - the transform's channels, read through `read`, and written back through `writeChannels` after `load`;
  - the script's bytes.
- **`duplicate`** calls `load(save(key))`, and the library remaps references as it does for any block.
- **A type without the slots** is still refused at save, with a message that names the type and the two slots.
  Today's message only says "these types neither serialize nor are Transient" (`C:lib/io/save.cc:288-334`).
- **A file loaded before the script's kit** is loaded has placeholders for those blocks (G32). Whether they become
  live when the type is registered later is claim 24.

**G30, the fix:** in `registerForeignObjectType`, `registerForeignTransformType` and `defineStrokeBrush`'s
registration, call `rt.kits().checkOwner(...)` for every registry the function adds to, before anything is
registered. A refusal outside a kit then leaves nothing behind, and the same id succeeds inside a kit
(`C:base/kit.h:293-296`; the checks at `C:api/struct.cc:156`, `C:lib/registry.cc:88`).

### 3.11 Doc faults (report §6)

| Where | Fault | Fix |
|---|---|---|
| coredcc `docs/script-hosts.md:321`, `C:bind/ts/index.ts:291` | "`cdcc.set` … is RerunSafe". On a complex it runs `ubertopo.complex.set`, which isn't | Say that a command without `redo` may use `cdcc.set` only on members whose set command is RerunSafe, and that a no-op `redo` lifts the limit |
| coredcc `docs/script-hosts.md:253` | Offers `invalidateData`, which isn't bound | Name `notifyChanged`, as `docs/embedding.md:805-806` does |
| coredcc `docs/script-hosts.md:365` | "coredcc's all have one" (`assign`) | Script object types and complexes have none |
| coredcc `C:bind/foreign_transform.h:56`, `C:bind/foreign_object.cc:238-239` | "A refused registration leaves nothing behind" | True after G30's fix; the comments stay |
| forgedcc `F:source/forgedcc/host/host.h:66-67` | "one undoable step", "The block is a root" | True after stage 3: one step, `FakeUser` |
| UberTopo `U:dcc/complex_api.h:349-351` | `register_complex`'s comment names four commands | List them all |

### 3.12 Undo grouping and safety (G17, G20, G21)

- **One undo step for several commands.** `inOneStep(ctx, label, body)` runs `body` inside a script command,
  `forgedcc.script.step`:
  - its `undo` and `redo` do nothing, because the record undoes and redoes its sub-commands;
  - having a `redo` lets its exec run commands that have one, such as every UberTopo edit and `cdcc.set` on a
    complex (claim 3);
  - it is defined once per context, in its own kit `forgedcc.script` (strict kits refuse it otherwise);
  - the body is held in a module variable for the exec. A re-run of the command (`rerunLast`) has no body and is
    refused with a message.
  - A throw from the body fails the command, and the executor undoes what its subs did (claim 41).
- **`hostGate` (G20)** at the top of every forgedcc facade that takes a `Host`: `Write` for `addBox`, `addBoxAt`,
  `addSolid` and `useFirstScene`; `Read` for `render`, `renderSheet` and `compareRenders`. A facade called from a
  model slot, such as a script object's `geometryFill`, is then refused as coredcc's own are.
- **The spike facades run `make` through `runUndoable`**, so they work inside a script command's exec too (as a
  sub-command), which G1 says they don't today (`C:command/executor.h:101-110`).
- **An interactive command left open (G21):** `withInteractive(ctx, invocation, body)` begins it, runs `body`, and
  commits. On a throw it cancels and throws again. `recover(ctx)` cancels whatever is open; the test suites call it
  after each case.

## 4. The stages

Each stage ends with something that builds and is tested. Tests compile in RelWithDebInfo only, and every forgedcc
test goes through `forgedcc_add_test` (`F:cmake/ForgedccTestPolicy.cmake`). At most 10 minutes of local tests an hour,
builds included: each stage names the narrow selection to run locally, and CI runs the rest.

### Stage 0: pins and the first build

- **Changes:** none in code. Configure and build forgedcc at UberTopo `bde3e51` (`UBERTOPO_COREDCC_TAG` `01aa33a`)
  and coredcc `9ce40e5`. litestl stays `818e036`.
- **Tests, locally:** what changed between `868c6cf` and `01aa33a` (`hostGate` and `geometryVersion`):
  - `ctest -R "test_bind_host_gate|test_bind_geometry|test_scene_geometry|testapp_napi"`;
  - forgedcc's `forgedcc_smoke`, `test_extract` and `test_read_mesh`.
- **Done when:**
  - the image builds with `native-clang`, and those tests pass;
  - forgedcc commits the gitlinks at those commits;
  - `docs/tasklist.md` gains a pin section for them and a row for this plan.

### Stage 1: live reads (UberTopo)

- **UberTopo:**
  - `U:dcc/complex_members.h` (new): §3.3's members, and the `ubertopo.Edge` struct;
  - `U:dcc/complex_api.h`: registration calls only.
- **Tests:** `U:tests/dcc/test_dcc_members.cc` (new, label `dcc`):
  - a box: each face's `vertKeys` are the Builder's ids in loop order, and `loopSizes` is `[4]`;
  - a face with a hole: `loopSizes` is `[4, 4]`, and `edgeKeys` parallels `vertKeys`;
  - 12 edges, each with 2 `vertKeys` and 2 `faceKeys`; 3 `edgeKeys` at each vertex;
  - an edge shared by 3 faces: `faceKeys` has 3 entries, in radial order;
  - `faces[f.key]` finds `f`; an unknown key gives NotFound;
  - `origin` is the frame's; `version` moves after a `weight` write, after a `co` write, and after undo (claim 16).
- **forgedcc:** `smoke.test.ts` reads `faces[k].vertKeys` and `edges` by path.
- **Locally:** `ctest -R "test_dcc_members|test_dcc_datapath|forgedcc_smoke"`.
- **Done when:** those pass, the UberTopo branch is pushed (its push CI, including `gcc-dcc`, runs on its own), and
  forgedcc's gitlink moves.

### Stage 2: views, the iterators, and forgedcc's TS library

- **UberTopo:**
  - `U:dcc/complex_views.h` (new): `ubertopo.Topology` and §3.4's members (`values` comes in stage 5);
  - `U:dcc/ts/` (new): `source.ts`, `topology.ts`, `keys.ts`, `pick.ts`, `index.ts`.
- **forgedcc:**
  - `F:source/forgedcc/ts/` (new): `index.ts`, `geometry.ts` (the view cache only), `pick.ts`;
  - `F:tests/node/gen_paths.ts` (new); `run.mjs` (the gen step, aliases, `--suites`);
  - `F:tests/CMakeLists.txt`: the ctest `forgedcc_script_geometry`.
- **Tests:**
  - `U:tests/dcc/test_dcc_views.cc` (new): each member's bytes against the live columns, for a box and for a complex
    with dead rows (an edit that kills a face first); the row counts; the cap's refusal, with the cap passed in as a
    parameter so that a small complex reaches it.
  - `F:tests/node/topology.test.ts` (new suite), on complexes from `addSolid`:
    - a box: 6 faces of 4 vertices; V - E + F = 2;
    - every face's `verts()` and `edges()`, every edge's `faces()` and every vertex's `edges()` against stage 1's
      live members;
    - a face with a hole, and an edge with 3 faces;
    - a stale view: a `weight` write, then a column not yet loaded throws `StaleView`, and a loaded one still reads;
    - `pickKey` at a face's centre gives that face's key; at a corner, the vertex's;
    - the typed paths: a wrong path or input fails `tsc` (a `// @ts-expect-error` case);
    - times, printed: a view's load and a face-to-vertex walk on a 10,000-face grid.
- **Locally:** `ctest -R "test_dcc_views|forgedcc_script_geometry|forgedcc_smoke"`. The 100,000-face time is taken by
  hand once and written in the plan's outcome (report §11's estimate, claim 29).
- **Done when:** those pass, and the 100,000-face walk takes well under a second.

### Stage 3: making a complex

- **UberTopo:**
  - `U:ops/` (new): `mesh_arrays.{h,cc}` (`MeshArrays`, `build_from_arrays`), its CMake target, and its place in the
    shared test library;
  - `U:dcc/complex_make.h` (new): `create` and `make` (§3.7);
  - `U:dcc/complex_object.h`: `newObject` gains `location` (Vec3, optional, a world target; the origin by default,
    which is today's behaviour) (G22).
- **forgedcc:**
  - `F:source/forgedcc/host/box.cc`: `addBox`, `addBoxAt` and `addSolid` build `MeshArrays` and run `make` through
    `runUndoable`, with `seed` = the name. Their ids change (claim 27). The block is `FakeUser`, and the complex
    enters the history with its object;
  - `host.cc`, `host.h`: `hostGate` in every facade (§3.12); `host.h`'s doc comments;
  - `F:source/forgedcc/ts/geometry.ts`: `makeComplex`.
- **Tests:**
  - `U:tests/test_ops_arrays.cc` (new; no coredcc): arrays to a complex; each refusal; a face with a hole; weld.
  - `U:tests/dcc/test_dcc_make.cc` (new):
    - a box from arrays: counts, `vertIds` and `faceIds` in input order, `FakeUser` set and `Root` not;
    - undo removes the object and the complex; redo brings both back with the same keys and content hash;
    - undo, then another command: the record's discard frees the block;
    - each refusal (an out-of-range index, sizes that don't add up, a non-finite value, a non-planar quad,
      `HoleOrientation`), with nothing made;
    - `projectable` accepts the non-planar quad; `object` false makes no object;
    - `make` inside a parent with a no-op `redo` is one step, and its redo works;
    - a duplicate keeps `FakeUser`; a save and a load keep the keys;
    - `newObject(location=…)`: two objects of one complex in two places.
  - `F:tests/node/geometry.test.ts` (new suite): `makeComplex` from a `Float64Array` (and from a `subarray`, claim 9);
    undo and redo; a refusal's message names the face.
  - The users of the spike facades: run the affected selection below, and `forgedcc_render_dump write` then
    `compare` against `tests/data/render_dump` (the pictures should be byte for byte the same; claim 27).
- **Locally:** `ctest -R "test_ops_arrays|test_dcc_make|test_dcc_commands|forgedcc_smoke|forgedcc_script_geometry|forgedcc_host|test_extract|test_read_mesh|test_scene$"`,
  and the dump. The rest of the 29 files' tests go to CI.
- **Done when:** those pass and the dump compares equal.

### Stage 4: bulk positions

- **UberTopo:**
  - `U:topo/edit/editor_impl_positions.h` (new), the declaration in `editor.h`, `OpKind::SetPositions` in
    `edit_types.h`, and its redo case in the journal;
  - `U:dcc/edit_command.h`: `EditSession::on_commit()` (§3.5);
  - `U:dcc/complex_positions.h` (new): `setPositions`.
- **forgedcc:** `geometry.ts`: `setPositions(ctx, block, keysOrIds, positions: Float64Array)`, which drops the view.
- **Tests:**
  - `U:tests/test_edit_set_positions.cc` (new; no coredcc):
    - a box's top face's 4 corners move up together; `set_position` one at a time is refused (the finding of §3.5);
    - one corner off the plane is refused and nothing moved; a zero-length edge is refused;
    - a projected face accepts corners off its plane;
    - undo restores the content hash; redo matches it;
    - a repeated vertex and a dead vertex are refused.
  - `U:tests/dcc/test_dcc_positions.cc` (new): by `keys` and by `ids`; each refusal of §3.5; `expectVersion`; a
    refusal with a drag open; one undo step; the face's key in the message.
  - `U:tests/dcc/test_dcc_random.cc` (label `long`): random `setPositions` among its edits, on CI's full tier only
    (a commit with `[ci full]`).
  - `geometry.test.ts`: the top face up by 1 from a script, undo and redo, and the stale view.
- **Locally:** `ctest -R "test_edit_set_positions|test_edit_primitives|test_dcc_positions|test_dcc_guard|forgedcc_script_geometry"`.
  `test_dcc_guard` is the one Debug test: build it in Debug by name (CLAUDE.md, "Build and test").
- **Done when:** those pass and the `[ci full]` run is pushed.

### Stage 5: columns

- **UberTopo:** `U:dcc/complex_columns.h` (new): `listColumns`, `addColumn`, `setColumn`; `values` in
  `complex_views.h`.
- **forgedcc:** `geometry.ts`: `addColumn`, `setColumn`, `readColumn` (through the view).
- **Tests:**
  - `U:tests/dcc/test_dcc_columns.cc` (new): each type of the first set added, written by keys and by ids, read back
    through `values`; `addColumn` again with the same type adds nothing and enters no history; each refusal; the
    add's undo and the write's undo are separate steps; `uv.*` refused for writes; `version` moves after a write.
  - `geometry.test.ts`: a `f32` face column written from a `Float32Array`; after an unwrap, the UVs read through
    `values["coedges:uv.UVMap.coord"]`.
- **Locally:** `ctest -R "test_dcc_columns|test_edit_attr_bulk|test_edit_columns|forgedcc_script_geometry"`.
- **Done when:** those pass.

### Stage 6: operators

The first set is the owner's choice (§7 D1). This stage assumes `box`, `prism`, `extrude` and `cutHole`.

- **UberTopo:**
  - `U:ops/primitives.{h,cc}` (`box_arrays`, `prism_arrays`), `U:ops/extrude.{h,cc}`, `U:ops/hole.{h,cc}`;
  - `U:dcc/complex_make.h`: `box`, `prism`; `U:dcc/complex_ops.h` (new): `extrude`, `cutHole`.
- **forgedcc:** `geometry.ts`: `box`, `prism`, `extrude`, `cutHole`.
- **Tests:**
  - `U:tests/test_ops_primitives.cc`, `test_ops_extrude.cc`, `test_ops_hole.cc` (new; no coredcc): each result
    validates at `ValidateLevel::Global`; a prism of 3 and of 10,000 sides; extrude of one face and of two adjacent
    faces; extrude along a non-axis offset refused without `projectable`; a hole, two holes, and a hole that crosses
    the outline refused.
  - `U:tests/dcc/test_dcc_ops.cc` (new): each command's undo restores the content hash; a re-run under a parent with
    a no-op `redo` gives the same keys; the default seed differs between two extrudes of one face, so no
    `DuplicateId`; `expectVersion`.
  - `F:tests/node/house.test.ts` (new suite): a house from `box`, `extrude` and `cutHole` windows, in one step with
    `inOneStep` once stage 8 lands, and a picture when the GPU is there.
  - Times: `content_hash` on a 100,000-face complex, printed (§7 D6).
- **Locally:** `ctest -R "test_ops_|test_dcc_ops|forgedcc_script_geometry"`. Check the push tier's budget report;
  label `long` any test over its share.
- **Done when:** those pass, and the content hash's time is in the plan.

### Stage 7: coredcc: saving script object types, G30, the docs

- **coredcc** (branch `forgedcc/script-geometry`):
  - `C:bind/foreign_object.{h,cc}`, `C:bind/ts/object.ts`: §3.10's slots, provider and messages;
  - `C:bind/foreign_object.cc`, `C:bind/foreign_transform.cc`, `C:bind/tool_facades.cc`: G30;
  - `docs/script-hosts.md`, `C:bind/ts/index.ts`: §3.11.
- **UberTopo:** `U:dcc/complex_api.h`'s comment.
- **Tests:**
  - coredcc `tests/bind/test_bind_object_save.cc` (new, through `fake_host.h`, built in forgedcc's build): save and
    load with the slots; the channels, parent, flags and locks come back; a duplicate; the refusal without them names
    the slots.
  - coredcc `tests/bind/test_bind_strict_types.cc` (new): each of the three registrations refused outside a kit
    under strict kits, then accepted inside one.
  - coredcc `tests/wasm/object.test.ts`: the same cases from TS, for coredcc's CI. They can't run in forgedcc's
    build (they need the WASM test app).
  - `F:tests/node/object_save.test.ts` (new suite): a script object type defined in a kit, saved, loaded in a new
    document, and duplicated.
- **Locally:** `ctest -R "test_bind_object_save|test_bind_strict_types|test_bind_|forgedcc_script_geometry"`.
- **Done when:** those pass, and coredcc's CI has run on the branch once (§7 D12).

### Stage 8: undo grouping, interactive safety, the guide

- **forgedcc:**
  - `F:source/forgedcc/ts/steps.ts`: `inOneStep`, `withInteractive`, `recover`;
  - `docs/scripting-geometry.md` (new), listed in `docs/index.md`: making, editing, reading, views, picks, undo, and
    what to do when no command fits (a candidate operator, and later a plugin);
  - `CLAUDE.md`'s layout: `source/forgedcc/ts/`.
- **Tests:** `F:tests/node/steps.test.ts` (new suite):
  - `make`, `setPositions` and `cdcc.set` of a `weight` in one step: one undo takes all three back, and redo brings
    them back with the same keys;
  - a throw in the body leaves the document as it was;
  - a throw inside `withInteractive` leaves no command open; `rerunLast` on a step is refused;
  - `hostGate`: `addBox` from a script object's `geometryFill` is refused.
- **Locally:** `ctest -R "forgedcc_script_geometry|forgedcc_smoke"`. Then `node tools/s3.mjs native-clang-release
  --full`, as the pins moved, if the hour's budget allows; otherwise CI.
- **Done when:** those pass, the guide is written, and the tasklist row says built.

### Pins and branches

- **Branches:** every change in UberTopo and coredcc goes on their `forgedcc/script-geometry` branches, pushed as it
  goes, with no PRs. litestl gets a branch of that name only if it must change; none is expected. Its `io/` belongs
  to the coredcc session.
- **Once forgedcc pins a code commit on a branch, that branch is not rebased.** The coredcc branch was rebased once
  already, onto master `fc4d1f0`, while it held docs only.
- **forgedcc's gitlinks** move when a stage's build passes, and `docs/tasklist.md` records each pin.
- **`UBERTOPO_COREDCC_TAG` stays `01aa33a`.** UberTopo's new code needs nothing newer from coredcc, and its `gcc-dcc`
  CI clones coredcc at that tag. forgedcc's CMake check (the tag is an ancestor of `extern/coredcc`) holds.
- **The strategy is merged to coredcc master at the end of the task.** How the branches' code reaches UberTopo's and
  coredcc's masters is §7 D11.

## 5. Claims

Each claim says where it was checked. "Unverified" means it needs a build or a run.

1. **`set_position` refuses `NonPlanarFace`, `DegenerateLoop` and radial-order failures itself, in any validation
   mode.** It checks each face at the vertex after writing (`U:topo/edit/editor_impl_vertex_edge.h`, `set_position`).
   So `OnCommit` doesn't let a quad's corners move one at a time; the bulk primitive is needed. Read; not run.
2. **A record redoes its sub-commands first, oldest first, then the command's own `redo`; undo goes in reverse**
   (`C:command/record.h`). Read.
3. **Under a command without a `redo` slot, `runSub` allows only commands without one, or RerunSafe ones**
   (`C:command/command.h:194-218`; `C:command/executor.cc`, `checkRerun`; `C:bind/ts/index.ts:289-291`). Read.
4. **A command that makes blocks in its own exec needs a `redo` slot** (`C:command/executor.cc`, `checkExec`). Read.
5. **`CreatedBlocks` gives `add`, `undo`, `redo` and `discard`** (`C:command/block_commands.h:42-51`). Read.
6. **A duplicate keeps `FakeUser` and drops `Root`** (`C:lib/duplicate.h:19`; the deleted plan's test,
   `lib/duplicate.cc:161`). Read.
7. **The Builder wants exact planarity unless `allow_projectable_faces`, has `weld_equal_positions`, and names the
   face in each issue** (`U:topo/builder.h:22`, `:68-141`). Read.
8. **One Bytes value is at most 64 MiB, one list at most 2^24 items** (`C:props/value.h`). Read.
9. **A `Uint8Array` becomes Bytes in one call, and Bytes come back as a fresh `Uint8Array`** (`C:bind/ts/core.ts`,
   `valueBytesRead`). That a `subarray` keeps its offset is unverified.
10. **A list of numbers that mixes whole and fractional values goes one item a call** (`C:bind/ts/core.ts:440-460`,
    G14). So positions go as Bytes. Read.
11. **A read-only struct member of type Bytes works from C++ to `cdcc.get`.** Unverified: no such member exists today
    (`bytesProp` is used only in `C:bind/input_spec.cc`). The report's §10 assumes it. Fallback: §3.4's `readView`.
12. **`set_attr_bulk` refuses builtin, Topo and pool-ref columns, doesn't validate, marks no cache, and is one
    journal op** (`U:topo/edit/editor.h:256-271`). Read.
13. **`edit_columns` is a barrier transaction of its own and is refused inside one** (`U:topo/edit/editor.h:330-338`;
    UberTopo `CLAUDE.md`, "Changing columns is its own undo step"). So `addColumn` is its own command. Read.
14. **Column types are keyed by litestl's value keys** (`litestl/attr/type_key.h`; `bool` in
    `litestl/attr/bool_column.h:24`). Which of them `topo::register_column_types()` registers is unverified.
15. **A UV layout's corners are a coedge column of `float2`, its seams a `bool` edge column** (`U:uv/layout.h:98-118`).
    Read.
16. **`Complex::version()` moves on every column change** ("changes after any column mutation",
    `U:topo/complex.h:333-337`). It reads only `verts.group().version()`, so a face column's write moving it is
    unverified. Stage 1 tests it.
17. **`OnCommit` validates once, at the outermost commit; a nested commit only pops; a redo doesn't validate**
    (`U:topo/edit/editor.h:82-84`; `U:topo/edit/editor_impl_txn.h`). Read.
18. **A complex block's editor is held at `Local`** (`U:dcc/complex_block.h:320-326`, `hold`). Read.
19. **`hostGate` is in coredcc from `01aa33a`** (`C:bind/foreign_command.h:133-157`; `C:bind/facades.cc`), and
    forgedcc calls it nowhere (report G20). Read.
20. **`runUndoable` runs a sub-command inside an exec, and a top-level command otherwise**
    (`C:command/executor.h:101-110`). Read.
21. **Strict kits are checked by `api.add`, `blocks.add` and the command registry** (`C:api/struct.cc:156`,
    `C:lib/registry.cc:88`, `C:command/command.cc:153`), **and `registerForeignObjectType` registers its interface
    tables before those** (`C:bind/foreign_object.cc:286-345`). So G30 holds as the report says. Read; not run.
22. **Script object types are stored `Unspecified`, and a save refuses that storage** (`C:bind/foreign_object.cc`,
    the end of the registration; `C:lib/io/save.cc:288-334`). Read.
23. **`serialize` and `deserialize` are optional and come together; `deserialize` may run before other blocks have
    their data** (`C:lib/provider.h:58-62`). `ForeignObjectProvider` has neither, nor `duplicate` (searched
    `C:bind/foreign_object.cc`). Read.
24. **A block whose type isn't registered loads as a placeholder** (`C:lib/io/load.cc:125-129`, report G32). Whether
    the placeholder becomes live when the type is registered later is unverified.
25. **UberTopo's tests (its `dcc` ones included) and coredcc's native tests build in forgedcc's build**
    (`F:CMakeLists.txt:57-62`; UberTopo's `BUILD_TESTING`). coredcc's TS tests need its WASM test app and don't
    (coredcc `tests/wasm/CMakeLists.txt`). Read.
26. **UberTopo's CI runs on a push to any branch, `gcc-dcc` included, which clones coredcc at
    `UBERTOPO_COREDCC_TAG`; coredcc's CI runs only on master, PRs and `workflow_dispatch`** (each repository's
    `.github/workflows/ci.yml`). Read.
27. **No forgedcc test hard-codes a persistent id, and no render output reads one** (searched `F:tests` for 32-hex
    literals: only `node_modules`; searched `F:source/forgedcc/render` and `host` for `PersistentId`: only `box.cc`).
    So the spike facades' ids may change. That the dump stays byte for byte the same is unverified: stage 3 compares
    it.
28. **Keys are 32 lowercase hex digits, high word first** (`U:dcc/complex_block.h`, `id_key`). Read.
29. **A call from TS into C++ costs about 1.5 µs** (coredcc `docs/plans/2026-11-28-p6a-napi-addon.md:465`, report
    §11). So walks use views. The walk times are estimated; stage 2 measures them.
30. **The sizes of §3.1** (`wc -c` at `bde3e51`). Read.
31. **forgedcc's `run.mjs` only aliases `gen_paths.ts`; coredcc's `tests/wasm/run.mjs` bundles a script that writes
    `gen/paths.ts` before `tsc`** (`F:tests/node/run.mjs:28-30`, `:62-66`; coredcc `tests/wasm/run.mjs:107-110`).
    Read.
32. **A pick's `element` is a row of the complex, and its `domain` is Point 0, Edge 1, Face 2**
    (`U:dcc/complex_spatial.h`; `C:scene/element_domain.h`). Read; `U:tests/dcc/test_dcc_pick.cc` covers the rows.
33. **An extrude's side quads are exactly coplanar for an offset along an axis, and generally not otherwise.**
    Reasoned: along z, all four corners share the line through the edge's (x, y), whatever z rounds to. Unverified
    by a run.
34. **The editor's primitives can make a projected face**, which `extrude` and `cutHole` need on a `projectable`
    complex. Unverified: `set_position` keeps a face's projection (`fix_projection`), but whether a new face can get
    one wasn't checked.
35. **`content_hash` is O(n)** (`U:topo/io.h`). Read. Its time at 100,000 faces is unknown; stage 6 measures it.
36. **coredcc's pre-commit gate builds coredcc on its own** (coredcc `tools/gate.mjs`, its header), and the submodule
    checkout's own `extern/litestl` is not initialized (forgedcc `CLAUDE.md`, "Layout"). So the gate can't run in
    forgedcc's checkout. Unverified by a run.
37. **A new UberTopo library must join the shared test library** (`U:tests/CMakeLists.txt:43-46`). Read.
38. **`newObject` runs `core.object.new` with `location` = the frame origin, and that `location` is a world target**
    (`U:dcc/complex_object.h`; the deleted plan's test, `C:scene/membership_commands.cc:693-731`). Read.
39. **Deleting a complex cascades to its objects along their Strong `data` reference** (the deleted plan's test,
    `C:command/block_commands.h:17-26`). So a regeneration re-points `data` first. Read there, not here.
40. **An array of 2, 3, 4 or 16 numbers becomes a vector in `fromJs`** (`C:bind/ts/core.ts`). So every bulk input is
    Bytes, never a plain array that could be read as a vector. Read.
41. **A script command whose exec throws has its sub-commands undone** before the throw reaches the caller.
    Unverified; stage 8 tests it.
42. **A script command may have `undo` and `redo` that do nothing, and `cdcc.run` in its exec is a sub-command**
    (`C:bind/ts/index.ts:280-310`; `C:bind/ts/run.ts:66-68`). Read.
43. **A script can define a kit of its own with `defineKit` while forgedcc's host is strict**
    (`C:bind/ts/kit.ts:75`). Read; that `forgedcc.script` loads beside the native kits is unverified.

## 6. Edge cases

- **Holes:** `faceLoops` gives a face its holes. A hole wound like its outer loop is refused (`HoleOrientation`).
- **An edge with three or more faces:** `faceKeys` and `EdgeView.faces()` follow the radial order. A face that uses
  an edge twice appears twice.
- **Dead and reused rows:** a view keeps dead rows with `live` 0. A killed element's row may be reused, and
  `compact` renumbers rows, so a row means nothing outside its view.
- **A stale view** throws on its next column load. The columns it holds still read the old version.
- **A pick, then an edit, then the key:** the pick's row is in the old complex, so `keyOfPick` would misname it.
  `pickKey` picks and reads the key with no edit between. A script that picks by itself must do the same.
- **Whole-number positions** would become an Int list if sent as a list (G14). Bytes avoid it.
- **Frames:** positions are local to `origin`. `newObject`'s `location` is a world target, so with a parent the object
  is placed in world space. `origin` lets a script that writes `data` by itself correct the place (G23).
- **A weld:** `vertIds` gives each input vertex the id of the one that survived.
- **A repeated vertex in `setPositions`** is refused, not "last wins".
- **A rotation by positions** is refused unless the complex is `projectable`. Use the object's transform.
- **An edit while a drag is open** (`depth() > 0`) is refused with FailedPrecondition.
- **Over the cap:** a `make` with more than about 2.79M vertices, and a view column over 64 MiB, are refused with
  their sizes.
- **Two `make`s with one seed** give two complexes with the same ids. That is intended (§3.2).
- **An empty `make`** (no vertices or no faces) is refused.
- **Re-running an operator after undo** gives the same ids, as the content hash is restored. Two extrudes in a row of
  one face get different ids, as the hash differs.
- **A script command without `redo`** that calls `cdcc.set` on a complex is refused (G17). `inOneStep` has a `redo`.
- **A throw inside `inOneStep`** leaves the document as it was (claim 41). A throw while an interactive command is
  open leaves it open unless `withInteractive` or `recover` cancels it.
- **`rerunLast` on a step** is refused: the body is gone.
- **A save during a drag** is refused as Busy (`U:dcc/complex_block.h:390`). Unchanged.
- **A document saved with a script object type and loaded without the kit:** placeholders (claim 24).
- **A script object type without `save` and `load`:** a save of a document holding one is still refused, naming the
  type and the slots.
- **Regenerating a complex:** re-point the objects' `data` to the new complex before deleting the old one (claim 39).
- **Many live reads** grow the block's `items` map (G9). Walks use views.
- **Versions** are Ints in TS numbers, exact up to 2^53.
- **`uv.*` columns** are readable and refused for writes (§7 D3).
- **Only `double` coordinates** are registered (G29). `make` builds `Complex<double>`.

## 7. Decisions for the owner

| # | Question | Recommendation |
|---|---|---|
| D1 | The first operator set | `box`, `prism`, `extrude` and `cutHole`. The rest of §3.7's list are candidate operators; until then C++ plugins are the intended answer |
| D2 | Column types for `addColumn` | `f32`, `f64`, `i32`, `u32`, `f32x2`, `f32x3`, `f64x2`, `f64x3`, `bool` |
| D3 | May `setColumn` write UberTopo's own families (`uv.*`)? | No: read only. Writing UVs is a candidate operator that keeps charts and pins consistent |
| D4 | G27: `save` and `load` slots, with coredcc saving parent, flags, locks and channels itself | Yes. A type without them stays refused at save, with a message that names the slots |
| D5 | The spike facades `addBox`, `addBoxAt`, `addSolid` (29 test files) | Keep them as wrappers over `make` now; retire them in one sweep later |
| D6 | The operators' default seed costs O(n) (the content hash) | Build it as decided (O13) and measure in stage 6. If it takes more than about 5 ms at 100,000 faces, use a counter in the complex's Global group instead: undo restores it, so a re-run gives the same ids, at O(1) |
| D7 | `make`'s `positions` as Bytes only, or also a Float list | Bytes only; forgedcc's TS takes typed arrays and converts |
| D8 | `expectVersion` on every edit command | Yes, optional |
| D9 | View columns over 64 MiB | Refuse now; add a row range to the members when a model needs it |
| D10 | Error detail (report §7, #12) | The message names the `EditCode` and the element's key; no structured data yet |
| D11 | How the branches' code reaches UberTopo's and coredcc's masters | With the strategy, at the end of the task, after the owner's review: a PR in each, or a fast-forward if the owner prefers. forgedcc then pins master commits |
| D12 | coredcc's pre-commit gate can't run in forgedcc's checkout (claim 36) | For coredcc code commits: the affected coredcc tests in forgedcc's build, and one coredcc CI run by `workflow_dispatch` on the branch at the end of stage 7 |
| D13 | forgedcc's `CLAUDE.md` says never to change other projects through the submodule checkouts | Add the exception for this task's `forgedcc/script-geometry` branches, with its end date |
| D14 | Pick to key needs no edit between pick and key | Accept it (`pickKey` does both). A version on coredcc's pick result would remove it, but it is coredcc work |

## 8. Pressure test record

(empty: to be filled by the pressure test)
