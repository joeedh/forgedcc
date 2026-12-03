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
| C3 | Neutral material, light and camera blocks | §4, §6 | A1 (on coredcc `2f98aab`) | todo; a kit of its own (see "For the next coredcc pin"); its names, descriptions and errors follow "Visual design" below |
| C4 | Shading networks | §8 | A6 | todo |
| D1 | path.ux: model hook, drag signals, unit text | §12 | — | todo; not a design task ("Visual design" below) |

## UberTopo `e26425f` (pinned 2026-12-02)
- Taken with coredcc master `b2b1d84`, which it names as `UBERTOPO_COREDCC_TAG`; litestl stays `ef4af79`.
- What it brings, from ubertopo-1:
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
- **`20a316f` on `delegated-undo`** (ubertopo-1, 2026-12-02): pins coredcc master `26a6f59` (D5, a failed undo
  rolls forward); litestl stays `ef4af79`. UberTopo's suite passes there: 83 of 83 in Release, and 82 of 82 in
  Debug without `test_daylit_road`. Not needed now, since `e26425f` with `b2b1d84` still works; take this one at
  the next move.
- **Newer: `31fed32` on `delegated-undo`** (ubertopo-1, 2026-12-02), with coredcc `82c9899`; litestl stays
  `ef4af79`. Release 83 of 83, Debug 82 of 82 without `test_daylit_road`. Take this one instead of `20a316f`.
  - Datapath-undo D0 to D6 are done (D7 deferred).
  - Slider drags on a complex: `ubertopo.complex.drag` (Interactive, input `block`). Call `beginInteractive` when
    the drag starts and `coredcc::writeInteractive(ctx, path, value)` each tick (any paths of that complex; all
    are kept). Commit on release and cancel on Escape: one undo step per drag. `ubertopo_kit()` registers it.
  - Undo and redo check every `EditCommand` first. A complex whose history was lost (an outside write, a cleared
    journal, an uncommanded commit) makes undo return ok with a notice (`history.lastNotice()`) and a barrier,
    instead of failing and clearing the journal. A host's undo UI shows `lastNotice()` when it isn't empty
    (Track D, when the window has undo).
- **litestl master is at `c2b75dd`** (forge-planner, 2026-12-02), three commits after `ef4af79`. It reaches
  forgedcc only through UberTopo's gitlink, so moving it is ubertopo-1's step.
  - `6571a5b`: `util/alloc` aborts when memory runs out, and `tryAlloc` returns null. Checked 2026-12-02: forgedcc
    never calls `tryAlloc` and checks no `alloc::New` result for null, so nothing changes.
  - `d9acec7` and `c2b75dd`: WASM binding fixes (a descriptor cache per module; views refreshed after
    `LSTL_GetBindingInfo`). forgedcc has no WASM build.
- **API change on UberTopo master `60bf334`, `5df372e`** (ubertopo-b7, 2026-12-02). A pin that includes it
  breaks the build until this is done:
  - `FaceTess::build` returns `topo::TessStatus`, not `bool`. `render/extract/complex_source.cc:53` must compare
    with `topo::TessStatus::Ok`. Count the other values (`BadLoops`, `NoAxis`, `NotProjectable`,
    `HoleOrientation`) per reason in the skipped faces; `tess_status_name()` gives their text.
  - `bvh_stamps` / `BvhStamps` are now `tess_stamps` / `TessStamps` (`face_tess.h`). forgedcc doesn't use them.
  - New, optional: `topo::TessCache<C>` (`topo/tess_cache.h`) keeps each face's triangles between edits, and
    `update(k, faces)` returns only the faces whose entry changed. The extractor may move onto it (C2's plan,
    "For ubertopo-ee"). Take copies on the owning thread.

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
| coredcc | `b2b1d84` | master | UberTopo's `UBERTOPO_COREDCC_TAG` at `e26425f` (configure checks it); kits (A1) |
| UberTopo | `e26425f` | `delegated-undo` | the dcc adapter, `Spatial`, `newObject` with the frame origin, `ubertopo_kit()` |
| litestl | `ef4af79` | master | UberTopo's gitlink (`extern/UberTopo/source/litestl`), the image's one litestl |
| node-api-headers | 1.5.0 | — | litestl's pin (`tools/node-api.json`) |

## For the next coredcc pin
- **Kits (A1), coredcc `2f98aab`** (forge-planner, 2026-12-01; coredcc `docs/kits.md`, plan
  `docs/plans/2026-12-01-a1-kits.md`, "For forgedcc's session"). In the pin since `b2b1d84` (2026-12-02); the host
  doesn't use kits yet. Nothing was needed to take the pin, since a host that isn't strict behaves as before.
  - What changes: `apiCatalog`'s JSON gains a top-level `kits` and `kit` on each struct and command (forgedcc
    compares no catalog text); `Runtime::validateAll()` fails while a kit scope is open or a kit is loading or failed.
  - Then, in `host.cc`'s `makeContext`: the root struct, root owner and what forgedcc registers become the kit
    `forgedcc` (coredcc's `register*` calls inside it still open `core` scopes, so they stay `core`'s).
  - UberTopo is loaded through its `KitDef`, `rt.kits().add(ubertopo::dcc::ubertopo_kit())`, instead of
    `register_complex` (supplied in UberTopo `e26425f`, 2026-12-02).
  - `forEachUnowned` lists what is left; then `rt.kits().setStrict()`.
  - The host declares `addHostFeature("forgedcc.gpu")` before loading kits when a device exists.
  - C3's blocks are a kit of their own from the start; a part that needs the GPU is its own kit with
    `.needs("forgedcc.gpu")`.

## Process
- Plans go in `docs/plans/`, are committed, and are pressure-tested by a fresh agent before work starts.
- Requests to another repository are written in the plan under a heading naming that session, and the
  session is messaged with a pointer.
- Work is on master until parallel worktrees start; after that, every change is a branch and a PR.

## Known failures elsewhere
- coredcc's `test_lib_library_hostile` segfaults about 1 run in 20 in clang-cl Debug, after its last printed check
  (CI run 46766542852 on coredcc `fa5278c`; 2 of 40 locally on `b905577`; none under lldb or in RelWithDebInfo).
  Reported to forge-planner 2026-12-01. A red `native-clang-debug` with only this test failing is this.
  forge-planner found it is an access violation when the machine is out of commit (about 180 MB peak in Debug);
  coredcc is adding a crash report to its test support. Meanwhile forgedcc runs it with `RUN_SERIAL` (root
  `CMakeLists.txt`). From coredcc `4283674` a crash prints its cause on stderr; send that stderr to forge-planner.
