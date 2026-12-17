# Build policy: tests compile only in RelWithDebInfo

## Why
- `build/native-clang` is 25 GB. Debug PDBs are 11.3 GB of it (RelWithDebInfo PDBs: 5.3 GB); Debug objects,
  executables and libs add 5.4 GB more. coredcc's and UberTopo's test executables (built here through
  `UBERTOPO_COREDCC_TESTS`) are most of the executables.
- Owner decision, 2026-12-16: tests are compiled in RelWithDebInfo only, in forgedcc, coredcc and UberTopo.
- Owner decision, 2026-12-16: **`test_dcc_guard` stays a Debug test** (its death cases need the write guard,
  which is on in Debug only). The policy covers every build preset (`native-clang`, `native-msvc`, and coredcc's
  wasm presets), not only `native-clang`.
- Owner decision, 2026-12-16: the `auditLookups` check needs a test compiled in Debug; that goes in each
  repository's CLAUDE.md.

## Policy
- Libraries, `forgedcc.node` and the coredcc/UberTopo libraries still build in Debug (for debugging, and the
  write guard / `auditLookups` code paths that only Debug compiles).
- Test executables are not built by `--config Debug` (not in `all`), and their ctest entries are registered for
  RelWithDebInfo only (`CONFIGURATIONS RelWithDebInfo`), so `ctest -C Debug` does not look for them.
- A test one wants to debug in Debug is built by naming it: `cmake --build ... --config Debug --target <test>`.

## Mechanism (forgedcc)
- `cmake/ForgedccTestPolicy.cmake`:
  - `forgedcc_add_test(NAME n ...)`: `add_test` plus `CONFIGURATIONS RelWithDebInfo`.
  - `forgedcc_test_targets(<targets>)`: sets `EXCLUDE_FROM_ALL` to `$<NOT:$<CONFIG:RelWithDebInfo>>`
    (per config; Ninja Multi-Config only, which is the only generator these presets use).
  - `forgedcc_apply_test_policy_to_directory(<dir>)`: for coredcc's and UberTopo's directories (which we do not
    edit): every EXECUTABLE target in the directory tree that is registered as a test command gets the same
    exclusion. The tests' `CONFIGURATIONS` come from `ctest -C` at test time (see below).
- `tests/CMakeLists.txt` and `spikes/s2`: every `add_test` becomes `forgedcc_add_test`, every test executable
  goes through `forgedcc_test_targets`.
- For coredcc's and UberTopo's ctest entries (registered in their own files, so their `CONFIGURATIONS` are not
  ours to set): the test presets for Debug no longer exist; `native-clang-debug` test/`s3` presets are removed
  or become build-only. Their tests are run from RelWithDebInfo only.

## Exceptions and what is lost
- Exception: `test_dcc_guard` (UberTopo's) is built in Debug as well as RelWithDebInfo (it has no death
  cases there, and still passes). The root exempts it by name; the Debug test presets filter to it
  (`-R ^test_dcc_guard$`), because coredcc's and UberTopo's ctest entries carry no `CONFIGURATIONS`.
- `SceneSettings::auditLookups` is on in Debug builds of the host only (`host.cc`'s `makeContext`). With no
  Debug tests nothing runs it. To check it, compile a test in Debug by naming the target
  (`--config Debug --target <test>`) and run it. Written in CLAUDE.md ("Build and test").
- `tools/s3.mjs`: Debug preset runs only the Debug-exempt tests (`test_dcc_guard`); the `-LE long` handling and the
  FP report stay for the configs they apply to.

## Status of coredcc and UberTopo (2026-12-16)
- forge-planner declined to change coredcc yet: `testapp_napi` and `napi_load_nw` run only in `native-clang-debug`,
  `spike_ts` and `testapp` only in `wasm-st-debug`, so they would need to move first.
- The owner (relayed by forge-planner) asked coredcc and UberTopo to try first a shared library for their tests
  (coredcc plan `docs/plans/2026-12-16-tests-on-a-shared-library.md`), so the policy is not applied there while
  that runs. Facts it gave: 16,228 external symbols against the DLL limit of 65,535; type identity by a header
  static's address (`Runtime::ext<T>`, `TypeKeyHolder<T>::key`) breaks across a DLL.
- Owner, to this session: forgedcc keeps this policy meanwhile. Its root-level exclusion of coredcc's and
  UberTopo's tests relies on the same-named-test rule; forge-planner will say before a target breaks it.
- Open: which `ubertopo-*` session gets the request (not sent).

## For forge-planner (coredcc)
- Adopt the same policy in coredcc's own presets: tests only in RelWithDebInfo, test executables excluded from
  Debug's `all`, `add_test(... CONFIGURATIONS RelWithDebInfo)`.
- Add the `auditLookups`-needs-a-Debug-test note to coredcc's CLAUDE.md (if coredcc has such a check).
- Until then forgedcc excludes coredcc's test executables from Debug from its own root (no edit to coredcc).

## For ubertopo-* (Track B)
- Same, for UberTopo's presets and tests, including the `UBERTOPO_COREDCC_TESTS` path, keeping `test_dcc_guard`
  in Debug.
- Add the note to UberTopo's CLAUDE.md that the `auditLookups` check needs a test compiled in Debug.

## Result (2026-12-16, configure-only tree, CMake 4.3.1)
- Debug `all`: 2 executables (`coredcc_gen_ts`, `test_dcc_guard`). RelWithDebInfo `all`: 408, as before.
  `ctest -N -C RelWithDebInfo`: 547 tests, as before. `-C Debug -R ^test_dcc_guard$`: 1.
- Not measured: the size saving (needs a full rebuild; the existing 25 GB folder is another session's).

## Measured size (forgedcc-1, 2026-12-16, at UberTopo `4bada63`, coredcc `a1b0e39`, litestl `1091b54`)
- Each from an empty `build/native-clang` (`build/deps`, 0.6 GB, kept), `s3.mjs` with 3 jobs.
- **Before this policy** (tests in Debug, `native-clang-debug` only): 17.4 GB. PDBs 11.6 GB (425 files), objects
  2.7 GB, executables 2.0 GB, libraries 0.8 GB.
- **With it:** `native-clang-release` (558 of 558, 43.5 min), then `native-clang-debug` (`test_dcc_guard`, 1.4 min):
  - RelWithDebInfo 15.4 GB, Debug 1.9 GB: **17.4 GB in all, no saving.**
  - PDBs 11.8 GB (432 files), objects 2.5 GB, executables 1.5 GB, libraries 1.2 GB.
- **Why:** a RelWithDebInfo test PDB is nearly as large as a Debug one (425 files, 27 MB on average). Every test
  executable links coredcc and litestl statically, so each PDB holds their whole debug info:
  - coredcc's tests: 266 PDBs, 6.7 GB.
  - UberTopo's tests: 143 PDBs, 3.9 GB.
  - forgedcc's: 10 PDBs, 0.5 GB (about 94 MB each; `forgedcc.pdb` 96 MB).
  - The 5.3 GB of RelWithDebInfo PDBs in "Why" was measured when RelWithDebInfo had built fewer tests.
- **What shrinks it:** the tests linking one shared library, which the owner had coredcc and UberTopo build for
  forgedcc (their plans `2026-12-16-tests-on-a-shared-library`). Both are off by default in a subdirectory.
  - forgedcc turns on `COREDCC_TEST_SHARED` (PR 11). The same two runs from empty: **11.7 GB** (RelWithDebInfo
    9.7 GB, Debug 1.9 GB); PDBs 6.7 GB, executables 0.8 GB. The RelWithDebInfo suite took 26.5 min, not 43.5.
  - `UT_TESTS_SHARED` too, from the UberTopo `5180129` pin (it failed under Ninja Multi-Config before): **9.2 GB**
    (RelWithDebInfo 7.3 GB, Debug 1.9 GB); PDBs 4.6 GB, executables 0.5 GB. The RelWithDebInfo suite took 14.7 min.

## Claims to falsify
- C1: `EXCLUDE_FROM_ALL` with a `$<CONFIG:...>` expression works per config in Ninja Multi-Config (CMake 4.3).
- C2: `CONFIGURATIONS RelWithDebInfo` makes `ctest -C Debug` skip the test, and `-C RelWithDebInfo` list is
  unchanged from today's.
- C3: Other targets (the addon, libraries) do not depend on a test executable, so excluding tests breaks no
  Debug build.
- C4: Walking coredcc's/UberTopo's directory tree from the root can find their test executables reliably.
- C5: Nothing (CI workflows, `s3.mjs`, docs) requires Debug test runs to pass.

## Pressure test (fresh subagent, 2026-12-16)
- C1 survived: per-config `EXCLUDE_FROM_ALL` works on Ninja Multi-Config only; `--config Debug --target t` still
  builds an excluded target. Change: configure fails on any other generator.
- C2 survived, with a caveat: tests of coredcc/UberTopo have no `CONFIGURATIONS`, so `ctest -C Debug` lists them
  and the executable ones fail "Not Run". Change: the Debug test preset filters to the Debug-exempt tests
  (`-R ^test_dcc_guard$`); nobody runs bare `ctest -C Debug`.
- C3 survived: no non-test target depends on a test executable. `coredcc_gen_ts` (used by `napi_load`) and
  `host_probe` are tools, not tests, and stay in Debug.
- C4 broke as worded: whether an executable is a test command can't be read from CMake. Change: a test executable
  is an EXECUTABLE target in the extern directory trees with a same-named test (true for all of coredcc's and
  UberTopo's: `ut_test`, `coredcc_test`); benches (`bench_*`, `ut_uvlab`) are excluded by name too. A configure-time
  check fails if a `test_*` executable is left unexcluded, so a changed naming convention is noticed.
- C5 broke: `.github/workflows/ci.yml` runs `s3.mjs native-clang-debug`; `s3.mjs`, `docs/building.md`, CLAUDE.md and
  the presets describe Debug test runs. Changed: all updated (see Mechanism).
- Existing Debug output is not shrunk by this: delete `build/native-clang/**/Debug` once (the owner's folder, not
  done by this change).
