# S3: one native image as a `.node`

- Status: done, 2026-12-01 (see "Outcome" at the end). CI is green on all three presets, MSVC included.
  Draft 2 was revised after one pressure test.
- Date: 2026-12-01.
- Strategy: coredcc `docs/plans/2026-12-01-dcc-host-integration-strategy.md`, §5 ("One native image") and §14
  (spike S3, Track C step 1).

## The question
Does one native image with all of coredcc, UberTopo and one litestl build as a `.node`, load under plain Node,
and pass coredcc's whole test suite under UberTopo's floating-point flags?

## What exists (read in code, 2026-12-01)

### UberTopo's `delegated-undo` branch (`C:\dev\UberTopo-delegated-undo`, head `bbaca1c`)
- 20 commits ahead of master `c541e05`, 0 behind. **Not pushed yet**: its owner (ubertopo-1) pushes once the
  owner of the repositories allows it.
- Its root `CMakeLists.txt` can add coredcc:
  - `UBERTOPO_COREDCC=ON` adds coredcc after litestl, from `UBERTOPO_COREDCC_DIR` (a checkout; a relative path
    is taken from UberTopo's source directory) or by `FetchContent` at `UBERTOPO_COREDCC_TAG` = coredcc
    `860deee`.
  - It forces `COREDCC_LITESTL_SYSTEM=OFF`, and `COREDCC_BUILD_TESTS` follows `UBERTOPO_COREDCC_TESTS`.
  - coredcc is added from UberTopo's directory, so UberTopo's `add_compile_options(/fp:precise)` reaches every
    coredcc target (checked by a CMake probe). In P6b coredcc was a sibling and had no FP flag.
  - `if (NOT TARGET util) add_subdirectory(source/litestl)`: a host may supply litestl (added in `bbaca1c`, at
    forgedcc's request).
  - It sets `cmake_minimum_required(VERSION 3.20)`, and litestl 3.15. So policy CMP0126 is OLD in both, and a
    `set(X ... CACHE ...)` there removes a normal variable of the same name that a parent set, on the first
    configure only.
- `ubertopo_dcc` is an INTERFACE target over `ubertopo_topo` and `coredcc_command`.
  - `dcc::register_complex(rt)` registers the `ubertopo.Complex` block type (`double` only), its datapath structs
    (`ubertopo.Complex`, `ubertopo.Face`, `ubertopo.Vertex`, the face column `weight`) and the command
    `ubertopo.complex.set`.
  - `dcc::create_complex_block<C>(lib, name, Complex<C>)` makes a block, and `dcc::complex_ref` a pointer to it.
  - Its tests build a box with a test-only `GridBuilder` over the public `Builder`. Before making the block they
    add the face column `weight`, call `topo::register_column_types()` in `main`, and set `BlockFlags::Root`.
- No `throw`, `try`, `catch`, `dynamic_cast` or `typeid` in `source/ubertopo`. All 148 `.cc` files pass a
  syntax check with `/GR- /EHs-c- -D_HAS_EXCEPTIONS=0` (pressure test).
- litestl's `attr/CMakeLists.txt` turns its write guard (`LITESTL_WRITE_GUARD`) on only when
  `CMAKE_BUILD_TYPE` is `Debug`. Under Ninja Multi-Config that variable is empty, so the guard is off in every
  configuration, and `test_dcc_guard`'s death cases compile out.
- UberTopo's tests labelled `long` include `test_daylit_road`, about 1420 s in Debug against a 1500 s limit
  (UberTopo `docs/debugging.md`). UberTopo's tests have no shim that turns the CRT's dialogs off.
- litestl's own tests use `dynamic_cast` (`tests/test_attr_write_guard.cc`); they are off unless
  `UT_LITESTL_TESTS`.

### Pins that go together
- coredcc `860deee`: the head of PR #5 (`ubertopo/collection-find`), stacked on PR #3. UberTopo needs PR #5's
  `CollectionAccessor::find` and `CommandExecutor::innermost`: against PR #3's head, `test_dcc_datapath.cc` and
  `test_dcc_guard.cc` don't compile. Its own `extern/litestl` gitlink is `c88ed58`.
- litestl: UberTopo's gitlink `4343bc1` (litestl master). `c88ed58` is an ancestor, and `c88ed58..4343bc1` is
  three `attr` commits that touch no TypeScript.
- The submodule gitlinks on the master branches must all name one litestl commit. Local checkouts may drift while work is in flight, and converge
  when their PRs merge (owner, 2026-12-01).
- When PRs #3 and #5 merge, UberTopo moves its tag to master, and forgedcc follows.

### coredcc as a library in someone else's build
- `CoredccNapi.cmake` must be included **before litestl is added**: it points litestl's `binding_napi` at the
  node-api headers (`LITESTL_NODE_API_HEADERS`). In UberTopo's layout, litestl is added first.
- `coredcc_napi_addon()` adds `${PROJECT_SOURCE_DIR}/source/coredcc/bind/napi/delay_load.cc`. Called from
  another project, `PROJECT_SOURCE_DIR` is that project's, so the path is wrong outside coredcc.
- coredcc turns exceptions and RTTI off (`coredcc_disable_exceptions_and_rtti`) only when it is the top-level
  project, and includes `CoredccCache.cmake` (the shared sccache) only then too.
- A host with C++ block types builds its own addon and document. `openDocument()` (coredcc.node's
  `ScriptDocument`) has coredcc's types only. The test app's `Host` (`source/coredcc/testapp/host.cc`) is the
  pattern: Runtime, Library, history, executor, Context and tools in one object, bound with `BIND_FUNCTION`
  into a `BindingManager` that starts from `script::addBindings`.
- coredcc's TS layer imports generated code (`coredcc-gen/coredcc/*`). `bind/ts/gen.ts`, run against an addon,
  writes it. `tests/wasm/run.mjs` shows the steps: generate, alias `coredcc-gen`, `coredcc-script` and
  `@litestl/typescript-runtime`, bundle with esbuild.
- coredcc's suite at `860deee`, as ctest entries (about 176):
  - 161 `coredcc_test` executables (`test_bind_napi_scan` and `test_compile_embed` among them), `matrix_ops`,
    and four compile-fail tests, each two entries;
  - `warning_probe` and `status_nodiscard`, registered only when `COREDCC_WERROR` is on. UberTopo's layout
    forces `COREDCC_LITESTL_SYSTEM` off, and coredcc refuses `COREDCC_WERROR` on with it;
  - `host_litestl_config_werror_ON` and `_OFF`: they configure `tests/host`, which adds coredcc's own
    `extern/litestl`;
  - N-API: `napi_load` (Node), `spike_napi` (`npm ci` in `tests/wasm`), `napi_load_nw` and `testapp_napi`
    (NW.js, `pnpm install` in `apps/testapp`), on coredcc's own `coredcc.node` and `coredcc_testapp.node`.
    Without their dependencies the last three exit 77, which ctest counts as "not run", not as a failure.
    coredcc's gate counts it as a failure (`tools/gate.mjs`, `judge()`).
  - `spike_napi` (`tests/wasm/run.mjs`) and `testapp_napi` (`apps/testapp/build.mjs`, `tsconfig.json`) take
    litestl's TypeScript runtime from coredcc's own `extern/litestl`.

## Design

### Layout
```
forgedcc/
  CMakeLists.txt          the root: flags, node-api headers, testing, then UberTopo (which adds litestl, then coredcc)
  CMakePresets.json       native-clang and native-msvc, Ninja Multi-Config, -debug and -release
  cmake/ForgedccCache.cmake   the shared sccache, ported from coredcc's CoredccCache.cmake
  extern/UberTopo         submodule; its source/litestl is the image's litestl
  extern/coredcc          submodule; UBERTOPO_COREDCC_DIR points here
  source/forgedcc/host/   the host: document, bindings, the box
  source/forgedcc/napi/   forgedcc.node's init
  tests/node/             the smoke test under plain Node (package.json: esbuild, typescript)
  tools/                  devshell.cmd, cache.mjs, checkout.mjs, install-node-api.mjs, fp-report.mjs, s3.mjs
```

### Submodules
- `extern/UberTopo` and `extern/coredcc`, then `source/litestl` inside UberTopo. Never `--recursive`:
  coredcc's own `extern/litestl` stays uninitialized, so nothing can build from a second litestl by accident.
- For the tests that need coredcc's `extern/litestl` (`host_litestl_config_*`, `spike_napi`, `testapp_napi`),
  `s3.mjs` first runs them with it uninitialized and records the result. Then it initializes it at coredcc's
  gitlink and runs them again. The report says those runs tested a second litestl checkout, not the image's.

### The root CMake file, in order
1. `project(forgedcc C CXX)`, C++20, `CMAKE_EXPORT_COMPILE_COMMANDS`.
2. The shared cache (`ForgedccCache.cmake`), before any target. It sets `CMAKE_MSVC_DEBUG_INFORMATION_FORMAT`
   to `Embedded`, which reaches UberTopo's and litestl's directories too (probe).
3. Exceptions and RTTI off for every target (the same three lines as coredcc's macro), before anything is added,
   so `_HAS_EXCEPTIONS` agrees in every translation unit (probe: it reaches every subproject).
4. `/INCREMENTAL:NO` for link.exe, as coredcc does (LNK1235 after rebases).
5. `enable_testing()`. Without it at the root, ctest finds no tests.
6. Cache variables, each `CACHE ... FORCE` because of CMP0126:
   - `LITESTL_NODE_API_HEADERS` and `COREDCC_NODE_API_HEADERS`: forgedcc's `build/deps/node-api-headers`
     (`tools/install-node-api.mjs`, ported), so that UberTopo's litestl configures `binding_napi`;
   - `UBERTOPO_COREDCC_DIR`: `${CMAKE_CURRENT_SOURCE_DIR}/extern/coredcc`, absolute;
   - `LITESTL_WRITE_GUARD`: ON in both configurations, since one build folder serves both and litestl's default
     reads `CMAKE_BUILD_TYPE`. Recorded as a departure from UberTopo's own release builds.
   - Options: `UBERTOPO_COREDCC`, `UBERTOPO_COREDCC_TESTS`, `COREDCC_NAPI` ON; `COREDCC_WERROR`,
     `UT_LITESTL_TESTS` OFF.
7. `add_subdirectory(extern/UberTopo)`, then checks that stop the configure:
   - coredcc came from `extern/coredcc`, not a FetchContent clone (`coredcc_SOURCE_DIR`, and no
     `_deps/coredcc-src`);
   - `UBERTOPO_COREDCC_TAG` equals the `extern/coredcc` submodule's commit;
   - `binding_napi` exists.
8. forgedcc's own FP flags: the same `/fp:precise` that UberTopo sets in its directory, because forgedcc's
   targets are outside that directory.
9. The CRT's dialogs off in UberTopo's test executables: coredcc's `tests/support/no_dialogs.cc` added to each
   target in UberTopo's tests directory (`BUILDSYSTEM_TARGETS` of that directory). This is only in forgedcc's
   build; it changes nothing in UberTopo.
10. `source/forgedcc`, then `tests/`.

### The host and `forgedcc.node`
- `forgedcc::Host`, on the test app's pattern:
  - a Runtime with coredcc's scene types and commands, graph commands, drivers and built-in tools, plus
    `topo::register_column_types()` and `ubertopo::dcc::register_complex`;
  - a Library, a `LinearHistory`, a `CommandExecutor`, a `ToolManager`;
  - a Context whose root is a small `forgedcc.Document` struct with `scene`, `complexes` (a collection over the
    complex blocks, giving `dcc::complex_ref`), `commandDefaults` and `toolSettings`.
- Facades: `forgedcc::newDocument`, `forgedcc::context`, and `forgedcc::addBox`.
  - `addBox` builds a cube through UberTopo's public `Builder`, with product id tags (not `TestOnly`), and
    regions.
  - It adds the face column `weight` before making the block, and sets `BlockFlags::Root` so the collector
    keeps it.
  - The box is spike code: primitives are Track B's.
- `forgedcc.node` is `lt_add_napi_addon` plus coredcc's `delay_load.cc`, named by coredcc's source directory,
  not `PROJECT_SOURCE_DIR`, and `/DELAYLOAD:node.exe` with `delayimp.lib`. That is what `coredcc_napi_addon`
  does, written out here until it can be called from another project (request below).
- The CRT's dialogs are off in the addon, as coredcc's `no_dialogs.cc` does: an abort ends the process with
  its message. An agent run must not hang on a dialog.

### Tests
- **coredcc's whole suite** in this build: every test coredcc registers, through ctest.
  - `warning_probe` and `status_nodiscard` aren't registered (see above). Recorded, not worked around.
  - `s3.mjs` runs `npm ci` in `extern/coredcc/tests/wasm` and `pnpm install` in `extern/coredcc/apps/testapp`
    first. Check that they write only ignored files in the submodule (`git status` there stays clean).
- **UberTopo's suite** in this build, `dcc` tests included. UberTopo has never been built with exceptions and RTTI
  off before this build.
  - Release runs all of it. Debug leaves out the label `long` (`test_daylit_road` alone is near its limit in
    Debug), and the report names what was left out.
  - The report checks that `test_dcc_guard` ran its death cases (the write guard is on).
- **The smoke test** (`tests/node`, ctest `forgedcc_smoke`), plain `node`, no browser:
  1. generate the TS of `forgedcc.node`'s bindings with coredcc's `bind/ts/gen.ts`;
  2. bundle the test with esbuild, with the aliases `run.mjs` uses and litestl's TS runtime from UberTopo's
     litestl; type-check it with `tsc`;
  3. require `forgedcc.node`, `load()` it, open a document, add a box, read its face count through a datapath;
  4. set a face's `weight` through a datapath (`ubertopo.complex.set`), undo, redo, and compare with the values
     expected at each step;
  5. check that the bindings include coredcc's and forgedcc's.
- **The FP report** (`tools/fp-report.mjs`, from P6b's), from `compile_commands.json`, one configuration at a
  time (Multi-Config lists every TU once per configuration):
  - FP flags per group of TUs: UberTopo, litestl, coredcc, coredcc's tests, forgedcc;
  - it fails if a TU has `/arch:`, `-mfma` or `-march`, if `CL` or `_CL_` is set in the environment, or if any
    TU's FP flags differ from UberTopo's.
- **One litestl:** no TU in `compile_commands.json` comes from `extern/coredcc/extern/litestl`.

### Running it
- `tools/s3.mjs <preset>`:
  - configures, builds and runs ctest;
  - waits for 6 GB of free memory before building (as `ubertopo-spike.mjs` does), and builds with 4 jobs;
  - judges ctest's JUnit output as coredcc's gate does: a test that didn't run is a failure, and the required
    tests (`napi_load`, `spike_napi`, `napi_load_nw`, `testapp_napi`, `forgedcc_smoke`, `test_dcc_*`) must be
    there;
  - writes `build/s3/<preset>.txt`: test counts by group, what was left out and why, the FP report, the litestl
    check, and the times.
- Locally: `native-clang-debug` and `native-clang-release`. MSVC (`native-msvc-release`) runs in CI.
- **CI:** `.github/workflows/ci.yml` on GitHub's Windows runners (the repository is public).
  - It copies coredcc's: the `windows-2025-vs2026` runner, Node 24 and pnpm's version.
  - One job per preset. NW.js tests only on `native-clang-debug`, as coredcc does.
  - Submodules are initialized explicitly, not with `submodules: recursive`.
  - `timeout-minutes` above coredcc's 120.
  - It needs every submodule commit pushed.

## Steps
1. Wait for UberTopo's push (ubertopo-1 messages the commit).
2. Scaffolding: `.gitignore`, `tools/devshell.cmd`, `tools/install-node-api.mjs`, the cache (`tools/cache.mjs`,
   `tools/checkout.mjs`, `cmake/ForgedccCache.cmake`, ported from coredcc with its own folder
   `C:\dev\.forgedcc-cache` and pipe), `CMakePresets.json`. The sccache on `PATH` is
   `C:\dev\sccache\target\release\sccache.exe`; check that it has the pipe.
3. Submodules at the pins. Record them in `docs/tasklist.md`.
4. The root CMake file and its configure checks. Build and run both suites.
5. The host and `forgedcc.node`. The smoke test.
6. `tools/fp-report.mjs`, `tools/s3.mjs`. Both clang presets.
7. CI, with MSVC.
8. The report: an "Outcome" section here, `docs/building.md`, the CLAUDE.md commands, a message to
   forge-planner with what S3 changes in the strategy, and to ubertopo-1 with what the build found in UberTopo.

## Exit criteria
- `forgedcc.node` builds in `native-clang-debug` and `-release` locally, and in `native-msvc-release` in CI.
- It loads in plain Node, and the smoke test passes.
- Every test that coredcc's suite registers in this build runs and passes, and so does UberTopo's (Debug without
  `long`). Each test that isn't registered, was left out, or needed a second litestl checkout is named in the
  report, with the reason.
- The FP report and the litestl check pass.

## Risks
- **A test that assumes coredcc is the top-level project** (paths from `PROJECT_SOURCE_DIR`, `extern/litestl`).
- **Build size and time:** three test suites, and UberTopo's benchmarks build in `all`, on a machine where other
  repositories build too.
- **The pins move.** They already did once while this plan was being tested. PRs #3 and #5 may change before
  they merge.
- **UberTopo without exceptions** is now low: nothing catches, and every file compiles. A throw that ended the
  process before still does, by abort.

## For UberTopo's session
Answered by ubertopo-1, 2026-12-01:
- It will push `delegated-undo` once the owner allows it, and message the commit then.
- The coredcc pin is **`860deee`** (coredcc PR #5, stacked on PR #3).
- litestl stays at `4343bc1`.
- The litestl guard (point 2) is in `bbaca1c`.

The request as sent:
1. **Which commit should forgedcc pin?** `delegated-undo` (then `53778a9`) is on no remote. Please push it, and
   say which coredcc commit goes with it.
2. **Not blocking S3:** a guard on `add_subdirectory(source/litestl)` (`if(NOT TARGET util)`), so a host can
   supply litestl.

After S3 (2026-12-01): findings, and one question.
- UberTopo with exceptions and RTTI off: everything compiles, and its whole suite passes in RelWithDebInfo
  (`long` included) and in Debug without `long`. Nothing broke.
- **Question:** would UberTopo accept forgedcc building against a coredcc that *contains* `UBERTOPO_COREDCC_TAG`,
  rather than equals it, with UberTopo's dcc tests run in forgedcc's build deciding? Otherwise forgedcc can't take
  a coredcc change before UberTopo moves its tag (Outcome, finding 2).
- clang-cl's `/fp:precise` is `-ffp-contract=on`. With `/arch:AVX2`, `a*b+c` compiles to `vfmadd213sd`, and
  `/clang:-ffp-contract=off` removes it (pressure test). UberTopo's "no contraction anywhere" holds under
  clang-cl only because no TU targets FMA.
- litestl's write guard default reads `CMAKE_BUILD_TYPE`, which a multi-config generator leaves empty.

## For forge-planner (coredcc)
Answered by forge-planner, 2026-12-01: all three are being done on a coredcc branch, together with a fix for `/WX`.
- coredcc's targets will mark litestl's include roots `SYSTEM` for themselves only, so the refusal of
  `COREDCC_LITESTL_SYSTEM=OFF` with `COREDCC_WERROR=ON` goes away. forgedcc then turns `COREDCC_WERROR` on, and
  `warning_probe` and `status_nodiscard` register.
- A litestl headers cleanup is not needed for that; forgedcc holds it.
- forge-planner messages the coredcc master commit after its gate and CI.

Not blocking S3. forgedcc works around each one in its own CMake or tools.
1. `coredcc_napi_addon()` can't be called from another project: it names `delay_load.cc` through
   `PROJECT_SOURCE_DIR`. `CMAKE_CURRENT_FUNCTION_LIST_DIR` (CMake 3.17) would fix it.
2. `CoredccNapi.cmake` must run before litestl is added. A host that adds litestl first (UberTopo) has to set
   `LITESTL_NODE_API_HEADERS` itself. `docs/embedding.md` could say so.
3. `tests/host`, `tests/wasm/run.mjs` (`spike_napi`) and `apps/testapp` (`testapp_napi`) use coredcc's own
   `extern/litestl`, even when a host supplied litestl.

## Pressure test
One test, 2026-12-01, by a fresh agent with the plan and the code, not the author's reasoning. It read code and
ran small probes (CMake configure-only projects, clang-cl syntax checks and codegen), and built nothing large.

### Survived
- litestl `4343bc1` is master and contains `c88ed58`. All four repositories are public.
- `CMAKE_CXX_FLAGS` edits and `add_compile_options` at forgedcc's root reach every subproject, an out-of-tree
  `add_subdirectory` with an explicit binary directory included. UberTopo's `/fp:precise` reaches coredcc when
  UberTopo adds it.
- No target names collide across coredcc, UberTopo and litestl, and no ctest names do.
- UberTopo has no exception or RTTI use, and all 148 of its `.cc` files compile with them off. Death tests run in
  a child process.
- Every coredcc test registers when coredcc isn't top-level, except the two that need `COREDCC_WERROR`.
- litestl's TS runtime is the same at both litestl commits, and needs no packages at run time.
- A box can be built from UberTopo's public API. Undo and redo from scripts reach the block type's undo handler.
- `lt_add_napi_addon` can be called from forgedcc's root.

### Broke, and what changed
- **The pins.** UberTopo's head moved to `bbaca1c`, which needs coredcc PR #5 (`860deee`); against `2333569` two
  dcc tests don't compile. Re-pinned, with a configure check that UberTopo's tag equals the submodule.
- **Root variables as normal variables.** CMP0126 is OLD in UberTopo and litestl, so on the first configure
  `UBERTOPO_COREDCC_DIR` would be dropped (coredcc cloned from GitHub) and `LITESTL_NODE_API_HEADERS` ignored.
  They are cache variables with `FORCE` now, `UBERTOPO_COREDCC_DIR` is absolute, and a configure check refuses a
  clone.
- **The root had no `enable_testing()` call.** Without it, ctest would find no tests. The call was added.
- **The write guard is off under Multi-Config.** Set ON explicitly; the report checks that `test_dcc_guard` ran
  its death cases.
- **UberTopo's Debug suite doesn't fit its limits** (`test_daylit_road`), and its tests can open CRT dialogs.
  Debug leaves out `long`, and forgedcc's build adds `no_dialogs.cc` to UberTopo's tests.
- **Skipped script tests would pass.** `s3.mjs` judges as coredcc's gate does, with a list of required tests.
- **The smoke test needs generated TS.** It runs `gen.ts` on `forgedcc.node` first, with `run.mjs`'s aliases.
- **The box needs more than `Builder`:** the `weight` column, `register_column_types()`, the Root flag, product
  id tags. Added to the host.
- **`testapp_napi` also uses coredcc's own litestl.** Added to the list and to request 3.
- **The FP report would mix configurations, and can't see `CL`/`_CL_`.** It filters by configuration and checks
  the environment.
- **The test counts** double-counted `test_bind_napi_scan` and counted compile-fail tests once. Corrected.
- **CI:** recursive submodules would initialize coredcc's litestl; explicit initialization instead, and
  coredcc's runner and label policy.

### Added from its findings
- clang-cl's `/fp:precise` allows contraction, so the FP contract rests on no TU targeting FMA. To report to
  UberTopo after S3.
- Request 2 to UberTopo is already done (`bbaca1c`).

## Outcome
**The answer is yes.** One image with coredcc, UberTopo and one litestl builds as `forgedcc.node`, loads under plain
Node, and passes coredcc's whole suite under UberTopo's flags. It also passes UberTopo's suite with exceptions and
RTTI off. Run on 2026-12-01 with clang-cl 22.1.3 (VS 18), CMake 4.3.1 and Node 24.22, against UberTopo
`bbaca1c`, coredcc `860deee` and litestl `4343bc1`.

### Results
| | `native-clang-debug` | `native-clang-release` |
|---|---|---|
| Tests (ctest entries) | 254 of 254, label `long` left out | 259 of 259 |
| forgedcc's smoke test | passed | passed |
| coredcc N-API (`napi_load`, `spike_napi`, `napi_load_nw`, `testapp_napi`, `test_bind_napi_scan`) | 5 of 5 | 5 of 5 |
| UberTopo `test_dcc_*` | 4 of 4 (`test_dcc_random` is `long`) | 5 of 5 |
| FP report, one litestl | passed | passed |
| `forgedcc.node` | 13.2 MB | 10.1 MB (debug info embedded) |
| Build, 4 jobs, cold cache | about 785 steps | 8.8 min |

- The smoke test, in plain `node` through coredcc's TS layer:
  - `addBox` builds a cube with UberTopo's `Builder` and makes a coredcc block;
  - a face's `weight` is set through a datapath, which runs `ubertopo.complex.set` and UberTopo's undo handler;
  - undo and redo restore each value.
- `test_dcc_guard` ran its death cases: `LITESTL_WRITE_GUARD=1` in both configurations.
- FP flags, in both configurations:
  - every TU has `/fp:precise`: 152 UberTopo, 33 litestl, 197 coredcc, 428 coredcc tests, 3 forgedcc;
  - coredcc's `bvh/kernels.cc` also has `/clang:-ffp-contract=off`, which coredcc sets itself;
  - no TU has `/arch:`, `-mfma` or `-march`, and no TU comes from coredcc's own litestl.
- The coredcc submodule's `git status` is clean after each run. The installs write only ignored files there.

### What isn't covered, and why
- **`warning_probe` and `status_nodiscard`** aren't registered. They need `COREDCC_WERROR`, which coredcc refuses
  with `COREDCC_LITESTL_SYSTEM` off, and UberTopo's layout forces that off.
- **Four coredcc tests need coredcc's own `extern/litestl`:** `host_litestl_config_werror_ON` and `_OFF`,
  `spike_napi` and `testapp_napi`.
  - All four fail without it, as predicted. They pass when it is initialized at coredcc's gitlink (`c88ed58`).
  - So they tested a second litestl *checkout*, not the image's litestl. `spike_napi` and `testapp_napi` also run
    coredcc's own addons, not `forgedcc.node`.
- **MSVC** is not run yet. The CI job waits on the UberTopo push.

### Findings
1. We were the first to build UberTopo with exceptions and RTTI off, and we found that all of it compiles and
   all of its tests pass in RelWithDebInfo, `long` ones included.
2. **forgedcc's coredcc pin is UberTopo's.** coredcc comes into the image through UberTopo's
   `UBERTOPO_COREDCC_DIR`, and the configure refuses a coredcc that isn't at `UBERTOPO_COREDCC_TAG`.
   - So forgedcc can't take a coredcc change, such as Track A's steps for milestone 1, before UberTopo moves its
     tag.
   - forgedcc runs UberTopo's dcc tests in its own build, so the check could accept any coredcc that *contains*
     the tag, and let those tests decide. That is not done yet; it needs UberTopo's agreement.
3. **coredcc's `/WX` is lost in the image, and the logs carry about 10,000 warnings** (20,739 lines in the release
   log) from litestl's headers: `-Wsign-compare`, `-Wunused-variable`, `-Wreorder-ctor`, `-Wunused-parameter`.
   - The cause is that UberTopo's layout must turn `COREDCC_LITESTL_SYSTEM` off.
   - The fix belongs in litestl's headers. Once they are clean at `/W4`, coredcc's `/WX` could come back in this
     layout, and `warning_probe` and `status_nodiscard` with it. forgedcc may make that litestl PR.
4. **clang-cl's `/fp:precise` allows FMA contraction** (`-ffp-contract=on`). UberTopo's "no contraction anywhere"
   holds only because no TU targets FMA. coredcc's BVH kernels add `-ffp-contract=off` for that reason.
   - Consequence for Track C: the renderer and its third-party code must never put `/arch:AVX2` (or `CL`) on
     UberTopo's or coredcc's TUs. `fp-report.mjs` checks this on every S3 run.
5. **The image's global flags would reach third-party code added as a subdirectory.** The root's no-exceptions
   flags apply to everything under it.
   - S2 must decide how Dawn and Slang come in: prebuilt, or a subdirectory with its own flags.
   - Slang's compiler uses exceptions internally. That is fine as a prebuilt DLL behind its C API.
6. **coredcc as a library needs three things a host must know** (requests below): `coredcc_napi_addon` from
   another project, the node-api headers before litestl, and the tests that use coredcc's own litestl.
7. **The pins moved twice during the spike.** coredcc PR #5 was rebased onto master (`a749120`) while UberTopo
   still names `860deee`. The configure check catches a mismatch, and the tag is UberTopo's to move.

### What S3 changes in the strategy
- **§5, "One native image": confirmed.** The answer to UberTopo's DEC-005 ("its own addon or a combined one") is
  combined. The layout is now concrete: the host adds UberTopo, which adds litestl and then coredcc from the host's
  submodule.
- **Add to §5:** coredcc's `/WX` is not applied in the image while litestl's headers still produce warnings.
  Fixing those warnings is a litestl task, which forgedcc can take.
- **§13 and §15: add the pin coupling (finding 2).** forgedcc's coredcc moves with UberTopo's tag. A coredcc change
  that milestone 1 needs reaches forgedcc only after UberTopo moves to it, unless the check is relaxed as above.
- **§8 and §9:** the FP constraint (finding 4) and the flags constraint (finding 5) go into S2's plan, with Dawn and
  Slang.
- Nothing in S3 changes the order of work or the decisions in §16.

### After the outcome (2026-12-01)
- **Pin coupling resolved (finding 2).** ubertopo-1 agreed that forgedcc may build against a coredcc that contains
  `UBERTOPO_COREDCC_TAG`, with UberTopo's dcc tests in forgedcc's build deciding. The configure check is now
  `git merge-base --is-ancestor <tag> HEAD`, and it clears the cached tag first so UberTopo's current default
  applies.
- **Pins moved:**
  - coredcc PRs #3 and #6 (the rebased #5) were rebase-merged, so forgedcc's coredcc moved to master `61c573e`.
    Its `source/`, `tests/` and `cmake/` are identical to `860deee`'s.
  - UberTopo's local head is `ef9742d`, which tags `61c573e`.
- **`/WX` (finding 3):** coredcc fixes it on its side (above). The litestl PR is on hold.
- **The release run on the new pins:** 258 of 259. `testapp_napi` (coredcc's NW.js test app on coredcc's own
  addon) failed once, in "a quit with an open document": NW.js exited with code `null`, not 0, while four tests ran
  at once. It passed 3 of 3 alone, and passed in the run on `860deee`, whose `apps/` and `tests/` are identical.
  A flake under load in coredcc's test, reported to forge-planner.
- **`s3.mjs` takes a lock now.** Two runs at once broke each other: one initialized coredcc's `extern/litestl` while
  the other's tests read it (`docs/debugging.md`).

- **coredcc's three fixes and `/WX`, checked in UberTopo's real layout:**
  - coredcc `d8eec30`: with `COREDCC_WERROR` on, exactly one coredcc TU failed: `bvh/kernels.cc`, with
    `-Woverriding-option`. UberTopo's `/fp:precise` and the file's own `/clang:-ffp-contract=off` clash under
    clang-cl. Reported; coredcc `fa5278c` fixed it, and coredcc's `host_litestl_werror` now builds with
    `/fp:precise` everywhere, so coredcc catches this class itself.
  - coredcc `fa5278c`, `COREDCC_WERROR` on: **262 of 262**, release.
    - `compile_fail_` and `compile_ok_` for `warning_probe` and `status_nodiscard` register and pass.
    - `host_litestl_werror`, `spike_napi` and `testapp_napi` pass with coredcc's own `extern/litestl` never
      initialized. The image no longer needs a second litestl checkout for any test.
    - The logs have no warnings left.
  - forgedcc's own workaround for `delay_load.cc` is gone: `coredcc_napi_addon` works from another project.
- **`s3.mjs` runs ctest with the VS environment** (captured from `devshell.cmd`, without `cmd.exe` in between).
  `host_litestl_werror` configures a project inside ctest and needs ninja on the `PATH`.

- **UberTopo pushed; CI on.** `extern/UberTopo` was committed at `ef9742d`, and CI's push and pull-request
  triggers were switched on. The first GitHub run (`46761654476`) passed all three presets: `native-clang-debug`,
  `native-clang-release` and **`native-msvc-release`, the first MSVC build of the image**.
- **UberTopo acted on findings 4 and the write-guard note** (litestl PR #23, merged as `ef4af79`):
  - under clang-cl, UberTopo and litestl use `/clang:-ffp-contract=off` instead of `/fp:precise`;
  - litestl's `LITESTL_WRITE_GUARD` is `AUTO` by default, a generator expression, so Multi-Config Debug gets it.
- **forgedcc follows:**
  - its root copies UberTopo's own directory compile options and definitions for forgedcc's targets, instead of
    restating `/fp:precise`;
  - `LITESTL_WRITE_GUARD` is `AUTO`, so the release addon carries no guard;
  - `s3.mjs` reports whether the guard was compiled in.
- **The pins now:** UberTopo `95a3b1f`, litestl master `ef4af79`, coredcc master `b905577` (whose only change
  after `fa5278c` passes `CMAKE_MAKE_PROGRAM` to `host_litestl_werror`). Locally:
  - release: 262 of 262, guard off;
  - Debug: 257 of 257 without `long`, guard on, so `test_dcc_guard` ran its death cases;
  - every TU has `/clang:-ffp-contract=off`, and the FP report passes.

### Steps not yet done
- None for S3. S2 and S4 wait for the owner.
- Commit the `extern/UberTopo` gitlink once ubertopo-1 pushes, then turn CI's push and pull-request triggers on, and
  run MSVC there.
- Send the requests below to forge-planner and ubertopo-1.
