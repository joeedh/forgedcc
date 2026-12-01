# S3: one native image as a `.node`

- Status: draft 1, not yet pressure-tested.
- Date: 2026-12-01.
- Strategy: coredcc `docs/plans/2026-12-01-dcc-host-integration-strategy.md`, §5 ("One native image") and §14
  (spike S3, Track C step 1).

## The question
Does one native image with all of coredcc, UberTopo and one litestl build as a `.node`, load under plain Node,
and pass coredcc's whole test suite under UberTopo's floating-point flags?

## What exists (read in code, 2026-12-01)

### UberTopo's `delegated-undo` branch (`C:\dev\UberTopo-delegated-undo`, head `53778a9`)
- 19 commits ahead of master `c541e05`, 0 behind. **Not pushed:** no remote branch contains it.
- Its root `CMakeLists.txt` can already add coredcc:
  - `UBERTOPO_COREDCC=ON` adds coredcc after litestl, from `UBERTOPO_COREDCC_DIR` (a checkout) or by
    `FetchContent` at `UBERTOPO_COREDCC_TAG` = coredcc `2333569`.
  - It forces `COREDCC_LITESTL_SYSTEM=OFF`, and `COREDCC_BUILD_TESTS` follows `UBERTOPO_COREDCC_TESTS`.
  - coredcc is added from UberTopo's directory, so UberTopo's `add_compile_options(/fp:precise)` reaches every
    coredcc target. In P6b coredcc was a sibling and had no FP flag (clang-cl's default, also precise).
- It still adds `source/litestl` unconditionally. A host can't supply its own litestl.
- `ubertopo_dcc` is an INTERFACE target over `ubertopo_topo` and `coredcc_command`. `dcc::register_complex(rt)`
  registers the `ubertopo.Complex` block type (`double` only), its datapath structs (`ubertopo.Complex`,
  `ubertopo.Face`, `ubertopo.Vertex`, face column `weight`) and the command `ubertopo.complex.set`.
  `dcc::create_complex_block<C>(lib, name, Complex<C>)` makes a block.
- Its tests (`source/ubertopo/tests/dcc/test_dcc_*.cc`) register their edit commands in a test rig, and build
  a box with a test-only `GridBuilder` over the public `Builder`.
- No `throw`, `try`, `catch`, `dynamic_cast` or `typeid` in `source/ubertopo`. Nothing turns exceptions or RTTI
  off either, so UberTopo has only ever been built with them on.

### Pins that go together
- coredcc `2333569` is the head of coredcc PR #3 (`ubertopo/datapath-undo-d0`, open), which the branch needs.
  It is not on coredcc master (`68a824f`).
- litestl: UberTopo's branch pins `4343bc1` (litestl master today). coredcc `2333569` pins `c88ed58`, an
  ancestor of it; `c88ed58..4343bc1` is three `attr` commits (write guards).
- One litestl is the rule at master gitlinks. Local checkouts may drift while work is in flight, and converge
  when their PRs merge (owner, 2026-12-01).

### coredcc as a library in someone else's build
- `CoredccNapi.cmake` must be included **before litestl is added**: it points litestl's `binding_napi` at the
  node-api headers (`LITESTL_NODE_API_HEADERS`). In UberTopo's layout, litestl is added first.
- `coredcc_napi_addon()` adds `${PROJECT_SOURCE_DIR}/source/coredcc/bind/napi/delay_load.cc`. Called from
  another project, `PROJECT_SOURCE_DIR` is that project's, so the path is wrong outside coredcc.
- coredcc turns exceptions and RTTI off (`coredcc_disable_exceptions_and_rtti`) only when it is the top-level
  project. It includes `CoredccCache.cmake` (the shared sccache) only then too.
- A host with C++ block types builds its own addon and its own document. `openDocument()` (coredcc.node's
  `ScriptDocument`) has coredcc's types only. The test app's `Host` (`source/coredcc/testapp/host.cc`) is the
  pattern: Runtime, Library, history, executor, Context and tools in one object, bound with `BIND_FUNCTION`
  into a `BindingManager` that starts from `script::addBindings`.
- coredcc's suite at `2333569`:
  - 161 `coredcc_test` executables, `matrix_ops`, four compile-fail tests, `test_bind_napi_scan`;
  - `warning_probe` and `status_nodiscard`, registered only when `COREDCC_WERROR` is on. UberTopo's layout
    forces `COREDCC_LITESTL_SYSTEM` off, and coredcc refuses `COREDCC_WERROR` on with it;
  - `host_litestl_config_werror_ON` and `_OFF`: they configure `tests/host`, which adds coredcc's own
    `extern/litestl`;
  - N-API: `napi_load` (Node), `spike_napi` (`npm ci` in `tests/wasm`), `napi_load_nw` and `testapp_napi`
    (NW.js, `pnpm install` in `apps/testapp`). They run coredcc's own `coredcc.node` and `coredcc_testapp.node`.
  - `tests/wasm/run.mjs` takes litestl's TypeScript runtime from coredcc's own `extern/litestl`, not from the
    litestl the addon was built with.

## Design

### Layout
```
forgedcc/
  CMakeLists.txt          the root: flags, node-api headers, then UberTopo (which adds litestl, then coredcc)
  CMakePresets.json       native-clang and native-msvc, Ninja Multi-Config, -debug and -release
  cmake/ForgedccCache.cmake   the shared sccache, ported from coredcc's CoredccCache.cmake
  extern/UberTopo         submodule; its source/litestl is the image's litestl
  extern/coredcc          submodule; UBERTOPO_COREDCC_DIR points here. Its extern/litestl is not initialized
  source/forgedcc/host/   the host: document, bindings, the box
  source/forgedcc/napi/   forgedcc.node's init
  tests/node/             the smoke test under plain Node (package.json: esbuild, typescript)
  tools/                  devshell.cmd, cache.mjs, install-node-api.mjs, fp-report.mjs, s3.mjs
```

### The root CMake file, in order
1. `project(forgedcc C CXX)`, C++20, `CMAKE_EXPORT_COMPILE_COMMANDS`.
2. The shared cache (`ForgedccCache.cmake`), before any target.
3. Exceptions and RTTI off for every target (the same three lines as coredcc's macro), before anything is added,
   so `_HAS_EXCEPTIONS` agrees in every translation unit.
4. `/INCREMENTAL:NO` for link.exe, as coredcc does (LNK1235 after rebases).
5. The node-api headers: `LITESTL_NODE_API_HEADERS` and `COREDCC_NODE_API_HEADERS`, both set to forgedcc's
   `build/deps/node-api-headers` (`tools/install-node-api.mjs`, ported), so that UberTopo's litestl configures
   `binding_napi`.
6. `UBERTOPO_COREDCC=ON`, `UBERTOPO_COREDCC_DIR=extern/coredcc`, `UBERTOPO_COREDCC_TESTS=ON`,
   `COREDCC_NAPI=ON`, `COREDCC_WERROR=OFF`, then `add_subdirectory(extern/UberTopo)`.
7. forgedcc's own FP flags: the same `/fp:precise` that UberTopo sets in its directory, because forgedcc's
   targets are outside that directory.
8. `source/forgedcc`, then `tests/`.

UberTopo's FP flags are copied rather than inherited. `tools/fp-report.mjs` checks that every TU has the same
flags, so a change in UberTopo's root shows up there.

### The host and `forgedcc.node`
- `forgedcc::Host`, on the test app's pattern: a Runtime with coredcc's scene types and commands, graph
  commands, drivers and built-in tools, plus `ubertopo::dcc::register_complex`; a Library, a `LinearHistory`,
  a `CommandExecutor`, a `ToolManager`, and a Context whose root is a small `forgedcc.Document` struct with
  `scene`, the complex blocks as a collection, and `commandDefaults` and `toolSettings`.
- Facades: `forgedcc::newDocument`, `forgedcc::context`, and `forgedcc::addBox` (a cube complex through
  UberTopo's public `Builder`, then `create_complex_block`). The box is spike code: primitives are Track B's.
- `forgedcc.node` is `lt_add_napi_addon` plus coredcc's `delay_load.cc`, named by coredcc's source directory,
  not `PROJECT_SOURCE_DIR`, and `/DELAYLOAD:node.exe` with `delayimp.lib`. That is what `coredcc_napi_addon`
  does, written out here until it can be called from another project (request below).
- The CRT's dialogs are off in the addon, as coredcc's `tests/support/no_dialogs.cc` does for tests: an abort
  ends the process with its message. An agent run must not hang on a dialog.

### Tests
- **coredcc's whole suite** in this build: every test coredcc registers, through ctest.
  - `warning_probe` and `status_nodiscard` aren't registered (see above). Recorded, not worked around.
  - The NW.js tests need `pnpm install` in `extern/coredcc/apps/testapp`, and `spike_napi` needs `npm ci` in
    `extern/coredcc/tests/wasm`. These write only ignored files in the submodule (to check in step 2).
  - The tests that use coredcc's own `extern/litestl` (`host_litestl_config_*`, and the TS runtime in
    `spike_napi`) are first run with it uninitialized, to see what depends on it. If they fail, it is initialized
    at coredcc's gitlink for those tests alone, and the report says that they tested a second litestl checkout,
    not the image's.
- **UberTopo's suite** in this build, `dcc` tests included. It is the first build of UberTopo with exceptions
  and RTTI off.
- **The smoke test** (`tests/node`, ctest `forgedcc_smoke`), plain `node`, no browser:
  - require `forgedcc.node`, `load()` it with coredcc's TS layer, bundled by esbuild with litestl's TS runtime
    from UberTopo's litestl;
  - open a document, add a box, read its face count through a datapath;
  - set a face's `weight` through a datapath (`ubertopo.complex.set`), undo, redo, and compare with the values
    expected at each step;
  - check that the bindings include coredcc's and forgedcc's.
- **The FP report** (`tools/fp-report.mjs`, from P6b's): FP flags per group of TUs (UberTopo, litestl, coredcc,
  coredcc's tests, forgedcc), from `compile_commands.json`. It fails if a TU has `/arch:`, `-mfma` or `-march`,
  or if any TU's FP flags differ from UberTopo's.
- **One litestl:** no TU in `compile_commands.json` comes from `extern/coredcc/extern/litestl`.

### Running it
- `tools/s3.mjs` configures, builds and runs ctest for a preset, waits for 6 GB of free memory before building
  (as `ubertopo-spike.mjs` does), builds with 4 jobs, and writes `build/s3/<preset>.txt`: test counts by group,
  the FP report, the litestl check, and the times.
- Locally: `native-clang-debug` and `native-clang-release`. MSVC (`native-msvc-release`) runs in CI.
- **CI:** `.github/workflows/ci.yml` on GitHub's Windows runners (the repository is public), one job per preset,
  with Node and NW.js installed as coredcc's CI does. It needs every submodule commit pushed.

## Steps
1. Ask UberTopo's session for the pin and the push (request below), and wait for it.
2. Scaffolding: `.gitignore`, `tools/devshell.cmd`, `tools/install-node-api.mjs`, the cache (`tools/cache.mjs`,
   `cmake/ForgedccCache.cmake`, ported from coredcc with its pipe and its own folder), `CMakePresets.json`.
   Check that the sccache fork on `PATH` is `C:\dev\sccache`'s and has the pipe.
3. Submodules at the pins. Record them in `docs/tasklist.md`.
4. The root CMake file. Configure and build coredcc and UberTopo's tests. Run both suites.
5. The host and `forgedcc.node`. The smoke test.
6. `tools/fp-report.mjs`, `tools/s3.mjs`. Both clang presets.
7. CI, with MSVC.
8. The report: an "Outcome" section here, `docs/building.md`, the CLAUDE.md commands, and a message to
   forge-planner with what S3 changes in the strategy.

## Exit criteria
- `forgedcc.node` builds in `native-clang-debug` and `-release` locally, and in `native-msvc-release` in CI.
- It loads in plain Node, and the smoke test passes.
- Every test that coredcc's suite registers in this build passes, and so does UberTopo's. Each test that isn't
  registered or needed a second litestl checkout is named in the report, with the reason.
- The FP report and the litestl check pass.

## Risks
- **UberTopo without exceptions.** `_HAS_EXCEPTIONS=0` changes the STL's behavior (what would throw calls
  abort instead). A test that relied on an exception would end the process.
- **A test that assumes coredcc is the top-level project** (paths from `PROJECT_SOURCE_DIR`, `extern/litestl`,
  the benchmarks).
- **Build size and time:** three test suites on a machine where other repositories build too.
- **The pins move.** coredcc PR #3 may change before it merges, and UberTopo's branch with it.

## For UberTopo's session
Answered by ubertopo-1, 2026-12-01:
- It will push `delegated-undo` once the owner allows it, and message the commit then.
- The coredcc pin goes to **`860deee`** (coredcc PR #5, `ubertopo/collection-find`, stacked on PR #3), not
  `2333569`. D1 needs PR #5's `CollectionAccessor::find` and `CommandExecutor::innermost`.
- litestl stays at `4343bc1`.
- The litestl guard (point 2) comes in the same push, unless the owner says otherwise.

The request as sent:
1. **Which commit should forgedcc pin?** `delegated-undo` at `53778a9` is local only. Please push the branch
   (or the commit you want pinned), and say which coredcc commit goes with it (today `UBERTOPO_COREDCC_TAG` =
   `2333569`, coredcc PR #3).
2. **Not blocking S3:** a guard on `add_subdirectory(source/litestl)` (`if(NOT TARGET util)`), so a host can
   supply litestl. forgedcc uses UberTopo's litestl for S3. Later forgedcc may need a litestl commit before
   UberTopo moves its gitlink.

## For forge-planner (coredcc)
Not blocking S3. forgedcc works around each one in its own CMake.
1. `coredcc_napi_addon()` can't be called from another project: it names `delay_load.cc` through
   `PROJECT_SOURCE_DIR`. `CMAKE_CURRENT_FUNCTION_LIST_DIR` (CMake 3.17) would fix it.
2. `CoredccNapi.cmake` must run before litestl is added. A host that adds litestl first (UberTopo) has to know to
   set `LITESTL_NODE_API_HEADERS` itself. `docs/embedding.md` could say so.
3. `tests/wasm/run.mjs` and `tests/host` use coredcc's own `extern/litestl`, even when a host supplied litestl.
   (To be confirmed by step 4.)

## Pressure test
Not yet run.
