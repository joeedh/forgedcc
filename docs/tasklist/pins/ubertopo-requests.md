# What forgedcc asked UberTopo for with a pin

Every item here is done and pinned. New requests go in [the task list](../../tasklist.md#for-the-next-ubertopo-pin) and move here when they are done.

- The text is as it was in the single task list. "Above", "below" and section names in quotes mean that list:
  "For the next UberTopo pin" is [here](../pins/ubertopo-requests.md), "For the next coredcc pin" [here](../pins/coredcc-changes.md),
  "Known failures elsewhere" [here](../known-failures.md), and "Visual design" is in [the task list](../../tasklist.md#visual-design).

## For the next UberTopo pin
- **For UberTopo (2026-12-28): a clicked part's row.** A script can't ask which row of a table made a picked lamp or camera. UberTopo knows it (`copy_of`),
  but its `GeneratedFace` has no member for it.
  - Done in UberTopo `37c08a5` (2026-12-29, [UberTopo#56](https://github.com/joeedh/UberTopo/pull/56)) and pinned: `rowKey` and `copyRowKey`. `rowsOf` finds the rows with them.
- **For UberTopo (2026-12-27): a call that changes nothing leaves an undo step.** Run `cutBands` or `triangulate` twice: the first undo afterwards does nothing.
  - It needed a way in coredcc for a command to say so: [coredcc#29](https://github.com/joeedh/coredcc/pull/29).
  - Done in UberTopo `95522a9` (2026-12-28, [UberTopo#44](https://github.com/joeedh/UberTopo/pull/44)), also for `setOccupancy` and `setOccupancyAt`, and pinned: see
    "UberTopo `95522a9`" in [the task list](../../tasklist.md#pins). `tests/node/steps.test.ts` has all four.
- **For UberTopo (2026-12-27): `cutBands` refuses an edge that leans by a rounding step,** with `NotOnEdge`.
  - Example: a sheet with the corners (4, 0, 0), (8, 0, 0), (8, 4, 0) and (4 - 4.44e-16, 4, 0), cut along y at 1 and 3. With 4 + 4.44e-16 it works.
  - Done in UberTopo `32e4d42` (2026-12-28) and pinned: see ["UberTopo `ba8706a`"](from-2026-12-24.md#ubertopo-ba8706a-pinned-2026-12-28-its-master). `tests/node/bending.test.ts` has the example.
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
