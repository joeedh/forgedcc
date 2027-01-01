# UberTopo geometry editable by script: the implementation plan

**Done** (2026-12-23): every stage built, and the branches merged to UberTopo's and coredcc's masters after the owner's
review (§9, "The merge"). Draft 2, pressure-tested once (2026-12-22); approved by the owner, with every decision of §7
as recommended (2026-12-23). Written from reading code only. §8 records the pressure test of draft 1 and what changed.

- **Inputs:**
  - the report [`docs/research/2026-12-22-script-geometry-api-gaps.md`](../research/2026-12-22-script-geometry-api-gaps.md)
    ("the report"), its gaps G1 to G32, the owner's answers in §7, and §9 to §11;
  - the strategy, coredcc `docs/plans/2026-12-01-dcc-host-integration-strategy.md`: §7 (UberTopo needs no bindings of
    its own so far, and may get a TS binding API if one becomes necessary), §8 "Geometry from script objects", §10
    "C++ plugins (before the window)", and §14's record that this task crosses forgedcc, UberTopo and coredcc as one
    piece of work (coredcc `fc4d1f0`);
  - the deleted coredcc plan (`eb3656f`), for its owner answers and its pressure test (§10 there).
- **Checkouts read:** UberTopo `bde3e51` (branch `forgedcc/script-geometry`), coredcc `9ce40e5` (branch
  `forgedcc/script-geometry`, on coredcc master `fc4d1f0`), litestl `818e036`. forgedcc's committed gitlinks are
  still UberTopo `8780c56` and coredcc `868c6cf`.
- **Notation** for paths in this plan: `U:` stands for UberTopo `source/ubertopo/`, `C:` for coredcc
  `source/coredcc/`, `L:` for litestl and `F:` for forgedcc. A key is an element's persistent id as 32 lowercase hex digits, high word first
  (`U:dcc/complex_block.h:181-190`, `id_key`).

## 1. Goal and scope

**Goal:** a script running in forgedcc can make an UberTopo complex, edit it with coarse commands, read it, and pick
into it. Every edit is undoable, and the document saves and loads. Agents model buildings and terrain this way.

**In scope:**
- **Making a complex:**
  - one undoable command from arrays (`ubertopo.complex.make`);
  - the first primitive solids, `box` and `prism`, as UberTopo operators with commands;
  - the spike facades `addBox`, `addBoxAt` and `addSolid` rebuilt on `make`, keeping their ids.
- **Editing:**
  - bulk positions (`setPositions`), checked once at commit;
  - attribute columns: list, add, read and write;
  - a first set of modeling operators, `extrude` and `cutHole` (the owner's choice, §7 D1).
- **Reading:**
  - a few elements live, by key, through new datapath members (G8);
  - many elements through copied topology views, walked by TS iterators in UberTopo's `dcc/ts/` (report §11);
  - pick to key (G15).
- **Undo and safety:** several commands as one undo step from a script, through coredcc's undo groups bound for TS
  (G17); `hostGate` in forgedcc's facades (G20); an interactive command left open by a throw (G21).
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
- **The other gaps:** G11's UV writes (UVs are readable, §3.6), G12 `readGeometry`, G16 other spatial queries, G18
  snapshot undo for complexes, G25 render changes, G29 other coordinate types, G31 element tools, G32 the kit version
  check on load.
- **Writing columns of coedges, loops and regions,** which have no lookup by key (§3.6).
- **Saving script transform types, stroke brushes and node types.** G27 is about object types only.
- This plan does not cover **WASM**, because UberTopo builds only as native code (DEC-005).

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
| O10 | This task crosses forgedcc, UberTopo and coredcc as one piece of work, for this session | 2026-12-22 | strategy §14 (coredcc `fc4d1f0`) |
| O11 | UberTopo owns primitive commands such as box and cylinder | before 2026-12-22 | deleted plan §9 |
| O12 | Faces are not snapped to a plane: `projectable` and the script's own rounding are enough | before 2026-12-22 | deleted plan §9 |
| O13 | A script-made complex is kept with `FakeUser`, not `Root` | before 2026-12-22 | deleted plan §9 |
| O14 | A batch's default seed is the complex's content hash and the op's index | before 2026-12-22 | deleted plan §9 |

- **O14 here:** there are no batches. Single commands can derive new ids from their inputs' ids, which costs O(k),
  where the content hash costs O(n). D6 asks the owner to accept that.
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
| UberTopo | `U:dcc/complex_columns.h` (new) | `listColumns`, `addColumn`, `setColumn`, `readColumn` |
| UberTopo | `U:dcc/complex_ops.h` (new) | `extrude`, `cutHole` |
| UberTopo | `U:dcc/complex_api.h` | Registration calls, and an Edges case in `live_in`, `nth_live` and `id_at` (`:106-133`), which today treat every group but Faces as Verts |
| UberTopo | `U:dcc/ts/` (new): `topology.ts`, `source.ts`, `pick.ts`, `keys.ts`, `index.ts` | The views and iterators in TS (§3.4) |
| coredcc | `C:bind/` (group facades), `C:bind/ts/run.ts` | `beginGroup`, `endGroup` and `rewindGroup` for TS, and `cdcc.undoGroup` (§3.12) |
| coredcc | `C:bind/foreign_object.{h,cc}`, `C:bind/ts/object.ts` | `save` and `load` slots for script object types (§3.10) |
| coredcc | `C:bind/foreign_object.cc`, `C:bind/foreign_transform.cc`, `C:bind/tool_facades.cc` | G30 (§3.10) |
| coredcc | `docs/script-hosts.md`, `C:bind/ts/index.ts` | The doc faults (§3.11) |
| forgedcc | `F:source/forgedcc/ts/` (new): `index.ts`, `geometry.ts`, `steps.ts`, `pick.ts` | forgedcc's TS library (§3.9) |
| forgedcc | `F:source/forgedcc/host/box.cc`, `host.cc`, `host.h` | The spike facades on `make`; `hostGate` |
| forgedcc | `F:tests/node/` | `gen_paths.ts`, new suites, `run.mjs` |

- **Sizes:** `U:topo/edit/editor.h` is 37.6 KB against UberTopo's 40 KB limit, so only the declaration of
  `set_positions` goes there. `U:dcc/complex_api.h` (21 KB), `U:dcc/edit_command.h` (31 KB) and
  `U:dcc/complex_block.h` (23.7 KB) get small changes only. `U:tests/dcc/test_dcc_datapath.cc` (31.7 KB) and
  `dcc_rig.h` (34.9 KB) get nothing: every new test is a new file.
- **`ubertopo_ops` joins UberTopo's shared test library** (`UT_SHARED_MEMBERS`, `U:tests/CMakeLists.txt:43-49`), or
  `ut_test` refuses it.
- **UberTopo has no TS check of its own** (no `package.json` or `.ts` outside litestl). `U:dcc/ts/` is type-checked
  and run only by forgedcc's `run.mjs`, so UberTopo's CI never sees it (§7 D17).

### 3.2 Ids, keys and element inputs

- **An id on the wire is 16 bytes:** the high word big-endian, then the low word big-endian. The 16 bytes are then
  the key's 32 hex digits, in order. TS turns them into a key with a hex table, and back. The C++ packs and unpacks
  explicitly; it never copies a `PersistentId`'s memory.
- **Elements as an input:** each command that takes elements takes exactly one of:
  - `keys`: List of String, for a few elements, readable in a log;
  - `ids`: Bytes, 16 bytes an element, for many (from a view or an earlier output).
  - Only vertices, edges and faces can be named this way. `find_id` serves those three only
    (`U:topo/edit/editor.h:364-370`); coedges have no `.id` (`U:topo/schema.h:159-169`), and loops and regions have no
    lookup.
- **Refusals for element inputs:**
  - neither or both of `keys` and `ids`, a malformed key, or a byte count not a multiple of 16: InvalidArgument
    naming the index;
  - the same element twice: InvalidArgument naming the key;
  - an id no live element holds: NotFound naming the key;
  - an id two elements hold (an invalid complex): the refusal the path lookup gives for an ambiguous key
    (`U:dcc/complex_api.h:151-153`).
- **One element as an input** is a single `key`, or a Pointer as `setOccupancy` takes today.
- **Ids decide rows.** The Builder fills each domain in sorted-id order, and an edge runs from its smaller vertex id
  to its larger (`U:topo/builder.h:8-16`). So the same arrays with other ids give other rows and other edge
  directions. That is why the spike facades pass their old ids (§3.7).
- **New ids for `make`:**
  - the root is `ident::derive(tag::GeneratorEmit, "ubertopo.complex.make", seed)`;
  - vertex `i` gets `derive_generator(root, "v", uint32_t(i))` and face `f` gets `derive_generator(root, "f",
    uint32_t(f))`. The index is always `uint32_t`, as `int`, `uint32_t` and `size_t` hash differently
    (`U:ident/id.h`);
  - edges get the Builder's default (`edge_id(va, vb)`), and loops theirs;
  - `seed` defaults to the `name` asked for. Two complexes made from one seed have the same ids. The repeated ids
    are harmless, as ids only have to be unique within one complex. The same seed also makes a regeneration keep its keys;
  - `vertIds` and `faceIds` inputs give ids explicitly instead (§3.7).
- **New ids for the operators:** §3.7.
- **Rows never leave a view** (report §11). Inputs, outputs, paths and kept values name elements by key or id.

### 3.3 Live reads: datapath members (G8)

Read-only members, added in `U:dcc/complex_members.h` and registered from `register_complex`.

| Struct | Member | Type | What |
|---|---|---|---|
| `ubertopo.Complex` | `edges` | collection of `ubertopo.Edge` | Found by key, as `faces` and `verts` are. `at(i)` is O(n), as theirs is. Needs the Edges case in `complex_api.h`'s helpers (§3.1) |
| `ubertopo.Complex` | `origin` | Vec3 | The frame's origin. Positions are relative to it, and `newObject` puts an object there by default. It is not any one object's place: several objects may share a complex (G23) |
| `ubertopo.Complex` | `version` | Int | `Complex::version()` (§3.4, "Versions") |
| `ubertopo.Complex` | `name` | String | The block's name. Added in stage 1: a script that holds only a Ref (from a pick, or `scene.objects[i].data`) needs it to reach `complexes["<name>"]` (claim 55 broke) |
| `ubertopo.Vertex` | `key` | String | The vertex's key |
| `ubertopo.Vertex` | `edgeKeys` | List of String | The edges at the vertex, in disk order |
| `ubertopo.Face` | `key` | String | |
| `ubertopo.Face` | `loopSizes` | List of Int | Corners per loop: the outer loop first, then the holes in stored order. Storage doesn't keep the outer loop first (the Builder stores loops as given), so the member finds it from the geometry, as the editor does (`geom::outer_loop_proj` on the face's projection) |
| `ubertopo.Face` | `vertKeys` | List of String | Every loop's corners in loop order, concatenated in `loopSizes` order |
| `ubertopo.Face` | `edgeKeys` | List of String | Parallel to `vertKeys`: entry `i` is the edge from corner `i` to the next corner of its loop |
| `ubertopo.Edge` | `key` | String | |
| `ubertopo.Edge` | `vertKeys` | List of String | Two: the edge's own start and end (`.e.vs`) |
| `ubertopo.Edge` | `faceKeys` | List of String | One per coedge, in radial order. A face that uses the edge twice appears twice |

- **Positions and weights stay where they are:** `verts[k].co` (relative to the origin) and `faces[k].weight`.
- **Live reads are for a few elements.** Each element reached by key leaves an entry in the block's `items` map
  (G9). A walk over many elements uses a view.

### 3.4 Topology views and the TS iterators

**C++ side.** A nested struct `ubertopo.Topology`, reached as `<complex>.topology`. Every member is read-only.
Columns are Bytes, little-endian, in row order, with dead rows included. Each column is its own member, so a walk
loads only what it reads.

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
| `faceLoop` | 4 | `.f.l`, the first stored loop |
| `faceOuterLoop` | 4 | the outer loop, found from the geometry as `loopSizes` finds it; NONE for a dead face. Added in stage 2 |
| `faceRegion`, `faceShell` | 8 each | both sides' `.f.region`, `.f.shell` (Link2) |
| `faceFlags` | 1 | `.f.flags` |
| `faceShellNext` | 8 | both sides' `.fs.shell_next` |

- **The 64 MiB cap of one Bytes value:**
  - A getter returns a value only. It can't return a Status, and only an Optional member may give Undefined
    (`C:api/struct.h:28-31`). `PropValue::ofBytes` past the cap aborts the process; `makeBytes` returns OutOfRange
    (`C:props/value_compound.cc:211-233`).
  - So every column member is Optional. Its getter uses `makeBytes`, and gives Undefined when the column is over the
    cap. No C++ in this plan calls `ofBytes` on a size it hasn't checked.
  - The TS source computes each column's size from the row counts before reading it, and throws `ViewTooLarge`
    with the column, its size and the cap. That is about 2.79M vertices for `vertPositions`, 4.19M elements for ids,
    and 16.7M rows for a 4-byte column. A row range comes later if a model needs it (§7 D9).
- **The column names come from `U:topo/schema.h`.** One table in `U:dcc/complex_views.h` names each member, its
  domain, its bytes a row and the function that writes it; `topology_column(k, name, cap)` is what the members and
  the C++ tests read.
- **Bytes members:** struct fields of type Bytes exist (`C:testapp/host.cc:369`, coredcc
  `tests/api/scene_fixture.h:244`), but they are data fields, not getters. A getter-backed Optional Bytes member is
  claim 11. If it doesn't work end to end, the fallback is one NoUndo command,
  `ubertopo.complex.readView(block, columns: List of String, expectVersion) -> version, columns: List of Bytes`. The
  TS interface doesn't change.
- **Dynamic columns** (`weight`, UVs, a script's own) are read through `readColumn` (§3.6), not the view.
- **Versions:** `Complex::version()` is the largest of every group's stamp (`U:topo/complex.h:90-112`, `:333-337`).
  litestl gives every mutation a stamp newer than any issued before (`L:attr/group.h:194-198`). An ordinary undo
  writes the old rows back, which is a mutation, so it takes a new stamp: the version moves on and doesn't return.
  Only a barrier's undo (`edit_columns`) restores the stamps it saved, along with the content they belonged to. So two
  equal versions of one complex always mean equal content. A view at an older version becomes current again only
  after a barrier's undo, and is then right (stage 1's `test_barrier_undo`; corrected in stage 1, where draft 2 said
  any undo could).

**TS side**, in `U:dcc/ts/`:
- **`source.ts`:** the seam between the iterators and the storage. `DatapathSource` implements it with `cdcc.get`. A
  later zero-copy source would implement the same interface.

  ```ts
  export interface TopologySource {
    /** The complex's version now: one call. Throws ViewGone if the block no longer exists. */
    currentVersion(): number
    /** One column at the view's version, as bytes. Throws StaleView if the complex has moved on,
     * ViewTooLarge over the cap, ViewGone if the block is gone. */
    column(name: ColumnName): Uint8Array
  }
  ```
  - The source reads by `complexes["<name>"]`, since a datapath read can't start from a Ref's text (claim 55
    broke). It keeps the block's Ref text from its first read and checks it on each version read, so a rename, or a
    delete and a new complex of the same name, gives ViewGone rather than another block's columns.
  - A view keeps nothing alive: a deleted block gives ViewGone on the next read.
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
- **`pick.ts`:** `keyOfPick(view, pick)` maps a pick to a key, or undefined when the picked object's data isn't a
  complex. Its `domain` (Point 0, Edge 1, Face 2, `C:scene/element_domain.h`) gives a vertex, edge or face key; its
  `element` is a row of the complex (`U:dcc/complex_spatial.h:527`, `:539`, `:558`). It throws `StaleView` if the
  view isn't current.
- **Imports:** `coredcc-script` only, resolved by the bundler of whoever imports the module (forgedcc's `run.mjs`).

**forgedcc's cache** (`F:source/forgedcc/ts/geometry.ts`):
- `topology(ctx, block)` returns the block's cached view if it is current, or a new one.
- forgedcc's own edit helpers drop the edited block's view.
- A script that edits by `cdcc.run` directly gets a stale view, which throws on the next column load. It doesn't give
  wrong answers.

### 3.5 Bulk positions (G5, G7)

**The finding that shapes this:** `set_position` checks every face at the vertex itself, after writing the position
(`U:topo/edit/editor_impl_vertex_edge.h:114-134`):
- a zero-length edge refuses with `DegenerateLoop`;
- a face without a projection axis whose corners are no longer exactly planar refuses with `NonPlanarFace`;
- `resort_face_edges` can refuse too.

These are the primitive's own refusals, not validation, so `ValidateMode::OnCommit` doesn't relax them. A quad's
corners can't move one at a time, in any mode.

**`projectable` doesn't change that by itself.** A face that is planar gets no axis, even in a complex that allows
projectable faces (`U:topo/face_geom.h:127-191`, `classify_face`). A projected face that becomes planar loses its axis
(`U:topo/edit/editor_impl_cycles.h:246-261`, `fix_projection`). And `set_position` refuses a non-planar face without
an axis. So a rotation of a box made `projectable` is refused today, as in any other complex.

**So UberTopo gets a bulk primitive that classifies again:**

```cpp
/** Writes every position, then checks each face at any of the vertices once: zero-length edges first; then a face
 * without an axis that is no longer exactly planar is refused with NonPlanarFace, unless the complex allows
 * projectable faces, when classify_face gives it an axis as make_face does; then fix_projection and the radial
 * re-sort, as set_position. All or nothing. One journal op (OpKind::SetPositions) and, outside a transaction, one
 * undo step. */
EditCode set_positions(std::span<const VertRef> verts, std::span<const Point> positions);
```
- **Classifying again** uses `classify_face(view, skel, k_.allows_projectable(), axis, tris)` and sets the axis
  bits, as `make_face` does (`U:topo/edit/editor_impl_face.h:192-208`). As built (§9, stage 4), every face at the
  vertices is classified again, projected ones too, so the axis is the one a fresh build would give. A projectable complex records its opt-in
  (`U:topo/complex.h:86-92`). Validation's rule that a face is planar exactly when it has no axis still holds.
- **Refusals:** BadArgument for spans of different lengths or a repeated vertex, DeadElement for a dead vertex, and
  the codes above. The report names the first face that failed. Those faces exist before and after, so their keys
  are valid in a message.
- **Caches:** marks the faces it changed, as `set_position` does.
- **Journal:** records the old positions and the old face flags. A redo runs it again with the recorded arguments.
- **Where:** `U:topo/edit/editor_impl_positions.h`, a new `OpKind` at the end of `U:topo/edit/edit_types.h`'s list,
  and the declaration in `editor.h` (about 1 KB, which leaves `editor.h` under 40 KB).

The command that moves vertices is `ubertopo.complex.setPositions`.

| Input | Type | Notes |
|---|---|---|
| `block` | Pointer to a complex | |
| `keys` or `ids` | §3.2 | the vertices |
| `positions` | Bytes | f64 little-endian, 3 per vertex, relative to the origin (as `co`) |
| `expectVersion` | Int, optional | refuse unless the complex is at this version |

- **Output:** `version`, the complex's version after the edit.
- **Refusals:**
  - InvalidArgument: a block that isn't a complex; a byte count that isn't 24 per vertex; a non-finite value.
  - FailedPrecondition: `expectVersion` doesn't match ("the complex moved on: version 12, expected 9").
  - Busy, from the executor, while an interactive command such as a drag is open (`C:command/executor/executor.cc:448-455`).
  - FailedPrecondition, from `EditCommand`'s exec, if an editor transaction is open outside the executor
    (`U:dcc/edit_command.h:241-243`). Nothing new is needed for it.
  - The editor's code otherwise, with the face's key in the message (§3.8).
- **Validation (O3):** `EditSession` gets `on_commit()`. It sets `ValidateMode::OnCommit` around the command's own
  outermost transaction and restores the block's mode (`Local`, from `ComplexBlock::hold`,
  `U:dcc/complex_block.h:320-326`) after it. Every command in this plan that edits a complex uses it. For
  `setPositions` alone, one primitive, `Local` would check the same rows; the operators need `OnCommit`.
- **Rotations:** a rotation by positions is refused unless the complex was made `projectable`. Then the faces that
  rounding left non-planar become projected faces. To keep faces planar, rotate the object's transform instead.
  (A box's faces stay exactly planar under a rotation about a coordinate axis: each face's corners share two
  coordinates in pairs, or all share one. Rounding bends them only under a rotation about another axis.)

### 3.6 Columns (G10, and G11's reads)

| Command | Inputs | Outputs | Undo |
|---|---|---|---|
| `ubertopo.complex.listColumns` (NoUndo, like `listLayouts`) | `block` | parallel lists: `domains`, `names`, `types` (String), `sizes` (Int), `writable` (Bool), `layouts`, `roles` (String; a UV layout's decoded name and role, empty otherwise) | none |
| `ubertopo.complex.addColumn` | `block`, `domain`, `name`, `type`, `default` (Bytes, optional) | none | its own step: `edit_columns` is a barrier transaction |
| `ubertopo.complex.setColumn` | `block`, `domain`, `name`, `keys` or `ids`, `values` (Bytes), `expectVersion` | `version` | one step, through `set_attr_bulk` |
| `ubertopo.complex.readColumn` (NoUndo) | `block`, `domain`, `name`, optional `keys` or `ids`, `expectVersion` | `version`, `type`, `values` (Bytes: in row order with dead rows, or in input order when elements are given) | none |

- **Parallel lists, not a List of Struct,** because `listLayouts` already returns a List of String
  (`U:dcc/complex_layouts.h:274`) and struct outputs haven't been checked at coredcc `01aa33a`, which UberTopo's
  `gcc-dcc` CI builds against. forgedcc's TS zips them into objects.
- **Domains:** `verts`, `edges`, `faces` for every command. `readColumn` also takes `coedges`, `loops` and `regions`,
  whole columns only, in row order at the version it returns.
- **Types:** litestl's value keys. The first set is `f32`, `f64`, `i32`, `u32`, `f32x2`, `f32x3`, `f64x2`, `f64x3`
  and `bool` (§7 D2); all are registered (`L:attr/registry.cc:19-38`, through `U:topo/schema.cc:5-21`). Others are
  refused with the list.
- **`addColumn`:**
  - The executor records every run that isn't NoUndo (`C:command/executor/executor.cc:394-410`), so a run that
    changed nothing would still leave an undo step and clear the redo stack. So a column that already exists with
    that type is refused with AlreadyExists. forgedcc's `ensureColumn` treats AlreadyExists as "already there".
  - Refused (InvalidArgument): the name with another type ("exists as f64"), an unknown domain or type, a `default`
    of the wrong size, a name that starts with `.` (topology) or `uv.` (UberTopo's UV family), or a builtin's name.
- **`setColumn`:**
  - `set_attr_bulk` already refuses builtin, Topo and pool-ref columns, and a byte count that is not rows times the
    element size (`U:topo/edit/editor.h:256-271`). It doesn't validate, and marks no cache.
  - Also refused: `uv.*` columns (§7 D3), and a `bool` column given a byte other than 0 or 1 (litestl stores it as
    is, `L:attr/bool_column.h:28-37`).
  - forgedcc's `setColumn` checks that the typed array's element type matches the column's type from
    `listColumns`, as a `Float32Array` twice as long would pass the byte count for an `f64` column.
- **UVs are readable:** a layout's corners are the coedge column `uv.<layout>.coord` (`f32x2`) and its seams the edge
  column `uv.<layout>.seam` (`bool`) (`U:uv/layout.h:98-118`). Stored names are escaped ("UVMap.001" is
  `uv.UVMap%2E001.coord`, `U:uv/layout.h:16`). forgedcc's `uvCoords(ctx, block, layout)` finds the stored name
  through `listColumns`' decoded `layouts` and `roles`.

### 3.7 Making a complex, and the operators

**`make`, from arrays (G1, G6, G24):**

| Input | Type | Default | Notes |
|---|---|---|---|
| `positions` | Bytes | required | f64 little-endian, 3 per vertex, relative to `origin` |
| `loops` | Bytes | required | u32, the vertex indices of every loop, concatenated |
| `loopSizes` | Bytes | required | u32, corners per loop |
| `faceLoops` | Bytes | one loop each | u32, loops per face: the outer loop, then its holes |
| `vertIds`, `faceIds` | Bytes | derived from `seed` | 16 bytes an element, in input order. Each is optional on its own |
| `origin` | Vec3 | (0, 0, 0) | the frame's origin |
| `name` | String | `"Complex"` | |
| `seed` | String | `name` | §3.2 |
| `projectable` | Bool | false | `BuildPolicy::allow_projectable_faces` |
| `weld` | Bool | false | `weld_equal_positions` |
| `object` | Bool | true | also make an object |
| `returnIds` | Bool | true | give `vertIds` and `faceIds` as outputs |
| `parent`, `select`, `location` | as `newObject`'s | | `location` is a world target; it defaults to the origin |

- **Outputs:** `complex` (Pointer), `object` (Pointer, Undefined when `object` is false), `vertIds` and `faceIds` (when
  `returnIds`, else Undefined; Optional outputs, as an output left unset must be; in input order; after a weld, an input vertex gets the id of the vertex that survived), and
  `warnings` (List of String: the Builder's warnings, such as `RadialTie at edge <key>` for two faces exactly on top
  of each other, which don't stop the build, `U:topo/builder.h:18-20`).
- **Every array is Bytes,** so no input is a list of millions of values, and none goes item by item (G14).
- **Sizes are checked before anything is built,** and a refusal gives the counts. The limits, from the 64 MiB cap:
  about 2.79M vertices (`positions`), 16.7M corners in `loops` (5.59M triangles), and, with `returnIds`, 4.19M
  vertices or faces. A mesh with more faces than that passes `returnIds: false` and reads its ids from a view later.
  forgedcc's `makeComplex` checks the same sizes before converting, as the conversion's own refusal ("bytes of more
  than 64 MiB", `C:props/value_compound.cc:211-215`) gives none.
- **Refusals (InvalidArgument):**
  - zero vertices or zero faces;
  - a byte count that doesn't fit its element size, or a non-finite position;
  - `loopSizes` that don't add up to the corner count, or `faceLoops` that don't add up to the loop count;
  - an index out of range;
  - explicit ids of the wrong count, or a zero id;
  - every Builder error, by its `build_code_name`. It names the face's input index when `build_code_keys_face(code)`
    holds, and the vertex's for the codes that key a vertex (`U:topo/builder.h:96-101`); otherwise the code alone.
    Duplicate explicit face ids come back as `DuplicateFaceId`; a vertex id given twice with different positions as
    `VertexPositionMismatch`.
- **What it makes:**
  - the Builder's complex, with the origin set;
  - its regions (`build_regions`). A region error refuses the make, naming its code; region warnings join
    `warnings`. So two faces exactly on top of each other (a closed shell of no volume, `DegenerateShell`) are
    refused, though the Builder only warns of them (found in stage 3);
  - the `weight` face column, which `faces[k].weight` needs;
  - a block flagged `FakeUser` (O13), which a duplicate keeps and `Root` would lose.

**How it is built, because of the order of redo.** A record redoes its sub-commands first, oldest first, and then the
command's own `redo` (`C:command/record.h`). A single command that made the block in its own exec and the object in
a sub-command would redo the object before the block exists. So:
- **`ubertopo.complex.create`** (Private) takes the arrays, builds the complex, makes the block, and holds it in a
  `CreatedBlocks` (`C:command/block_commands.h:40-51`): its `undo`, `redo` and `discard` are `CreatedBlocks`'.
- **`ubertopo.complex.make`** has a `redo` that does nothing. Its exec runs `create`, then `newObject` when `object`
  is set, both as sub-commands. Redo then makes the block before the object, and undo removes them in reverse.
- **`make`, `box` and `prism` all need that no-op `redo`,** because their subs have a `redo` slot (claim 3).

**The spike facades keep their ids.** `addBox`, `addBoxAt` and `addSolid` derive ids as they do today (roots
`forgedcc.box` and `forgedcc.solid` with the name; `F:source/forgedcc/host/box.cc:68-122`) and pass them as
`vertIds` and `faceIds`. Their rows and edge directions are therefore unchanged. That matters: tests address their
vertices by index (`F:tests/render/test_read_mesh.cc:425` `verts[3]`, `F:tests/render/cut_view/test_cut_result.cc:392`,
`F:tests/render/cut_view/test_cut_rooms.cc:179`, `:226`). What changes: the block is `FakeUser`, the complex enters the
history with its object, and they run through `runUndoable`.

**Primitive solids (G2, O11).** The run part, in `U:ops/`:
- `struct MeshArrays { positions; loops; loop_sizes; face_loops; }`, the same arrays `make` takes.
- `MeshArrays box_arrays(double3 size)`: 8 corners, 6 quads, from the origin to `size`.
- `MeshArrays prism_arrays(int sides, double radius, double height)`: an n-gon prism, a cylinder for large `sides`.
  Its side quads are vertical, so their corners are exactly coplanar; the caps are flat at z = 0 and z = height.
- `bool build_from_arrays(Builder<C> &, const MeshArrays &, std::span<const PersistentId> vert_ids,
  std::span<const PersistentId> face_ids, BuildPolicy, BuildReport &)`, which `create` uses.

The commands `ubertopo.complex.box(size: Vec3, …)` and `ubertopo.complex.prism(sides: Int, radius, height, …)`
take `make`'s other inputs except the arrays and explicit ids. Each runs `create` with the operator's arrays, then
`newObject`. Their default seed is the name, as for `make`.

**Modeling operators (O2; the first set is the owner's choice, §7 D1).** Each is a plain function over `Editor<C>`
in `U:ops/`, with a thin command in `U:dcc/complex_ops.h` on the `EditCommand` pattern of `complex_occupancy.h`
(OnCommit, regions rebuilt when dirty).

| Command | Inputs | Outputs | What |
|---|---|---|---|
| `ubertopo.complex.extrude` | `block`, `keys` or `ids` (faces), `offset` (Vec3), `seed` (optional), `expectVersion` | `vertIds`, `sideIds` (Bytes), `version` | The faces move by `offset` and join where they were with side quads. Adjacent selected faces move as one region |
| `ubertopo.complex.cutHole` | `block`, `key` (a face), `polygon` (Bytes, f64x3 a corner, relative to the origin), `seed`, `expectVersion` | `vertIds`, `version` | Adds a hole to the face. The polygon must lie in the face's plane and inside its outer loop, clear of other holes |

- **`extrude`, in detail:**
  - Every vertex of the region gets a copy at its new place. The region's faces keep their ids and attribute values
    and move onto the copies; the old vertices stay with the faces around the region.
  - Each boundary edge of the region gets a side quad between the old edge and its copy.
  - The moved faces are made again (`kill_face`, then `make_face` with the same id and its values copied), so
    `make_face` classifies them (claim 58). In a `projectable` complex a moved face that rounding left non-planar
    gets an axis. Otherwise it is refused with `NonPlanarFace`, naming the input face.
  - Sides are exactly planar for an offset along an axis (claim 33). Another offset can leave them non-planar, with
    the same rule as the moved faces.
  - An offset parallel to a boundary edge makes a side with no area. It is refused before anything changes, naming
    the edge.
- **`cutHole`, in detail:** the editor names the hole's loop itself (`loop_id(face id, ordinal)`,
  `U:topo/edit/editor_impl_imprint.h:259`). The polygon's corners must be exactly coplanar with the face; a script gets
  that by its own rounding on axis-aligned faces (O12), and otherwise the complex must be `projectable`.
- **New ids (D6).** Each operator derives a root from its inputs, not from the whole complex:
  - `extrude`: root = `derive(GeneratorEmit, "ubertopo.complex.extrude", seed, H)`, where `H` hashes the input
    faces' sorted ids. A copy of vertex `v` gets `derive_generator(root, "v", v.hi, v.lo)`, and the side at boundary
    edge `e` gets `derive_generator(root, "side", e.hi, e.lo)`. Edges take the default `edge_id(va, vb)`.
  - `cutHole`: root = `derive(GeneratorEmit, "ubertopo.complex.cutHole", seed, face id, the hole's ordinal)`. Hole
    corner `i` gets `derive_generator(root, "hole", uint32_t(i))`.
  - `seed` defaults to "". A re-run after undo gives the same ids, because the inputs are the same. Extruding the same
    face again gives other ids, because its boundary vertices and edges are the first run's copies. A second hole in
    a face has another ordinal.
  - **A collision needs one seed on two commands whose regions share a vertex,** for example the same explicit seed
    on two faces that touch extruded one after the other. With the default it can't happen: the region's ids are in
    `H`. A collision is refused as `DuplicateId`, naming the input face.
  - This is O(k) in the input. The content hash (O14) would be O(n) each run (`U:topo/io.h:15`, `:73`).

**Needs that no coarse command meets** (O2). Each is a candidate UberTopo operator. Until it exists, C++ plugins
(strategy §10) are the intended answer, not the editor's primitives:
- splitting an edge or a face along a path, welding chosen vertices, joining loops;
- an opening through a wall (a hole in each face and the sides between them);
- inset, bevel, and offset of a face's outline;
- booleans, through UberTopo's `csg/`;
- writing UVs with their charts and pins kept consistent;
- writing columns of coedges, loops and regions;
- moving vertices so that the faces stay planar (a "snap to plane", which O12 declined for now).

### 3.8 Errors (G19)

- An edit command's refusal names the `EditCode` and an element that exists after the refusal:
  - an input element, by key: "ubertopo.complex.extrude: NonPlanarFace at the moved face 3f2a…";
  - a new element, by its role and what it came from: "the side at edge 91c0…", "hole corner 3".
- A rollback frees the rows of new elements, and `make_face`'s refusals carry no index
  (`U:topo/edit/editor_impl_face.h`), so a message never names a row or key of an element that was rolled back.
- The status code stays FailedPrecondition, as `edit_status` gives today (`U:dcc/edit_command.h:51-60`). No structured
  error data (§7 D10).

### 3.9 forgedcc's TS library (G28) and its typing

- **Where:** `F:source/forgedcc/ts/`, imported as `forgedcc-script`.
  - `geometry.ts`: `makeComplex`, `box`, `prism`, `setPositions`, `listColumns`, `ensureColumn`, `setColumn`,
    `readColumn`, `uvCoords`, `extrude`, `cutHole`, and the view cache. Each takes typed arrays (or plain arrays for
    small inputs), checks sizes, turns them into Bytes, and returns keys or `Uint8Array`s of ids.
  - `steps.ts`: `withInteractive` and `recover` (§3.12). One undo step is coredcc's `cdcc.undoGroup`, re-exported.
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
- **The slots are model slots,** under coredcc's slot gate like `geometryFill`: they may not run commands or write to
  the document. `load` builds the object's state from the bytes alone. Whether a script slot may run during a load's
  fill is claim 60.
- **`ForeignObjectProvider` gains `serialize`, `deserialize` and `duplicate`** when the slots are present, and the
  type's storage becomes Payload. Its payload holds:
  - the type's `version`;
  - the parent, through `BlockWriter::ref`;
  - flags and locks;
  - the transform's channels, read through `read`, and written back through `writeChannels` after `load`;
  - the script's bytes.
- **The key that `load` returns** becomes the object's key, registered as a new object's is.
- **`duplicate`** calls `load(save(key))`, and the library remaps references as it does for any block.
- **A type without the slots** is still refused at save, with a message that names the type and the two slots.
  Today's message only says "these types neither serialize nor are Transient" (`C:lib/io/save.cc:288-334`).
- **A file loaded before the script's kit:** its objects of that type load as placeholders (G32).
  `resolvePlaceholders` makes them live once the type is registered (`C:lib/io/load.cc:300-345`), but only while the
  history is empty (`C:bind/library_facades.cc:278-288`). So a script defines its kit before loading, or resolves
  straight after loading, before any undoable step. The guide says so.

**G30, the fix:** `registerForeignObjectType`, `registerForeignTransformType` and the stroke brush's registration
call `rt.kits().checkOwner(...)` for each registry they add to, before anything is registered (`C:base/kit.h:293-296`;
the checks at `C:api/struct.cc:156`, `C:lib/registry.cc:88`, `C:scene/transform_registry.cc:131`,
`C:tool/stroke.cc:351`). A refusal outside a kit then leaves nothing behind, and the same id succeeds inside one.
`registerForeignTool` is already safe: `checkDef` checks the owner first (`C:tool/registry.cc:123`).

### 3.11 Doc faults (report §6)

| Where | Fault | Fix |
|---|---|---|
| coredcc `docs/script-hosts.md:321`, `C:bind/ts/index.ts:289-291` | "`cdcc.set` … is RerunSafe". On a complex it runs `ubertopo.complex.set`, which isn't | Say that a command without `redo` may use `cdcc.set` only on members whose set command is RerunSafe, that a no-op `redo` lifts the limit, and that `cdcc.undoGroup` is the way to group commands from top-level script code |
| coredcc `docs/script-hosts.md:253` | Offers `invalidateData`, which isn't bound | Name `notifyChanged`, as `docs/embedding.md:805-806` does |
| coredcc `docs/script-hosts.md:365` | "coredcc's all have one" (`assign`) | Script object types and complexes have none |
| coredcc `docs/script-hosts.md:493-494` | Undo groups and `rewindGroup` are "native only" | Bound for TS (§3.12) |
| coredcc `C:bind/foreign_transform.h:56`, `C:bind/foreign_object.cc:238-239` | "A refused registration leaves nothing behind" | True after G30's fix; the comments stay |
| forgedcc `F:source/forgedcc/host/host.h:66-67` | "one undoable step", "The block is a root" | True after stage 3: one step, `FakeUser` |
| UberTopo `U:dcc/complex_api.h:349-351` | `register_complex`'s comment names four commands | List them all |

### 3.12 Undo grouping and safety (G17, G20, G21)

**One undo step for several commands: coredcc's undo groups, bound for TS.** The pressure test proposed it, and it
fits better than draft 1's script command with a module variable.
- **What coredcc has** (`C:command/executor.h:162-221`; `C:command/executor/groups.cc:81-263`):
  - `beginGroup(ctx, label)` and `endGroup(ctx)`: the top-level commands between them become one step, a
    `core.group` record under the label;
  - groups nest, and only the outermost `endGroup` records;
  - a group of none records nothing, and a group of one records that command alone;
  - `rewindGroup(ctx)` undoes and drops the open group's newest level;
  - while a group is open, undo, redo and `rerunHead` are refused; `rerunHead` refuses a group record;
  - `beginGroup` is Busy while an interactive command is open, and refused inside a running command, `exec`
    included (`refuseNested`, `C:command/executor/executor.cc:148-154`).
  - None of it is bound for TS (no match in `C:bind/`).
- **What this adds, in coredcc:** facades `beginGroup`, `endGroup` and `rewindGroup`, and in `C:bind/ts/run.ts`:

  ```ts
  /** Runs `body` with every command it runs recorded as one undo step under `label`. A throw rewinds what the
   * body did and throws again. Top-level script code only: inside a command's exec, that command is already one
   * step, and beginGroup refuses. */
  export function undoGroup<T>(ctx: Context, label: string, body: () => T): T
  ```
  - On a throw: `rewindGroup`, then `endGroup`, then the throw again. The level's commands are undone and dropped, so
    nothing is left to redo. If the rewind itself fails, its error is attached to the throw.
  - Views made inside the body of a block it made and the rewind removed give ViewGone, not StaleView.
- **Script commands** keep the rule of G17, now documented: a command that runs `cdcc.set` on a complex (or any
  UberTopo edit) needs a `redo`. That `redo` may do nothing, since the record redoes its subs.
- **`hostGate` (G20)** at the top of every forgedcc facade that takes a `Host`: `Write` for `addBox`, `addBoxAt`,
  `addSolid` and `useFirstScene`; `Read` for `render`, `renderSheet` and `compareRenders`. A facade called from a
  model slot, such as a script object's `geometryFill`, is then refused as coredcc's own are.
- **The spike facades run `make` through `runUndoable`** (`C:command/executor.h:101-110`), so they work inside a
  script command's exec too (as a sub-command). G1 says they don't today.
- **An interactive command left open (G21):** `withInteractive(ctx, invocation, body)` begins it, runs `body`, and
  commits. On a throw it cancels and throws again. `recover(ctx)` cancels whatever is open; the test suites call it
  after each case.

## 4. The stages

Each stage ends with something that builds and is tested. Tests compile in RelWithDebInfo only, and every forgedcc
test goes through `forgedcc_add_test` (`F:cmake/ForgedccTestPolicy.cmake`). At most 10 minutes of local tests an hour,
builds included: each stage names the narrow selection to run locally, and CI runs the rest.

- **Every local selection runs with `--no-tests=error`,** so a pattern that matches nothing fails instead of passing.
  - That doesn't catch one wrong name inside an alternation such as `^(a|b|c)$`: the others match, and the wrong
    one is skipped without a word. So each stage first lists its selection with `ctest -N` and checks that every
    test it names is there. (Added by the session's review of draft 2.)
- **Test names,** as registered: UberTopo's are the file's name (`ut_test`, `U:tests/CMakeLists.txt:34-36`);
  coredcc's are `test_<file>` (coredcc `tests/CMakeLists.txt`) plus `spike_napi` and `testapp_napi`; forgedcc's are
  `forgedcc_smoke`, `host_<case>`, `render_extract_<case>`, `render_read_mesh_<case>`, `scene_<case>` and
  `cut_view_<case>` (`F:tests/CMakeLists.txt:6-262`).
- **`spike_napi` runs coredcc's TS suites in forgedcc's build** (coredcc `tests/napi/CMakeLists.txt:28-36`), and its
  suites alone may take 360 s (coredcc `tests/wasm/run.mjs:50`): most of an hour's budget. It runs locally only in
  the stages that change coredcc's TS (7 and 8).
  - It reports itself skipped, with exit code 77, unless `npm ci` has been run in coredcc's `tests/wasm`
    (`SKIP_RETURN_CODE 77`, coredcc `tests/napi/CMakeLists.txt:34`). Run `npm ci` there first, and count a skip as
    a failure. (Added by the session's review of draft 2.)

### Before stage 1

The owner settles D12, D13 and D16 (§7). Stage 0 changes no code and may run first.

- **Settled (the owner, 2026-12-23):** the plan is approved, and every decision of §7 is taken as recommended.
  - D12: coredcc code commits are checked by the affected coredcc tests and `spike_napi` in forgedcc's build, and by
    one coredcc CI run by `workflow_dispatch` at the end of stages 7 and 8.
  - D13: forgedcc's `CLAUDE.md` has the exception.
  - D16: UberTopo has a pointer plan on its branch.

### Stage 0: pins and the first build

- **Changes:** none in code. Configure and build forgedcc at UberTopo `bde3e51` (`UBERTOPO_COREDCC_TAG` `01aa33a`)
  and coredcc `9ce40e5`. litestl stays `818e036`.
- **Tests, locally:** what changed between `868c6cf` and `01aa33a` (`hostGate` and `geometryVersion`):
  `ctest --no-tests=error -R "^(test_bind_host_gate|test_bind_geometry|test_scene_geometry|forgedcc_smoke|host_kits)$|^render_extract_|^render_read_mesh_"`.
  `spike_napi` and `testapp_napi` (the TS side of the same change) run in CI, or locally if the hour allows.
- **Done when:**
  - the image builds with `native-clang`, and those tests pass;
  - forgedcc commits the gitlinks at those commits;
  - `docs/tasklist.md` gains a pin section for them and a row for this plan, and `docs/index.md` lists this plan.

### Stage 1: live reads (UberTopo)

- **UberTopo:**
  - `U:dcc/complex_members.h` (new): §3.3's members, and the `ubertopo.Edge` struct;
  - `U:dcc/complex_api.h`: registration calls, and the Edges case in `live_in`, `nth_live` and `id_at`.
- **Tests:** `U:tests/dcc/test_dcc_members.cc` (new, label `dcc`):
  - a box: each face's `vertKeys` are the Builder's ids in loop order, and `loopSizes` is `[4]`;
  - a face with a hole (made through the Builder in C++): `loopSizes` is `[4, 4]`, and `edgeKeys` parallels
    `vertKeys`;
  - 12 edges, each with 2 `vertKeys` and 2 `faceKeys`; 3 `edgeKeys` at each vertex; `edges.length` is 12, and
    `edges[i]` reads edge ids, not vertex ids;
  - an edge shared by 3 faces: `faceKeys` has 3 entries, in radial order;
  - `faces[f.key]` finds `f`; an unknown key gives NotFound;
  - `origin` is the frame's; `version` moves after a `weight` write, after a `co` write, and after undo;
  - an `addColumn` barrier and its undo: `version` goes back to the value before the add, and the content hash too.
- **forgedcc:** `smoke.test.ts` reads `faces[k].vertKeys` and `edges` by path.
- **Locally:** `ctest --no-tests=error -R "^(test_dcc_members|test_dcc_datapath|forgedcc_smoke)$"`.
- **Done when:** those pass, the UberTopo branch is pushed (its push CI, including `gcc-dcc`, runs on its own), and
  forgedcc's gitlink moves.

### Stage 2: views, the iterators, and forgedcc's TS library

- **UberTopo:**
  - `U:dcc/complex_views.h` (new): `ubertopo.Topology` and §3.4's members;
  - `U:dcc/ts/` (new): `source.ts`, `topology.ts`, `keys.ts`, `pick.ts`, `index.ts`.
- **forgedcc:**
  - `F:source/forgedcc/ts/` (new): `index.ts`, `geometry.ts` (the view cache only), `pick.ts`;
  - `F:tests/node/gen_paths.ts` (new); `run.mjs` (the gen step, aliases, `--suites`);
  - `F:tests/CMakeLists.txt`: the ctest `forgedcc_script_geometry`.
- **Tests:**
  - `U:tests/dcc/test_dcc_views.cc` (new): each member's bytes against the live columns, for a box and for a complex
    with dead rows (an edit that kills a face first); the row counts; a column over the cap gives Undefined, with
    the cap passed in as a parameter so that a small complex reaches it.
  - `F:tests/node/topology.test.ts` (new suite), on complexes from `addSolid` (one loop a face):
    - a box: 6 faces of 4 vertices; V - E + F = 2;
    - every face's `verts()` and `edges()`, every edge's `faces()` and every vertex's `edges()` against stage 1's
      live members;
    - an edge with 3 faces (three walls meeting);
    - a stale view: a `weight` write, then a column not yet loaded throws `StaleView`, and a loaded one still reads;
    - `ViewTooLarge` from the size check, with a cap lowered for the test;
    - `pickKey` at a face's centre gives that face's key; at a corner, the vertex's; on a light, undefined;
    - the typed paths: a wrong path or input fails `tsc` (a `// @ts-expect-error` case);
    - times, printed: a view's load and a face-to-vertex walk on a 10,000-face grid.
  - Faces with holes are walked in stage 3, once `make` takes `faceLoops`.
- **Locally:** `ctest --no-tests=error -R "^(test_dcc_views|forgedcc_script_geometry|forgedcc_smoke)$"`. The
  100,000-face time is taken by hand once and written in the plan's outcome (report §11's estimate, claim 29).
- **Done when:** those pass, and the 100,000-face walk takes well under a second.

### Stage 3: making a complex

- **UberTopo:**
  - `U:ops/` (new): `mesh_arrays.{h,cc}` (`MeshArrays`, `build_from_arrays`), its CMake target, and its place in the
    shared test library;
  - `U:dcc/complex_make.h` (new): `create` and `make` (§3.7);
  - `U:dcc/complex_object.h`: `newObject` gains `location` (Vec3, optional, a world target; the origin by default,
    which is today's behaviour) (G22).
- **forgedcc:**
  - `F:source/forgedcc/host/box.cc`: `addBox`, `addBoxAt` and `addSolid` build arrays and their old ids, and run
    `make` through `runUndoable` (§3.7, "The spike facades keep their ids");
  - `host.cc`, `host.h`: `hostGate` in every facade (§3.12); `host.h`'s doc comments;
  - `F:source/forgedcc/ts/geometry.ts`: `makeComplex`.
- **Tests:**
  - `U:tests/test_ops_arrays.cc` (new; no coredcc): arrays to a complex; explicit ids give the same complex as the
    spike's Builder code; each refusal; a face with a hole; weld.
  - `U:tests/dcc/test_dcc_make.cc` (new):
    - a box from arrays: counts, `vertIds` and `faceIds` in input order, `FakeUser` set and `Root` not;
    - undo removes the object and the complex; redo brings both back with the same keys and content hash;
    - undo, then another command: the record's discard frees the block;
    - each refusal (an out-of-range index, sizes that don't add up, a non-finite value, a non-planar quad,
      `HoleOrientation`, explicit ids of the wrong count), with nothing made; the size refusal with a lowered cap;
    - a Builder warning (two coincident faces) reaches `warnings`;
    - `projectable` accepts the non-planar quad; `object` false makes no object; `returnIds` false gives no ids;
    - `make` inside a parent with a no-op `redo` is one step, and its redo works;
    - a duplicate keeps `FakeUser`; a save and a load keep the keys;
    - `newObject(location=…)`: two objects of one complex in two places.
  - `F:tests/node/geometry.test.ts` (new suite): `makeComplex` from a `Float64Array` and from a `subarray`; a face
    with a hole, walked through a view; undo and redo; a refusal's message names the face.
  - The users of the spike facades: the selection below, and `forgedcc_render_dump write` then `compare` against
    `tests/data/render_dump`. With the ids kept, the pictures should be byte for byte the same (claim 27).
- **Locally:**
  `ctest --no-tests=error -R "^(test_ops_arrays|test_dcc_make|test_dcc_commands|forgedcc_smoke|forgedcc_script_geometry|host_kits|cut_view_result|cut_view_rooms|cut_view_rooms_by_point)$|^render_extract_|^render_read_mesh_"`,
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
    - a box made `projectable`, rotated 15° about the axis (1, 2, 3) by positions: accepted, and the faces that
      rounding left non-planar now have an axis; the same rotation without `projectable` is refused (not about z,
      which keeps a box's faces exactly planar: §3.5, "Rotations");
    - a projected face that becomes planar loses its axis, and then becomes projected again;
    - undo restores the content hash and the face flags; redo matches it;
    - a repeated vertex and a dead vertex are refused;
    - `validate(k, ValidateLevel::Global)` after each accepted case.
  - `U:tests/dcc/test_dcc_positions.cc` (new): by `keys` and by `ids`; each refusal of §3.5; `expectVersion`; Busy
    with a drag open; FailedPrecondition with an editor transaction opened outside the executor; one undo step; the
    face's key in the message.
  - `U:tests/dcc/test_dcc_random.cc` (label `long`): random `setPositions` among its edits, on CI's full tier only
    (a commit with `[ci full]`).
  - `geometry.test.ts`: the top face up by 1 from a script, undo and redo, and the stale view.
- **Locally:** `ctest --no-tests=error -R "^(test_edit_set_positions|test_edit_primitives|test_dcc_positions|forgedcc_script_geometry)$"`,
  and `test_dcc_guard`, the one Debug test, built in Debug by name (CLAUDE.md, "Build and test").
- **Done when:** those pass and the `[ci full]` run is pushed.

### Stage 5: columns

- **UberTopo:** `U:dcc/complex_columns.h` (new): `listColumns`, `addColumn`, `setColumn`, `readColumn`.
- **forgedcc:** `geometry.ts`: `listColumns`, `ensureColumn`, `setColumn`, `readColumn`, `uvCoords`.
- **Tests:**
  - `U:tests/dcc/test_dcc_columns.cc` (new): each type of the first set added, written by keys and by ids, read back
    whole and by keys; a second `addColumn` with the same type is AlreadyExists and leaves the history as it was
    (its redo stack too); each refusal, `uv.` names and non-0/1 bools among them; the add's undo and the write's undo
    are separate steps; `version` moves after a write; `readColumn` of a coedge column, whole.
  - `geometry.test.ts`: an `f32` face column written from a `Float32Array`; a `Float32Array` given for an `f64`
    column is refused; after an unwrap, `uvCoords(ctx, block, "UVMap")` reads the UVs, and also for a layout named
    "UVMap.001".
- **Locally:** `ctest --no-tests=error -R "^(test_dcc_columns|test_edit_attr_bulk|test_edit_columns|forgedcc_script_geometry)$"`.
- **Done when:** those pass.

### Stage 6: operators

The first set is the owner's choice (§7 D1). This stage assumes `box`, `prism`, `extrude` and `cutHole`.

- **UberTopo:**
  - `U:ops/primitives.{h,cc}` (`box_arrays`, `prism_arrays`), `U:ops/extrude.{h,cc}`, `U:ops/hole.{h,cc}`;
  - `U:dcc/complex_make.h`: `box`, `prism`; `U:dcc/complex_ops.h` (new): `extrude`, `cutHole`.
- **forgedcc:** `geometry.ts`: `box`, `prism`, `extrude`, `cutHole`.
- **Tests:**
  - `U:tests/test_ops_primitives.cc`, `test_ops_extrude.cc`, `test_ops_hole.cc` (new; no coredcc):
    - each result validates at `ValidateLevel::Global`;
    - a prism of 3 and of 10,000 sides;
    - extrude of one face and of two adjacent faces; the moved faces keep their ids and `weight`;
    - extrude along x, y and z of a box's faces: every side and moved face exactly planar;
    - a sloped face extruded by (0, 0, 1): refused without `projectable`, accepted with it;
    - a wall extruded along its own height: refused before any change, naming the edge;
    - a hole, two holes in one face (other ids), and a hole that crosses the outline refused.
  - `U:tests/dcc/test_dcc_ops.cc` (new): each command's undo restores the content hash; a re-run under a parent with
    a no-op `redo` gives the same keys; extruding one face twice gives no `DuplicateId`; one explicit seed on two
    touching faces, one after the other, is refused as `DuplicateId` naming the input face; `expectVersion`.
  - `F:tests/node/house.test.ts` (new suite): a house from `box`, `extrude` and `cutHole` windows, and a picture when
    the GPU is there. It goes into one step with `cdcc.undoGroup` once stage 8 lands.
- **Locally:** `ctest --no-tests=error -R "^(test_ops_primitives|test_ops_extrude|test_ops_hole|test_dcc_ops|forgedcc_script_geometry)$"`.
  Check the push tier's budget report; label `long` any test over its share.
- **Done when:** those pass.

### Stage 7: coredcc: saving script object types, G30, the docs

- **coredcc** (branch `forgedcc/script-geometry`):
  - `C:bind/foreign_object.{h,cc}`, `C:bind/ts/object.ts`: §3.10's slots, provider and messages;
  - `C:bind/foreign_object.cc`, `C:bind/foreign_transform.cc`, `C:bind/tool_facades.cc`: G30;
  - `docs/script-hosts.md`, `C:bind/ts/index.ts`: §3.11, but for the groups' line, which waits for stage 8.
- **UberTopo:** `U:dcc/complex_api.h`'s comment.
- **Tests:**
  - coredcc `tests/bind/test_bind_object_save.cc` (new, through `fake_host.h`): save and load with the slots; the
    channels, parent, flags and locks come back; a duplicate; the refusal without them names the slots.
  - coredcc `tests/bind/test_bind_strict_types.cc` (new): the object, transform and brush registrations, each refused
    outside a kit under strict kits, then accepted inside one.
  - coredcc `tests/wasm/object.test.ts`: the same cases from TS. `spike_napi` runs it in forgedcc's build.
  - `F:tests/node/object_save.test.ts` (new suite): a script object type defined in a kit, saved, loaded in a new
    document, and duplicated; a document loaded before its kit, then resolved before any undoable step.
- **Locally:** `ctest --no-tests=error -R "^(test_bind_object_save|test_bind_strict_types|test_bind_object|test_bind_kits|spike_napi|forgedcc_script_geometry)$"`.
  `spike_napi` takes most of the hour's budget, so it runs once, at the end of the stage.
- **Done when:** those pass, and coredcc's CI has run on the branch once (§7 D12).

### Stage 8: undo groups for TS, interactive safety, the guide

- **coredcc:** the group facades and `cdcc.undoGroup` (§3.12); `docs/script-hosts.md:493-494`.
- **forgedcc:**
  - `F:source/forgedcc/ts/steps.ts`: `withInteractive`, `recover`, and the re-export of `undoGroup`;
  - `docs/scripting-geometry.md` (new), listed in `docs/index.md`: making, editing, reading, views, picks, undo,
    loading documents with script object types, and what to do when no command fits (a candidate operator, and later
    a plugin);
  - `CLAUDE.md`'s layout: `source/forgedcc/ts/`.
- **Tests:**
  - coredcc `tests/wasm/` (a new case in an existing suite, so `spike_napi` runs it): a group of two commands is one
    step; nested groups; a throw rewinds; `undoGroup` inside a script command's exec is refused with coredcc's
    message.
  - `F:tests/node/steps.test.ts` (new suite):
    - `make`, `setPositions` and `cdcc.set` of a `weight` in one `undoGroup`: one undo takes all three back, and
      redo brings them back with the same keys;
    - a throw in the body leaves the document as it was and nothing to redo, and a view of the block it made gives
      ViewGone;
    - a throw inside `withInteractive` leaves no command open;
    - `hostGate`: `addBox` from a script object's `geometryFill` is refused.
- **Locally:** `ctest --no-tests=error -R "^(spike_napi|forgedcc_script_geometry|forgedcc_smoke)$"`. Then
  `node tools/s3.mjs native-clang-release --full`, as the pins moved, if the hour's budget allows; otherwise CI.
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

Each claim says where it was checked. "Unverified" means it needs a build or a run. Claims 1 to 43 are draft 1's,
revised where the pressure test broke them; 44 to 60 are new in draft 2.

1. **`set_position` refuses `DegenerateLoop`, then `NonPlanarFace` for a face without an axis, then radial-order
   failures, itself, in any validation mode** (`U:topo/edit/editor_impl_vertex_edge.h:114-134`). Read.
2. **A record redoes its sub-commands first, oldest first, then the command's own `redo`; undo goes in reverse**
   (`C:command/record.h`). Read.
3. **Under a command without a `redo` slot, `runSub` allows only commands without one, or RerunSafe ones**
   (`C:command/command.h:194-218`; `C:command/executor/executor.cc:180-200`; `C:bind/ts/index.ts:289-291`). Read.
4. **A command that makes blocks in its own exec needs a `redo` slot** (`C:command/executor/executor.cc:332-375`,
   `checkExec`). Read.
5. **`CreatedBlocks` gives `add`, `undo`, `redo` and `discard`** (`C:command/block_commands.h:40-51`). Read.
6. **A duplicate keeps `FakeUser` and drops `Root`** (`C:lib/duplicate.h:19`, `lib/duplicate.cc:161`). Read.
7. **The Builder wants exact planarity unless `allow_projectable_faces`, and has `weld_equal_positions`**
   (`U:topo/builder.h:22-24`, `:137-141`). **An issue names a face only for the codes `build_code_keys_face` lists;
   others key a vertex, a wire or an edge row** (`:96-101`). Revised: draft 1 said every issue names the face. Read.
8. **One Bytes value is at most 64 MiB, one list at most 2^24 items** (`C:props/value.h:33-40`). Read.
9. **A `Uint8Array` becomes Bytes in one call, and a `subarray` keeps its offset on N-API** (`C:bind/ts/core.ts:513`;
   `C:bind/value_facades.cc:117-120`; `L:binding/napi/napi_runtime.cc:884-888`). Bytes come back as a fresh
   `Uint8Array`. Read; stage 3 runs the `subarray` case.
10. **A list of numbers that mixes whole and fractional values goes one item a call** (`C:bind/ts/core.ts:440-460`,
    G14). So every array goes as Bytes. Read.
11. **An Optional, getter-backed Bytes member works from C++ to `cdcc.get`.** Bytes data fields exist
    (`C:testapp/host.cc:369`, coredcc `tests/api/scene_fixture.h:244`) and `tests/wasm/values.test.ts` covers Bytes
    values; no getter-backed one exists. Unverified. Revised: draft 1 said no Bytes member existed. Fallback: §3.4's
    `readView`.
12. **`set_attr_bulk` refuses builtin, Topo and pool-ref columns, doesn't validate, marks no cache, and is one
    journal op** (`U:topo/edit/editor.h:256-271`). Read.
13. **`edit_columns` is a barrier transaction of its own and is refused inside one; an Add that exists as asked is
    left out** (`U:topo/edit/editor.h:330-338`). Read.
14. **Every type of D2 is registered** (`L:attr/registry.cc:19-38`, called from `U:topo/schema.cc:5-21`); `bool` is a
    byte a row (`L:attr/bool_column.h:1-5`, `:24`). Settled by the pressure test's reading.
15. **A UV layout's corners are a coedge column of `float2`, its seams a `bool` edge column, and layout names are
    escaped** (`U:uv/layout.h:16`, `:98-118`). Read.
16. **`Complex::version()` moves on every column change.** It is the largest of every group's stamp
    (`U:topo/complex.h:90-112`, `:333-337`), and every mutation gets a new stamp (`L:attr/group.h:194-198`). A
    barrier's undo restores old stamps with the old content. Revised: draft 1 gave a wrong reason (only the vertices'
    version). Read; stage 1 tests the barrier case.
17. **`OnCommit` validates once, at the outermost commit; a nested commit only pops; a redo doesn't validate**
    (`U:topo/edit/editor.h:78-84`; `U:topo/edit/editor_impl_txn.h`). Read.
18. **A complex block's editor is held at `Local`** (`U:dcc/complex_block.h:320-326`, `hold`). Read.
19. **`hostGate` is in coredcc from `01aa33a`** (`C:bind/foreign_command.h:133-157`), and forgedcc calls it nowhere.
    Read.
20. **`runUndoable` runs a sub-command inside an exec, and a top-level command otherwise**
    (`C:command/executor.h:101-110`). Read.
21. **Strict kits are checked by `api.add`, `blocks.add`, the command, transform and stroke brush registries, but not
    by the interface registry; the object, transform and brush registrations register interfaces first**
    (`C:api/struct.cc:156`, `C:lib/registry.cc:88`, `C:command/command.cc:153`, `C:scene/transform_registry.cc:131`,
    `C:tool/stroke.cc:351`; `C:bind/foreign_object.cc:286-345`, `C:bind/foreign_transform.cc:238-256`,
    `C:bind/tool_facades.cc:280-288`). `registerForeignTool` is safe (`C:tool/registry.cc:123`). Read; not run.
22. **Script object types are stored `Unspecified`, and a save refuses that storage** (`C:bind/foreign_object.cc:347`;
    `C:lib/io/save.cc:288-334`). Read.
23. **`serialize` and `deserialize` are optional and come together; `deserialize` may run before other blocks have
    their data** (`C:lib/provider.h:58-62`). `ForeignObjectProvider` has only `data`, `forEachRef` and `destroy`.
    Read.
24. **A block whose type isn't registered loads as a placeholder, and `resolvePlaceholders` makes it live once the
    type is registered, but only while the history is empty** (`C:lib/io/load.cc:125-129`, `:300-345`;
    `C:lib/io/fill.cc:285-300`; `C:bind/library_facades.cc:278-288`). Settled by the pressure test's reading.
25. **UberTopo's tests, its `dcc` ones included, and coredcc's native tests build in forgedcc's build**
    (`F:CMakeLists.txt:57-62`), **and coredcc's TS suites run there too, through `spike_napi`** (coredcc
    `tests/napi/CMakeLists.txt:28-36`; `F:tools/s3.mjs:70-72` requires it). Revised: draft 1 said the TS suites
    couldn't run in forgedcc's build. Read.
26. **UberTopo's CI runs on a push to any branch, `gcc-dcc` included; coredcc's runs on master, PRs and dispatch,
    and skips doc-only changes** (each repository's `.github/workflows/ci.yml`). Read.
27. **The spike facades' rows stay as they are if their ids do.** The Builder orders rows by id
    (`U:topo/builder.h:8-16`), and tests index the spike's vertices (`F:tests/render/test_read_mesh.cc:425`,
    `F:tests/render/cut_view/test_cut_result.cc:392`, `F:tests/render/cut_view/test_cut_rooms.cc:179`, `:226`). The id
    output holds object ids only (`F:source/forgedcc/render/output/files.cc:164-176`). Revised: draft 1 let the ids
    change. That the dump stays byte for byte the same is unverified; stage 3 compares it.
28. **Keys are 32 lowercase hex digits, high word first** (`U:dcc/complex_block.h:181-190`). Read.
29. **A call from TS into C++ costs about 1.5 µs** (coredcc `docs/plans/2026-11-28-p6a-napi-addon.md:465`). So walks
    use views. The walk times are estimated; stage 2 measures them.
30. The **file sizes in §3.1** were measured with `wc -c` at `bde3e51`. Read.
31. **forgedcc's `run.mjs` only aliases `gen_paths.ts`; coredcc's `tests/wasm/run.mjs` bundles a script that writes
    `gen/paths.ts` before `tsc`** (`F:tests/node/run.mjs:28-30`, `:62-66`; coredcc `tests/wasm/run.mjs:107-110`).
    Read.
32. **A pick's `element` is a row of the complex, and its `domain` is Point 0, Edge 1, Face 2**
    (`U:dcc/complex_spatial.h:527`, `:539`, `:558`; `C:scene/element_domain.h`). Read.
33. **An extrude's sides are exactly coplanar for an offset along an axis that no boundary edge is parallel to.**
    Along z, all four corners share the line through the edge's (x, y), whatever z rounds to. An offset parallel to a
    boundary edge makes a side with no area, and moved faces can be non-planar after rounding (claim 44). Revised:
    draft 1 missed the parallel case and said `projectable` rescued tilted caps without saying how. Reasoned;
    unverified by a run.
34. **`make_face` classifies a new face with `allows_projectable()` and sets its axis** (`U:topo/edit/editor_impl_face.h:192-208`).
    Settled by the pressure test's reading.
35. **`content_hash` is O(n)** (`U:topo/io.h:15`, `:73`). Read. Draft 2's operators don't use it (D6).
36. **coredcc's pre-commit gate builds coredcc on its own, from its root** (coredcc `tools/gate.mjs:1-37`), and the
    submodule checkout's own `extern/litestl` is not initialized. So the gate can't run in forgedcc's checkout as it
    is. Whether `COREDCC_LITESTL_DIR` would let it is unverified.
37. **A new UberTopo library must join the shared test library** (`U:tests/CMakeLists.txt:43-49`). Read.
38. **`newObject` runs `core.object.new` with `location` = the frame origin, and that `location` is a world target**
    (`U:dcc/complex_object.h`; `C:scene/membership_commands.cc:680-735`). Read.
39. **Deleting a complex cascades to its objects along their Strong `data` reference** (`C:command/block_commands.h:17-26`).
    So a regeneration re-points `data` first. Read.
40. **An array of 2, 3, 4 or 16 numbers becomes a vector in `fromJs`** (`C:bind/ts/core.ts:493-513`). Bytes avoid
    it. Read.
41. **A script command whose exec throws has its sub-commands undone** (`C:bind/ts/index.ts:414-425`; `execRecord`'s
    `rollBackSubs` in `C:command/executor/executor.cc`). Read; the N-API exception path through `inSlot` wasn't.
42. **A script command may have `undo` and `redo` that do nothing, and `cdcc.run` in its exec is a sub-command**
    (`C:bind/ts/index.ts:270-312`; `C:bind/ts/run.ts:66-79`). Read.
43. **Dropped:** draft 1's kit `forgedcc.script` for its step command. Draft 2 uses undo groups (claim 52).
44. **A planar face gets no axis even when projectable faces are allowed; `fix_projection` drops the axis of a face
    that has become planar** (`U:topo/face_geom.h:127-191`; `U:topo/edit/editor_impl_cycles.h:246-261`). So
    `projectable` alone doesn't let a rotation through. Read.
45. **A complex records whether it allows projectable faces** (`U:topo/complex.h:86-92`). Read.
46. **A getter can't return a Status, and only an Optional member may give Undefined** (`C:api/struct.h:28-31`).
    Read.
47. **`ofBytes` aborts past 64 MiB; `makeBytes` returns OutOfRange** (`C:props/value_compound.cc:211-233`). Read.
48. **A collection's items are pointers to structs** (`C:api/struct.h:118-153`), so a collection of Bytes isn't
    possible. Read by the pressure test.
49. **The executor records every run that isn't NoUndo; a push truncates the redo stack** (`C:command/executor/executor.cc:394-410`;
    `C:command/executor/history.cc:73-100`). Read.
50. **`find_id` serves vertices, edges and faces; coedges have no `.id`** (`U:topo/edit/editor.h:364-370`;
    `U:topo/schema.h:159-169`). Read.
51. **While an interactive command is open, `run` is Busy; `EditCommand`'s exec refuses an open editor transaction**
    (`C:command/executor/executor.cc:139-145`, `:448-455`; `U:dcc/edit_command.h:241-243`). Read.
52. **coredcc's undo groups (`beginGroup`, `endGroup`, `rewindGroup`) nest, record a group of one as that command,
    refuse inside a running command, and aren't bound for TS** (`C:command/executor.h:162-221`;
    `C:command/executor/groups.cc:81-263`; `C:command/executor/executor.cc:148-154`; no match in `C:bind/`). Read.
53. **The hole's loop id is set by the editor** (`U:topo/edit/editor_impl_imprint.h:259`). Read.
54. **`live_in`, `nth_live` and `id_at` treat every group but Faces as Verts** (`U:dcc/complex_api.h:106-133`). Read.
55. **A datapath read can start from a Ref's text,** which names a block by id (`C:api/ref_text.h:11-18`). **Broke**
    (stage 2): a path starts at the root's members, and the root has no member that takes a Ref. The source reads by
    name, as §3.4 now says.
56. **`listLayouts` returns List of String outputs** (`U:dcc/complex_layouts.h:274`). List of Struct outputs at coredcc
    `01aa33a` are unchecked, so `listColumns` gives parallel lists. Read.
57. **The tests that index the spike's vertices are the four of claim 27.** Found by the pressure test; checked for
    `test_read_mesh.cc:425` and `doc_solids.h:89-93` (the tent comes through `addSolid`). Others may exist; stage 3's
    selection and CI cover them.
58. **An operator can re-make a face with its old id and values in one transaction** (`kill_face`, then `make_face`
    with that id, `U:topo/edit/editor.h:209-216`). Unverified: whether a killed face's id may be used again before
    commit, and how its dynamic columns are copied.
59. **A Ref's text survives a rename,** as it names the block by id. Read (`C:api/ref_text.h:11-18`, and
    `C:bind/ts/core.ts`'s `Ref`).
60. **A script slot may run during a load's fill and during `duplicateBlocks`,** for `load` and `save`. Unverified.

## 6. Edge cases

- **Holes:** `faceLoops` gives a face its holes. A hole wound like its outer loop is refused (`HoleOrientation`).
- **An edge with three or more faces:** `faceKeys` and `EdgeView.faces()` follow the radial order. A face that uses
  an edge twice appears twice.
- **Dead and reused rows:** a view keeps dead rows with `live` 0. A killed element's row may be reused, and
  `compact` renumbers rows, so a row means nothing outside its view.
- **A stale view** throws on its next column load. The columns it holds still read the old version. Only a barrier's
  undo makes an older view current again; its content is then right (§3.4, "Versions").
- **A view of a deleted or renamed block** gives ViewGone (claim 55 broke); undoing the rename makes it current again.
- **A pick, then an edit, then the key:** the pick's row is in the old complex, so `keyOfPick` would misname it.
  `pickKey` picks and reads the key with no edit between. A script that picks by itself must do the same.
- **A pick on something that isn't a complex** gives undefined.
- **Whole-number positions** would become an Int list if sent as a list (G14). Bytes avoid it.
- **Frames:** positions are relative to `origin`. `newObject`'s `location` is a world target, so with a parent the
  object is placed in world space. `origin` lets a script that writes `data` by itself correct the place (G23).
- **A weld:** `vertIds` gives each input vertex the id of the one that survived.
- **A repeated vertex in `setPositions`** is refused, not "last wins".
- **A rotation by positions** is refused unless the complex is `projectable`; then faces become projected. Use the
  object's transform to keep them planar.
- **An edit while a drag is open** is Busy, from the executor.
- **Over the cap:** a `make` past its limits is refused before building, with the counts; a view column over 64 MiB
  gives `ViewTooLarge` with its size. A big triangle mesh passes `returnIds: false`.
- **Two `make`s with one seed** give two complexes with the same ids. That is intended (§3.2).
- **An empty `make`** (no vertices or no faces) is refused.
- **Builder warnings** don't stop `make`; they come back in `warnings`.
- **Re-running an operator after undo** gives the same ids. Extruding one face twice gives other ids. One explicit
  seed on two commands whose regions share a vertex can collide, and is refused as `DuplicateId`.
- **An offset parallel to a boundary edge** is refused before anything changes, naming the edge.
- **`addColumn` of a column that exists with that type** is AlreadyExists and leaves no undo step.
- **`setColumn` with the wrong typed array** for the column's type is refused by forgedcc's TS; a `bool` byte other
  than 0 or 1 is refused in C++.
- **Coedge, loop and region columns** are readable, whole; they can't be written (§3.6).
- **A script command without `redo`** that calls `cdcc.set` on a complex is refused (G17). `cdcc.undoGroup` needs
  none, as its commands are top-level.
- **`cdcc.undoGroup` inside a command's exec** is refused by coredcc: the command is one step already.
- A **throw inside `cdcc.undoGroup`** undoes the body's changes, and redo then has nothing to do. A throw while an
  interactive command is open leaves it open unless `withInteractive` or `recover` cancels it.
- **A save during a drag** is refused as Busy (`U:dcc/complex_block.h:390`). Unchanged.
- **A document with a script object type, loaded before its kit:** placeholders, which resolve only while the history
  is empty (claim 24).
- **A script object type without `save` and `load`:** a save of a document holding one is still refused, naming the
  type and the slots.
- **Regenerating a complex:** re-point the objects' `data` to the new complex before deleting the old one (claim 39).
- **Many live reads** grow the block's `items` map (G9). Walks use views.
- **Versions** are Ints in TS numbers, exact up to 2^53.
- **`uv.*` columns** are readable and refused for writes and for `addColumn` (§7 D3).
- **Only `double` coordinates** are registered (G29). `make` builds `Complex<double>`.

## 7. Decisions for the owner

"Before" says when a decision must be settled at the latest.

| # | Question | Recommendation | Before |
|---|---|---|---|
| D12 | coredcc's rule is its pre-commit gate before any code commit, and the gate can't run in forgedcc's checkout (claim 36) | For coredcc code commits on the branch: the affected coredcc C++ tests and `spike_napi` in forgedcc's build, and one coredcc CI run by `workflow_dispatch` at the end of stages 7 and 8 | stage 1 |
| D13 | forgedcc's `CLAUDE.md` says never to change UberTopo or coredcc, nor through the submodule checkouts. The strategy gives this task the three repositories (O10) | Amend it: an exception for this task's `forgedcc/script-geometry` branches, until the task ends | stage 1 |
| D16 | UberTopo's and coredcc's `CLAUDE.md` want plans in their own `docs/plans/` | UberTopo: a short pointer plan on its branch, naming its stages and this file, listed in its `docs/index.md`. coredcc: none, as its strategy already records the task (`fc4d1f0`) and coredcc dropped its own plan for it (`5784a66`) | stage 1 |
| D17 | UberTopo's `dcc/ts/` is checked only by forgedcc's `run.mjs`; UberTopo's CI never sees it | Accept for now, and say so in the module's header. A TS check in UberTopo's CI comes when UberTopo has other TS | stage 2 |
| D5 | The spike facades `addBox`, `addBoxAt`, `addSolid` (29 test files) | Keep them as wrappers over `make`, with their old ids; retire them in one sweep later | stage 3 |
| D7 | `make`'s arrays as Bytes only, or also as lists | Bytes only; forgedcc's TS takes typed or plain arrays and converts | stage 3 |
| D2 | Column types for `addColumn` | `f32`, `f64`, `i32`, `u32`, `f32x2`, `f32x3`, `f64x2`, `f64x3`, `bool` | stage 5 |
| D3 | May `setColumn` write UberTopo's own families (`uv.*`)? | No: read only. Writing UVs is a candidate operator that keeps charts and pins consistent | stage 5 |
| D18 | `setColumn` for verts, edges and faces only | Yes. Coedge, loop and region columns are read only; writing them is a candidate operator | stage 5 |
| D1 | The first operator set | `box`, `prism`, `extrude` and `cutHole`. The rest of §3.7's list are candidate operators; until then C++ plugins are the intended answer | stage 6 |
| D6 | The operators' default seed: O14 said the content hash (O(n)), for batches, which are out | Derive new ids from the inputs' ids (§3.7), O(k). Collisions need one explicit seed on two touching regions, and are refused | stage 6 |
| D4 | G27: `save` and `load` slots, with coredcc saving parent, flags, locks and channels itself | Yes. A type without them stays refused at save, with a message that names the slots | stage 7 |
| D15 | One undo step from a script: coredcc's undo groups bound for TS (`cdcc.undoGroup`), or draft 1's script command | Undo groups. They need no kit, no module variable and no `redo` rule, nest, and `rerunHead` already refuses their records | stage 8 |
| D8 | `expectVersion` on every edit command | Yes, optional | stage 4 |
| D9 | View columns over 64 MiB | Refuse now (`ViewTooLarge`); add a row range when a model needs it | stage 2 |
| D10 | Error detail (report §7, #12) | The message names the `EditCode` and an element that still exists; no structured data yet | stage 4 |
| D11 | How the branches' code reaches UberTopo's and coredcc's masters | With the strategy, at the end of the task, after the owner's review, merged by this session. No PRs: the owner ruled them out for this task (2026-12-22). forgedcc then pins master commits | end of task |
| D14 | Pick to key needs no edit between pick and key | Accept it (`pickKey` does both). A version on coredcc's pick result would remove it, but it is coredcc work | stage 2 |

## 8. Pressure test record

**The test:** a fresh agent read draft 1 and the code at the checkouts above, without the author's reasoning, and
tried to falsify each claim. It ran nothing. Of draft 1's 43 numbered claims, 37 survived and 6 broke in whole or in
part (7, 11, 16, 25, 27, 33). It also found 15 design assumptions that broke (A1 to A15 below), traced failing
scenarios, and listed undefined points. Each finding was checked against the code before it was accepted.

### Survived

- Claims 1 to 6, 8 to 10, 12 to 15, 17 to 24, 26, 28 to 32, and 34 to 43, with the evidence given in §5.
- Three that draft 1 left open were settled by the tester's reading:
  - 14: every type of D2 is registered (`L:attr/registry.cc:19-38`);
  - 24: placeholders resolve, but only while the history is empty (`C:bind/library_facades.cc:278-288`);
  - 34: `make_face` gives a new face an axis in a projectable complex (`U:topo/edit/editor_impl_face.h:192-208`).
- 41 was confirmed by reading: the TS adapter turns a throw into a Status, and `execRecord` rolls back the subs.

### Broke, and what changed

| Finding | Evidence | Change in draft 2 |
|---|---|---|
| Claim 7: not every Builder issue names a face | `U:topo/builder.h:96-101` | `make` names the face or vertex index only for the codes that key one (§3.7) |
| Claim 11: Bytes members do exist | `C:testapp/host.cc:369`, coredcc `tests/api/scene_fixture.h:244` | Evidence corrected. Those are data fields, not getters, so the claim stays unverified and the `readView` fallback stays, as a fallback |
| Claim 16: wrong reason | `U:topo/complex.h:90-112` | Reason corrected; stage 1 also tests a barrier's undo |
| Claim 25: coredcc's TS suites do run in forgedcc's build, through `spike_napi` | coredcc `tests/napi/CMakeLists.txt:28-36` | Stages 7 and 8 run `spike_napi` locally; D12 rewritten |
| Claim 27: new ids move rows that tests address by index | `U:topo/builder.h:8-16`; `F:tests/render/test_read_mesh.cc:425` and three more | `make` takes explicit `vertIds` and `faceIds`, and the facades pass their old ids (§3.7) |
| Claim 33: an offset parallel to a boundary edge gives a side with no area | reasoning, `U:topo/face_geom.h:133-141` | Refused before any change, naming the edge |
| A1: `projectable` doesn't let a rotation or a tilted moved face through | `U:topo/face_geom.h:127-191`; `U:topo/edit/editor_impl_cycles.h:246-261`; `U:topo/edit/editor_impl_vertex_edge.h:122-128` | `set_positions` classifies a face again when the complex allows projectable faces; `extrude` re-makes moved faces through `make_face`; stage 4 tests a rotation (§3.5, §3.7) |
| A2: an `addColumn` that changes nothing still records an undo step | `C:command/executor/executor.cc:394-410`; `C:command/executor/history.cc:73-100` | AlreadyExists for a column that exists with that type; forgedcc's `ensureColumn` treats it as "already there" |
| A3: a getter can't return an error, and `ofBytes` past the cap aborts | `C:api/struct.h:28-31`; `C:props/value_compound.cc:228-233` | Column members are Optional, made with `makeBytes`, Undefined over the cap; TS checks sizes first and throws `ViewTooLarge` |
| A4: a collection of Bytes isn't possible | `C:api/struct.h:118-153` | `values` dropped; dynamic columns are read by `readColumn` |
| A5: `make`'s limits are wrong for triangle meshes | `C:props/value.h:33-40` | Every array is Bytes; sizes are checked before building, with counts; `returnIds` |
| A6: stage 2 can't test a face with a hole from `addSolid` | `F:source/forgedcc/host/box.cc:121-122` | That case moved to stage 3; stage 1's C++ test makes one through the Builder |
| A7: the ctest selections name tests that don't exist | `F:tests/CMakeLists.txt:21`, `:95`, `:115`, `:230`, `:242` | Real names, anchored patterns, and `--no-tests=error` |
| A8: the hole's loop id comes from the editor | `U:topo/edit/editor_impl_imprint.h:259` | Said so; the seed covers the hole's corners only |
| A9: a message can't name a key of a rolled-back element | `U:topo/edit/editor_impl_face.h` | Messages name input elements by key and new ones by role (§3.8) |
| A10: `complex_api.h`'s helpers treat Edges as Verts | `U:dcc/complex_api.h:106-133` | Stage 1 adds the Edges case |
| A11: coedges, loops and regions can't be named by key | `U:topo/edit/editor.h:364-370`; `U:topo/schema.h:159-169` | Element inputs and `setColumn` take vertices, edges and faces only; `readColumn` reads the others whole (D18) |
| A12: a drag gives Busy, not FailedPrecondition | `C:command/executor/executor.cc:448-455`; `U:dcc/edit_command.h:241-243` | Stage 4 expects Busy; the nested case is `EditCommand`'s existing check |
| A13: `rerunLast` on draft 1's step undoes and redoes it | `C:command/executor.h:116-122` | Moot: draft 2 uses undo groups, whose records `rerunHead` refuses |
| A14: `origin` "in the object's parent space" | | "The frame's origin; not any one object's place" (§3.3) |
| A15: `box` and `prism` need the no-op `redo` too | | Said for all three (§3.7) |

### Added from the undefined points

- **Ids:** the index is `uint32_t`; both words of an id go big-endian; extrude's copies and sides are discriminated by
  the old vertex's and edge's ids; moved faces keep their ids; an operator's root comes from the command's name, the
  seed and its inputs' ids; an explicit seed's collision rule; an id two elements hold gives the path lookup's
  ambiguous refusal (§3.2, §3.7).
- **Views:** ViewGone for a deleted block; the Ref for a renamed one; a view keeps nothing alive; `keyOfPick` gives
  undefined off a complex, and edge keys for edge picks (§3.4).
- **Columns:** `bool` bytes must be 0 or 1; regions are read only; `addColumn` refuses `uv.` names; stored UV names
  are escaped, and `listColumns` gives them decoded (§3.6).
- **One step:** coredcc's undo groups, bound for TS, replace draft 1's script command. Nesting, labels and slots
  follow coredcc's rules (§3.12, D15).
- **`make`:** Builder warnings come back in `warnings`.
- **G27:** the slots are model slots under the slot gate; the key `load` returns is the object's key; loading
  before the kit needs a resolve before any undoable step (§3.10).
- **Rules:** D13, D12 and D16 are settled before stage 1; D17 covers UberTopo's lack of a TS check.

### Rejected

- **That a throw in a group needs `revertHead`** (the tester's G17 alternative). coredcc already has
  `rewindGroup`, which undoes and drops the open group's newest level (`C:command/executor/groups.cc:214-263`; coredcc
  `docs/script-hosts.md:494`). `cdcc.undoGroup` uses it.
- **That one explicit seed used twice on one face collides** (scenario "One explicit seed twice"). That holds for
  draft 1's ids by input index. In draft 2 a second extrude of the face derives from the first run's copies, so its
  ids differ. A collision needs one seed on two regions that share a vertex; §3.7 states that rule.
- Nothing shows yet that forgedcc can **drop the `readView` fallback** (claim 11's fix). The Bytes members cited are data fields
  (`addField`), not getters, so the fallback stays until a getter-backed member is shown to work.

### Still unverified

Settled since by the build (§9): 11, 16's barrier case and 27 hold, 55 broke, and the walk times are measured.

- 11: an Optional, getter-backed Bytes member read through `cdcc.get`.
- 16's barrier case: stage 1's test.
- 27: the render dump byte for byte the same after the facades move to `make`.
- 33: the planarity of extrude's sides and moved faces, by a run.
- 36: whether `COREDCC_LITESTL_DIR` would let coredcc's gate run in forgedcc's checkout.
- 41: the N-API exception path through `inSlot`.
- 55: a datapath read starting from a Ref's text.
- 58: re-making a face with its old id and values in one transaction.
- 60: a script slot running during a load's fill and during `duplicateBlocks`.
- The new reclassification in `set_positions`: that it keeps validation's "planar exactly when no axis" rule.
- The walk times of report §11 (stage 2 measures them).
- 9 on WASM, which doesn't matter here: UberTopo is native only.

## 9. Outcome, stage by stage

### Stage 0 (2026-12-23)
- forgedcc pins UberTopo `cee8a82` and coredcc `9ce40e5`, the `forgedcc/script-geometry` branches (`docs/tasklist.md`).
- The whole RelWithDebInfo build (clang) and the 24 tests of stage 0's selection pass.

### Stages 1 and 2 (2026-12-23), built and tested together
- **Live members** (`U:dcc/complex_members.h`): §3.3's, plus the complex's `name`. `datapath_detail`'s helpers moved
  out of `complex_api.h` into `U:dcc/complex_items.h`, with the Edges case that claim 54 found missing.
- **The outer loop isn't stored first:** the Builder stores loops in the order given. `loopSizes`, `vertKeys`,
  `edgeKeys` and `FaceView.loops()` put the outer loop first by finding it from the geometry, and the view gained
  `faceOuterLoop` for `LoopView.isOuter`. `test_dcc_members` stores one face outer-first and one hole-first.
- **Views** (`U:dcc/complex_views.h`, `U:dcc/ts/`) and forgedcc's TS library (`F:source/forgedcc/ts/`): as §3.4 and
  §3.9, with the corrections above (`faceRegion` and `faceShell` 8 bytes, the source by name).
  `F:tests/node/run.mjs` gained gen-paths, `--suites` and the aliases `forgedcc-script` and `ubertopo-dcc`; the
  ctest `forgedcc_script_geometry` runs `topology.test.ts` and is in `tools/s3.mjs`'s required list.
- **Claims settled by the build:**
  - 11 holds: an Optional, getter-backed Bytes member reads through `cdcc.get` as a `Uint8Array`. The `readView`
    fallback is dropped.
  - 16 holds for the barrier: the version and the content hash return exactly after its undo. An ordinary undo
    takes a new version (§3.4, "Versions", corrected).
  - 55 broke (§5).
- **Times** (RelWithDebInfo, under Node, this machine):
  - a 10,000-face grid: loading 8 columns takes 2.9 ms, a face-to-vertex walk reading every key 33 ms;
  - a 99,856-face grid (316², by hand once): 21.6 ms and 243 ms. Well under the second that stage 2 asks.
- **Run locally:** `test_dcc_members`, `test_dcc_views`, `test_dcc_datapath`, `forgedcc_smoke` (with stage 1's
  reads by path) and `forgedcc_script_geometry` (9 cases), all passing. Not run here: the rest of UberTopo's suite and
  any MSVC build, which CI covers.

### Stage 3 (2026-12-23)
- **Built as §3.7 says,** with these differences:
  - the outputs `object`, `vertIds` and `faceIds` are Optional and Undefined when not made: coredcc refuses a run
    that leaves an output unset unless it is Optional or has a default;
  - a region error refuses `make` (§3.7, "What it makes"), so the warning test draws a quad and a triangle that
    overlap in one plane on a shared edge (`RadialTie`), not two faces on one vertex set;
  - `make_detail::check_output_size` takes the cap as a parameter, so the size refusal is tested with a cap of
    128 bytes; `kFaceWeightColumn` moved from `complex_api.h` to `complex_block.h`, which `complex_make.h` includes;
  - `compareRenders` takes two results and no Host, so it has no `hostGate`; `render`, `renderSheet`,
    `useFirstScene`, `addBox`, `addBoxAt` and `addSolid` have theirs.
- **The spike facades** run `make` through `runUndoable` with the ids they always derived. Their history has the
  same number of steps as before, since `newObject` was already one: only the block's flag changes, Root to
  FakeUser.
- All 104 files of **the dump** match `sha256_before_scattering.txt` byte for byte, on WARP and on the RTX 5050
  (claim 27 holds).
- **Run locally:** `test_ops_arrays`, `test_dcc_make`, `test_dcc_commands`, `forgedcc_smoke`,
  `forgedcc_script_geometry` (with `geometry.test.ts`), `host_kits`, `cut_view_result`, `cut_view_rooms`,
  `cut_view_rooms_by_point`, `render_extract_*` and `render_read_mesh_*` (28, all passing), and the dump. Not run
  here: the rest of the 29 files' tests, UberTopo's other dcc tests and any MSVC build, which CI covers.

### Stage 4 (2026-12-23)
- **Built as §3.5 says,** with these differences:
  - `set_positions` classifies every face at the vertices again, as `make_face` would, projected ones included: a
    face that stays bent takes the axis a fresh build would give, and a hole wound the wrong way after the move is
    refused with HoleOrientation. A face may take an axis if the complex allows projectable faces or the face had
    one already, so a projected face is never refused for staying bent;
  - no vertices are refused: BadArgument in the editor, InvalidArgument "no vertices given" in the command;
  - `EditSession::on_commit()` also makes a refusal name its element by key (`edit_status_at`, §3.8), after the
    transaction's rollback, so a key never names an element the rollback freed;
  - the element inputs of §3.2 are `U:dcc/complex_elements.h` (`add_element_inputs`, `read_elements`), for stages 5
    and 6 too;
  - the rotation fixture turns about (1, 2, 3), not z (§3.5, "Rotations").
- **A bug of stage 3, found here:** coredcc's TS `run` fills each input a script doesn't give from the last run's
  (`LastUsedStore`), and remembers every input but Pointers, Collections and NotRemembered ones. So after `addBox`
  (explicit ids), a `makeComplex` without ids got the box's ids, and one make's `seed`, `faceLoops` or `location`
  became the next one's. Every input of `create`, `make` and `setPositions` is now NotRemembered, and so is
  `newObject`'s `location`. `test_dcc_make` and `test_dcc_positions` check that a run keeps nothing, and
  `geometry.test.ts` that two makes in a row share nothing. A command for scripts should mark its inputs so.
- **The dcc rig knows each command type by name** (`U:tests/dcc/dcc_rig.h`: the journal check and the probes), so a
  new EditCommand must be added to both lists, or the rig reports "commands hold 0 ids".
- **`test_dcc_random`** was 47 KB, over UberTopo's 40 KB limit. It is split into `random/world.h` (the state and the
  oracle's helpers), `random/commands.h` (the steps that run a command, with the new `move_positions`) and the test
  (`World::step`, `run`, `main`). Its `Stats::steps` had 27 places for 28 kinds of step, so kind 27 counted into
  `undo_ok`; it now has `kKinds`, 29.
- **Run locally:** `test_edit_set_positions`, `test_edit_primitives`, `test_dcc_positions`, `test_dcc_make`,
  `test_dcc_commands`, `test_dcc_occupancy`, `test_dcc_occupancy_at`, `test_dcc_unwrap`, `test_dcc_layouts`,
  `test_dcc_datapath` (the session's change reaches every EditCommand) and `forgedcc_script_geometry`, all passing;
  `test_dcc_guard` in Debug, which now moves every vertex by positions under the write guard; and `test_dcc_random`
  (18 s here: about 210 moves a seed, 50 of them refused). Pushed with `[ci full]` for the full tier.

### Stage 5 (2026-12-23)
- **Built as §3.6 says,** with these differences:
  - `listColumns` lists every column of the six domains, builtins and topology included, with `writable` false for
    them; `layouts` and `roles` are empty for a column that isn't a UV layout's, and for a layout whose name holds a
    NUL, which a coredcc string can't;
  - `addColumn` gives AlreadyExists for a column of that name and type whatever its default, and refuses a name
    starting with `.` or `uv.`, a builtin's name, an unknown type (with the list) and a default of the wrong size
    or, for `bool`, a byte other than 0 or 1. It has no outputs;
  - `setColumn` also refuses a column that UberTopo flags for itself (Topo, Temp, Derived) and a dynamic one whose
    name starts with `.`; for `pos` the refusal points to `setPositions`. No elements is refused, as in §3.5;
  - `readColumn` reads any column but one that holds geometry references (`.e.curve`: a PoolRef means nothing
    outside the complex), refuses keys for coedges, loops and regions, and refuses an output past coredcc's 64 MiB
    with OutOfRange (`columns_detail::column_bytes`, tested with a cap of 8 bytes);
  - `expectVersion` is shared: `check_version` and `add_version_input` in `U:dcc/complex_elements.h`, which
    `setPositions` now uses too.
- **forgedcc's TS** takes a complex's name, as `setPositions` does: `listColumns(ctx, name)`,
  `ensureColumn(ctx, name, domain, column, type, default?)` (true if added), `setColumn(ctx, name, domain, column,
  elements, values)` (the typed array's kind and length are checked against `listColumns`), `readColumn(ctx, name,
  domain, column, {elements, expectVersion})` (a typed array of the column's kind, copied so it is aligned) and
  `uvCoords(ctx, name, layout)`.
- **Versions:** the add's undo gives back the version before it (a barrier); each write's undo takes a new one
  (`test_dcc_columns`).
- **Run locally:** `test_dcc_columns`, `test_edit_attr_bulk`, `test_edit_columns`, `test_dcc_positions` and
  `forgedcc_script_geometry` (with the two column cases), all passing.

### Stage 6 (2026-12-23)
- **Built as §3.7 says,** with these differences:
  - the run part is `U:ops/primitives.{h,cc}`, `U:ops/extrude.{h,cc}` (`ops::extrude`, not `extrude_faces`),
    `U:ops/hole.{h,cc}` (`ops::cut_hole`), `U:ops/issue.h` (`OpIssue`: a code and the element it names by id) and
    `U:ops/op_support.h` (the OnCommit scope, the values a re-made element keeps, a refusal named by id);
  - **D6's seed:** the formula `derive(GeneratorEmit, "ubertopo.complex.extrude", seed, H)` can't give the collision
    the tests ask for, because `H` keeps two different regions apart whatever the seed. So an explicit seed replaces
    `H`, and the default (empty) seed uses it: `extrude_root(seed, faces)`. One explicit seed on two touching faces,
    one after the other, is refused as DuplicateId naming the second face; the default never collides;
  - extrude also returns `vertSourceIds` (the corner each copy came from, which stays) and `sideEdgeIds` (the edge
    each side rises from), parallel to `vertIds` and `sideIds`, so a script can find a side by where it is;
  - extrude refuses, before any change: no faces; an offset that is zero or isn't finite; a face given twice, dead,
    surfaced, virtual or an aperture; a curved edge; an edge that two coedges of the region and a face outside it
    share; and an edge of the outline whose cross product with the offset is exactly zero ("the offset is parallel
    to the edge"), named by key;
  - a face with holes moves with them, and the hole's edges count as the outline, so sides rise from them too. Not
    tested yet;
  - cutHole refuses fewer than 3 corners and a polygon of no area itself; a polygon off the face's plane, crossing
    its outline or inside another hole is refused by the commit's validation, as `Invalid (LoopIntersection) at
    face <key>`;
  - `box` and `prism` share `make`'s inputs but the arrays and ids (`kShapeInputs`), and refuse in their own names
    ("ubertopo.complex.box: …"). `prism`'s sides are 3 to 1,398,101, what one positions Bytes holds.
- **The commands nest the operator's transaction** inside the session's: the editor's savepoints nest, so the
  operator's own `begin` and `commit` are inner ones, and the validation runs once, at the session's commit. A
  refusal names the operator's issue when it has one, and otherwise what `edit_status_at` finds in the report.
- **Claim 58 holds:** `make_face` takes a face's id again in the transaction that killed it; the moved top keeps its
  key and its `weight` (`test_ops_extrude`).
- **Global validation is quadratic in a face's corners:** a prism of 10,000 sides validates at Global in 32 s (its two
  caps; 0.5 s for 1,000 sides), and builds in 60 ms. `test_ops_primitives` checks the big prism at the
  Combinatorial level and the 1,000-sided one at Global. An edit of such a cap validates the cap at its commit; not
  measured.
- **Two test mistakes worth knowing** (UberTopo `docs/debugging.md`): ids read from Bytes into `PersistentId{hi, lo}`
  have their halves swapped, because `Hash128` declares `lo` first; and coredcc refuses a NaN Vec3 at `set`, so the
  command's own finite check is reached only by infinity.
- **forgedcc's TS:** `box(ctx, size, opts)`, `prism(ctx, {sides, radius, height}, opts)` (makeComplex's options and
  result), `extrude(ctx, name, faces, offset, {seed, expectVersion})` (an `Extruded` with the four id lists and the
  version) and `cutHole(ctx, name, faceKey, polygon, {seed, expectVersion})`. `house.test.ts` builds a two-storey
  house with six openings and a chimney, checks its keys across two documents, a refused crossing hole and undo, and
  renders it before and after the openings when the GPU is on (`forgedcc_script_geometry` now gets the shaders).
- **A refused edit moves the version:** the complex's version stamps column writes, and the rollback writes the
  columns back, so after a refusal nothing has changed but the version has (5926 to 9140 for one refused hole). The
  journal adopts it, so undo is unaffected. A script that catches a refusal reads the version again before its next
  `expectVersion`; `OperatorOptions.expectVersion` says so.
- **Run locally:** `test_ops_primitives` (0.6 s), `test_ops_extrude`, `test_ops_hole`, `test_dcc_ops`, and again
  `test_dcc_make`, `test_dcc_commands`, `test_dcc_positions`, `test_dcc_columns` and `test_dcc_occupancy` (the shared
  headers changed), all passing; `forgedcc_script_geometry`, 22 cases passing in 18 s, 7 of them the house's render
  on WARP. UberTopo `10dd070`, pushed with `[ci full]`.

### Stage 7 (2026-12-23)
- **Built as §3.10 says,** with these differences:
  - one provider template, `ObjectProviderOf<Saves>` (`C:bind/foreign_object.cc`). The saving one,
    `SavedObjectProvider`, adds `serialize`, `deserialize` and `duplicate`; `foreignType()` knows both;
  - in C++, `save(key, sink)` writes to an `ObjectBytesSink` through the facade `objectBytesWrite` (GeometrySink's
    pattern), and `load(bytes, version)` gets a `ScriptBytes`. TS's `save` returns a Uint8Array and `load` gets one;
    the adapter copies them in 64 KiB parts. `registerForeignObjectType` takes the `version`;
  - the payload is a layout number (1), the parent through `BlockWriter::ref`, the flags, the locks, the channel count
    and the channels, then the script's bytes as one blob. The spec's `version` is the payload's, so a file newer
    than the type stays placeholders, by coredcc's own loader;
  - after `load`, coredcc writes the channels back with `writeChannels`, and keeps the parent, flags and locks
    without telling the host (`setParent` and the like aren't called). `script-hosts.md` says a host that needs them
    saves them too;
  - a key that `load` returns and an object already has is refused without a release, since a release would drop
    that other object; a new key whose `writeChannels` fails is released;
  - the refusal of a type without the slots comes from `BlockTypeInfo::saveHint`, a new field that a save appends to
    the type's name: "js.plain (its spec has no save and load)".
- **G30:** each of the three registrations asks `checkOwner` before registering anything (an object type for both
  its ApiRegistry and BlockTypeRegistry names). Without the check, `test_bind_strict_types` fails the way G30
  predicted: "interfaces are registered for 'guard.o' already".
- **Claim 60 holds:** `load` runs as a slot while a load fills the library, and in a duplicate. A coredcc call inside
  it is Busy (`object_save.test.ts`).
- **Placeholders:** a document loaded before its kit has MissingType placeholders that name the kit
  (`listPlaceholders`), and `resolvePlaceholders` makes them objects. A throw in `load` leaves placeholders too, which
  a save writes back byte for byte.
- **§3.11:** done but for the groups' line, which waits for stage 8. forgedcc's `host.h` comment was right already
  (stage 3). The RerunSafe text names `BlockTypeInfo::setUndo`, which is how a complex's members run
  `ubertopo.complex.set`; its `undoGroup` clause comes with stage 8.
- **Run locally:** `test_bind_object_save`, `test_bind_strict_types`, `test_bind_object`, `test_bind_geometry`,
  `test_bind_kits`, all passing; `spike_napi`, 175 cases in 9 s; `forgedcc_script_geometry`, 25 cases in 21.5 s.
  `spike_napi` first skipped, because coredcc's `tests/wasm/node_modules` predated coredcc `4e591cc`
  (`docs/debugging.md`). coredcc `a336552` and UberTopo `1fc7b77`, pushed; coredcc's CI dispatched on the branch
  (D12, run 51337167007), not watched.

### Stage 8 (2026-12-23)
- **Built as §3.12 says,** with these differences:
  - coredcc's facades are `beginGroup`, `endGroup`, `rewindGroup` and `groupDepth`; TS has `cdcc.undoGroup`,
    `cdcc.groupDepth` and `cdcc.closeGroups`. The last is new: it rewinds and closes every open group, which
    forgedcc's `recover` needs, since an outer group can't be rewound from inside a new `undoGroup`;
  - a throw in `undoGroup`'s body first cancels an interactive command the body left open, since `rewindGroup` is
    Busy while one is. If the rewind fails, the throw is a `SuppressedError` (`error` the rewind's, `suppressed` the
    body's). A body that returns a promise is rewound and refused;
  - inside a script command's exec, the refusal is the slot gate's: Busy, "beginGroup: not from a script's
    coredcc::Command.exec". The plan expected the executor's FailedPrecondition, which only a native command's exec
    gets;
  - `withInteractive(ctx, id, inputs, body)` takes the command's id and inputs, as `cdcc.beginInteractive` does, not
    an invocation's text. `recover(ctx)` returns what it found: `{cancelled, groups}`;
  - coredcc's cases are a suite of their own, `tests/wasm/undo_group.test.ts`, since no existing suite is about the
    history. `spike_napi` runs it;
  - hostGate is tested from a script object's `read` during `evaluateScene`, not from `geometryFill`, which only a
    render calls. The gate treats every model slot alike;
  - `hostGate` in forgedcc's facades (G20) and the spike facades' `runUndoable` (G1) were built at stage 3.
- **A bug the plan didn't foresee:** coredcc registers `core.group` at the first `beginGroup`, in the caller's kit
  scope. Under forgedcc's strict kits a script's first group was refused ("'core.group' is registered outside a
  kit"). It is now registered in a `CoreKitScope`, as `core.property.set` is; `test_bind_kits` checks it, and coredcc's
  `docs/debugging.md` has the entry.
- See docs/scripting-geometry.md for **the guide**.
- **CI:** stage 7's coredcc run failed `native-msvc-debug` on MSVC's C4458 in `test_bind_object_save` (a local named
  `key` hid a member), fixed in coredcc `d27b842`. The stage 8 run, at the same fault, was cancelled. The run at
  `d27b842` (51340090379) passed every job, both MSVC builds included. forgedcc `4aa9d00` fails MSVC on that
  warning (run 51337432202), and `d3b4cee` pins the fix.
- **Run locally:** `spike_napi`, 181 cases in 9 s; `forgedcc_script_geometry`, now with `steps.test.ts`, in 29.5 s;
  `forgedcc_smoke` in 43.5 s; `test_bind_kits`; `test_bind_object_save` again after the fix. Not run:
  `node tools/s3.mjs native-clang-release --full`, which wouldn't fit in the hour's test budget; CI runs the rest.

### The merge (2026-12-23)
- **After the owner's review** ("ok looks good, do the merges"), as D11 says: no PRs, merged by this session.
- **Merge commits, not rebases:** both masters had moved, and forgedcc's stage commits pin the branches' commits, which
  a rebase would leave off master.
  - **coredcc `ee1aa47`:** coredcc's master had one commit, `40ec190`, which adds two lines to the strategy saying that
    this session edits the strategy. No conflict; the merge differs from `d27b842` by those two lines only, so its code is what CI passed.
  - **UberTopo `943f5e7`:** master had seven commits of its clearance plan (`clearance`, `thickness` and
    `thicknessAt`, with their tests). `docs/debugging.md` conflicted, as both sides added entries at its end; both are
    kept. `register_complex`'s list of commands gained master's three. The pointer
    `docs/plans/2026-12-22-script-geometry.md` says done.
- **Checked on the merged code:** a build of `forgedcc_napi` and the dcc tests, then `test_dcc_commands`, `_datapath`,
  `_members`, `_views`, `_make`, `_positions`, `_columns`, `_ops`, and master's `_clearance` and `_thickness`, which now
  build with this task's code; `forgedcc_script_geometry` (28.7 s) and `forgedcc_smoke` (43.5 s). All passed.
  UberTopo's and coredcc's CI run on the push to master.
- **forgedcc pins the masters' commits.** The branches stay on GitHub: forgedcc's earlier commits pin commits on them,
  which the merges also put on master.
- **CLAUDE.md's exception for this task is removed:** UberTopo and coredcc are again changed only by their own
  sessions.

