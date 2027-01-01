# Building and testing

Only Windows is built and tested so far. What the build is, and why: [S3](plans/2026-12-01-s3-one-native-image.md).

## What you need
- **Visual Studio 18** with the C++ and clang-cl components. `tools\devshell.cmd <command>` runs a command in
  its environment (cl, clang-cl, CMake, Ninja). From Git Bash set `MSYS_NO_PATHCONV=1`, or use PowerShell.
- **Submodules, not recursive:**
  ```
  git submodule update --init extern/UberTopo extern/coredcc
  git -C extern/UberTopo submodule update --init source/litestl
  ```
  UberTopo's litestl is the image's one litestl. coredcc's own `extern/litestl` stays uninitialized: since coredcc
  `d8eec30` its tests take litestl from the build. (If one of them fails, `tools/s3.mjs` retries it with that
  litestl initialized and says so.)
- **The PBR texture maps are optional:** `extern/pbr-materials`, 750 MB of images in Git LFS. No build, test or CI job needs
  them, and the commands above don't download them. To get them, in the main checkout only:
  ```
  git submodule update --init --checkout extern/pbr-materials
  ```
  Worktrees read the main checkout's copy (`CLAUDE.md`, "PBR texture maps").
- **The node-api headers:** `node tools/install-node-api.mjs` (into `build/deps/node-api-headers`).
- **Node 24 and pnpm** for the script tests: `npm ci` in `tests/node`, and in the coredcc submodule `npm ci` in
  `tests/wasm` and `pnpm install` in `apps/testapp`. `tools/s3.mjs` does all three.
- **The build cache:** `node tools/cache.mjs setup` once (see "Build cache").

## Presets
`native-clang` (clang-cl) and `native-msvc`, Ninja Multi-Config, with `-debug` and `-release` (RelWithDebInfo)
build and test presets. The build folder is `build/<configure preset>`.
- Configure: `tools\devshell.cmd cmake --preset native-clang`
- Build: `tools\devshell.cmd cmake --build build/native-clang --config RelWithDebInfo -j 4`. Keep `-j` modest: other
  repositories build on this machine.
- **Tests compile only in RelWithDebInfo** (every preset; `cmake/ForgedccTestPolicy.cmake`; plan
  `plans/2026-12-16-tests-only-in-relwithdebinfo.md`). `--config Debug` builds the libraries, `forgedcc.node` and
  the exempt `test_dcc_guard` (target `ut_tests_dcc_guard`) only. A test is built in Debug by naming it (`--config Debug --target <test>`).
  `SceneSettings::auditLookups` is on in Debug builds of the host and is checked only by such a test.
  - coredcc's and UberTopo's test and benchmark executables are left out of Debug by the root, until their own
    repositories adopt the policy.
  - The build folder's old Debug test output is not removed by this: delete `build/<preset>/**/Debug` once.
- Only forgedcc.node: add `--target forgedcc_napi`. It is `build/native-clang/source/forgedcc/<config>/forgedcc.node`.
  - With clang-cl in RelWithDebInfo it can load C++ plugins, and exports its symbols for that ([plugins.md](plugins.md)). The link then ends with
    `plugin_host: forgedcc can load plugins`. Every build of it makes the plugins compiled before unusable; they are compiled again when asked for.
- Test: `tools\devshell.cmd ctest --preset native-clang-release`. One test: add `-R forgedcc_smoke`. The
  `-debug` test presets run only `test_dcc_guard`.
  - The `-release` test presets leave out the tests labelled `long`, UberTopo's slowest.
    To run one of them, use `native-clang-release-full` or `native-msvc-release-full`.
  - A `-R` pattern with `|` can't go through `devshell.cmd` (cmd.exe makes it a pipe). Run the `ctest.exe` beside
    the configured CMake directly, as `tools/s3.mjs` does.

## Test programs and their time

The whole run (`tools/s3.mjs <preset> --full`) should take at most 10 minutes of ctest on a CI runner (4 cores, no graphics
card), and the four repositories together have at most 200 test executables.
- **UberTopo, coredcc and litestl** link the tests of a group or folder into one executable. Each is still a ctest of its own:
  `<executable> <test> [arguments]`. Without arguments an executable lists its tests. UberTopo's long random tests run a sample
  (UberTopo's `docs/building.md`, "Test tiers"; `-DUT_WHOLE_SWEEPS=ON` runs them whole).
- **The GPU tests run their cases in batches,** `forgedcc_gpu_test` in `cmake/ForgedccTestPolicy.cmake`: `<executable>
  <case>[,<case>...] warp|hardware` runs them one after the other in one process, on one renderer, because making a renderer
  takes longer than most cases. The output says how each case ended. By hand, name the one case.
  - A case that counts compiled programs, or what a renderer keeps, needs a renderer of its own (`test_renderer.cc`'s main).
  - A new case goes in a batch's list. Keep a batch under 2 minutes on WARP: several run at once, and the longest decides the end.
- **`<name>_hw` runs the same cases on the graphics card.** `tools/s3.mjs` leaves out the `_hw` tests on a machine without a card
  (the `gpu_hw` test reports this). A software adapter that Windows offers as hardware doesn't count as a card.
- **Compiled shaders are kept between test processes** in the disk cache (`docs/rendering.md`, "Calling it"), in the build's
  `render-cache`. CI keeps that folder between runs, too. After a change to the shaders or to the GPU packages, a run
  compiles again what changed and takes longer. S3's report says how much was kept. `gh workflow run ci -f cold=true`
  times a run that starts with none.
- **How long the tests wait for shaders** is in S3's report: Slang, Dawn's modules and pipelines, and the environment's cube,
  added up over all processes (`gpu/compile_times.h`), and the tests with the most. WARP compiles more at the first
  draw, which isn't counted.
- **The Node tests share their preparation:** the ctest `forgedcc_ts` writes the bindings and checks all suites' types once
  (`tests/node/run.mjs --prepare`), and the suites use what it wrote (`--prepared <folder>`). `ctest -R` runs it with them. By
  hand, `run.mjs` without either does everything itself.
- **What each test printed** is in S3's logs, `<preset>-all.log`: a GPU batch tells there how long each of its cases took.
- **By hand only:** `forgedcc_gather_tests long`, the two longest worlds of the gatherer; `forgedcc_page_tests random_shadows warp`
  (`random_cuts`, which ctest runs, has shadows too); `s2_probe timing`, which prints times and judges none;
  `forgedcc_pipeline_tests samples_whole`, every combination of settings and outputs (ctest simulates a scattered quarter).

## Tests on a DLL

Tests link shared libraries, not the static ones: otherwise each has the libraries' debug info in its own PDB, 100 to 150 MB.
([Why and how](plans/2026-12-29-smaller-builds.md).)

- `forgedcc_tests_shared` has `forgedcc_host` and all that it links. A test that needs the host calls
  `forgedcc_link_host(<target> [<library>...])` in place of `target_link_libraries`.
- UberTopo's `dcc/` tests link `ubertopo_dcc_tests_shared`, its other tests `ubertopo_tests_shared`, and coredcc's
  `coredcc_shared`.
- Build folders from before 2026-12-29 still have the old programs, about 10 GB. Delete the `<config>` folders under
  `tests/render/`, `tests/renderkit/` and `spikes/s2/`, and `*dcc*` in UberTopo's test folder, before the next build.
- All of forgedcc's test programs are in `build/<preset>/tests/<config>`, with the DLLs.
- `-DFORGEDCC_TESTS_SHARED=OFF` links forgedcc's tests statically. For UberTopo's and coredcc's, change the root
  `CMakeLists.txt`, which sets `UT_TESTS_SHARED` and `COREDCC_TEST_SHARED`.
- **A test fails to link with an unresolved symbol that the library defines:** the DLL doesn't export that symbol. The export rules are in UberTopo's
  `tools/test_dll_exports.mjs`.
- **`forgedcc_check_shared_symbols` or `check_dcc_shared_symbols` fails:** a header has a static variable, of which the DLL and
  the test each have a copy. Move it to a `.cc` file. If the copies can't differ, add it to UberTopo's
  `tools/shared_symbols_allow.txt`.

## Editor
For VS Code.
- **C++:** Microsoft's C/C++ extension (cpptools) and a configured `native-clang`. `.vscode/settings.json` names that preset's
  compile database, which covers the submodules in `extern/` too. Configure again after a new file or a moved pin.
  - The database has each file twice. Its Debug entry comes first, so code under `#ifdef NDEBUG` can be greyed out.
- **TypeScript:** build `forgedcc_napi` in RelWithDebInfo, run `npm ci` in `tests/node`, then `node tools/editor.mjs`. It
  generates the bindings' TypeScript into `build/editor/gen` and writes the root's `tsconfig.json`, which git ignores. Run it
  again when the bindings change.

## S3: the whole run
`node tools/s3.mjs <preset> [--full] [--jobs N] [--test-jobs N] [--skip-build] [--skip-deps] [--part build|K/N]` configures, builds, installs the script
tests' dependencies, runs ctest, and writes `build/s3/<preset>.txt` and `.log`.
- `--jobs` is for the build and `--test-jobs` for the tests: 4 if not given, 6 on CI (which has 4 processors).
- `--part` runs a part of the tests, for CI ("CI" below): `build` builds and runs those that need the compiler, Node or the build
  tree, and `1/2` runs the first half of the others on a finished build, without building.
- It leaves out the tests labelled `long` and says how many. `--full` runs them too. Use it when the UberTopo,
  coredcc or litestl pin moves.
- A test that didn't run is a failure, and the required tests must exist (as coredcc's gate judges).
- One exception: UberTopo's `test_blend_mesh` reads the owner's local .blend meshes and skips when
  `UBERTOPO_BLEND_DIR` is unset; then its skip is reported and not counted.
- It runs the FP report, `node tools/fp-report.mjs build/native-clang <Debug|RelWithDebInfo>`: every group of
  TUs has UberTopo's FP flags (or a stricter no-contraction; forgedcc's root copies UberTopo's own
  options), no `/arch:` or `-march`, no `CL`/`_CL_`, and no TU
  from coredcc's own litestl.
- It checks that the coredcc submodule is clean afterwards.

## What the configuration does
The root `CMakeLists.txt` adds UberTopo, which adds litestl and then coredcc from `extern/coredcc`.
- Exceptions and RTTI are off for every target.
- Variables for the subprojects are cache variables with `FORCE`: UberTopo and litestl run with policy CMP0126
  OLD, which drops a parent's normal variable on the first configure.
- Configuring stops if coredcc didn't come from `extern/coredcc`, or if `extern/coredcc` doesn't contain UberTopo's
  `UBERTOPO_COREDCC_TAG`. It may be newer: UberTopo's dcc tests, built and run here, then say whether that works.
- `LITESTL_WRITE_GUARD` is `AUTO`: on in Debug, off in RelWithDebInfo. `test_dcc_guard`'s death cases run in Debug, the one test built there.
- `COREDCC_WERROR` is on: coredcc's and forgedcc's targets build with `/W4 /WX`. coredcc marks litestl's include
  roots `SYSTEM` for its own targets (since coredcc `d8eec30`), although UberTopo's layout turns
  `COREDCC_LITESTL_SYSTEM` off.

## Renderer: pictures and times
Three programs in `build/native-clang/tests/RelWithDebInfo`, run by hand around a change to the renderer
([renderer/README.md](renderer/README.md), "Rules for a change to the renderer").
- **`forgedcc_render_dump write <dir> [warp|hardware]`** writes 104 files: the outputs of 8 render worlds, of the same
  scene with each later effect on (AO, lights with a size, soft shadows, shadows from the environment, transparency),
  and of three documents drawn through `forgedcc::render`. Run it on the commit before the change and on the change,
  on both adapters, then `forgedcc_render_dump compare <before> <after>`: it names every file that differs and exits 1.
  Two runs on one machine give identical files. It takes about 50 s on WARP and 40 s on the RTX 5050.
  - `tests/data/render_dump/<adapter>/` keeps the display pictures and `sha256.txt`, the hashes of the first 58 files,
    from the renderer before its pipeline (2026-12-17, this machine). `sha256sum -c` in a dump folder checks against it.
    On hardware `scene_display.png` has differed from it by 2 pixels since stage 6a.
  - `sha256_before_scattering.txt` there: the hashes of all 104 files on 2026-12-21 (`9dafba8`), before subsurface
    scattering. Since 2026-12-24 `materials_studio_display.png` differs from them: the preset "studio" has a light
    of its own for scenes without lights, and since 2026-12-25 bounced light.
    Since 2026-12-30 the display of the world with shadows from the environment differs too: its samples look in other directions.
- **`forgedcc_render_times <boxes> [warp|hardware] [size] [--cores N] [--repeat N] [--cut]`** times forgedcc::render on a grid
  of boxes. `--repeat` draws the unchanged frame N more times and prints the best and the median; `--cores` keeps the
  process on the first N cores. The rule: `100 warp 512 --cores 3 --repeat 15`, the old and new programs in turns,
  at least 4 rounds, with the machine's load written beside them. Copy the old program and its DLLs out of the build
  folder first.

- **`forgedcc_parts_times <boxes> [warp|hardware] [size] [--cores N] [--repeat N] [--rounds N]`** times render worlds made
  by hand: boxes in one material, the same boxes in 6 materials each, and an object for each side instead. It draws them
  in turns, unchanged and with the camera moved, with a shadowed sun and without. The second may be no slower than the
  third, and what the sun's shadow adds no more than for the first (4,000 boxes at 512²).
- **`forgedcc_copies_times boxes|poles|whole <count> [warp|hardware] [--repeat N] [--rounds N] [--no-objects]`** times many
  copies in one object against an object for each copy: that many boxes, or a power line with that many poles, in parts
  or each as one mesh with three materials. It draws them in turns, unchanged, with the camera moved, with one copy or pole
  moved, and for the first time. The limits are in section 8 of the [plan](plans/2026-12-25-draw-instances.md).
  `forgedcc_copies_tests draw hardware <file.png>` makes a picture of a power line.
- **`forgedcc_instances_times boxes|poles|whole <count> [warp|hardware] [--repeat N]`** (in `tests/render/instances`) times the same lists
  as a document's block gives them: the extract when nothing or one copy changed, and from there to the picture.
- **`forgedcc_cut_copies_times forest|boxes|spheres|poles <count> [warp|hardware] [--repeat N] [--no-objects] [--picture FILE]`** (in
  `tests/render/placements`) times the cut view with copies against an object for each: a forest cut through its middle, boxes that the plane cuts all of
  alike, spheres of 1,024 triangles that are each turned another way, so that each needs a cut mesh of its own, or a power line cut along a row of poles. It draws the scene uncut, cut, with the plane moved, and cut and uncut in turn.
  `--picture` writes the cut one.
- **`forgedcc_gathered_copies_times forest|apart|poles|whole <count> <triangles> [--depth D] [--inside] [--rounds N] [--size N] [--no-flat]`**
  (in `tests/render/gather/copies`) times gathering bounced light with that many copies of a mesh, against an object for each. `--depth` is how
  many trees' boxes are over a place of the forest's floor. It gathers with new ray trees, with kept ones, and after one copy moved.
- **`forgedcc_sun_times errors [folder]|poles|moving|fit [rounds]|frames [rounds]|wide [rounds]|pictures <folder> [warp|hardware]`** (in `tests/render/sun`) measures the sun's shadows on a
  tile of 2 km made in code, with one map and with it split, on hardware: the errors against rays (with pictures into the folder), how dark the
  shadows of thin poles are, what changes while the camera moves, the times of the fit, of whole frames, and of 16 samples of a wide sun.
  `pictures` writes pictures, maps and matrices of the tests' worlds, to compare before and after a change (`forgedcc_render_dump compare`).
- **`forgedcc_relief_pictures <the texture sets' folder> <folder> <end of the names> [warp|hardware] [distance]`** (in `tests/render/relief`) draws
  brick, bark and pebbles without relief, with their normal maps and with a Bump on their heights, a floor with a Bump on a Noise, and
  a coarse cylinder with UVs. The sets are in the main checkout, in `extern/pbr-materials/out`.
  With `distance` it draws only a shining floor of fish scales as `.hdr`: without and with the roughness of relief smaller than a pixel, and
  8 times as large, to be averaged as the truth.
- **`forgedcc_relief_times <the texture sets' folder> [warp|hardware] [--size N] [--samples N] [--rounds N]`** (in the same folder) times
  a wall without relief, with a normal map and with a Bump, each at blend 0 and 0.2, in turns.
- **`forgedcc_cut_copies_pictures <folder> [warp|hardware] [store|forest|light]`** (in `tests/render/instances`) draws pictures for people:
  shelves of hollow barrels and crates, and a forest, both cut through many copies, and a forest from within, without and with bounced light.

## The area lights' table
`source/forgedcc/render/data/ggx_area_64.bin` (32 KB, committed and compiled into the binary) holds the shape of the
specular lobe for area lights (`render/lights/area_table.h`).
- **Make it again when the lobe in `render/shaders/brdf.slang` changes** (its distribution, shadowing term or smallest
  alpha), with the same change made in `tools/fit_ltc/fit.cc`. Nothing else needs it. The build never runs the tool.
- **How:** build `forgedcc_fit_ltc` (RelWithDebInfo; it is built with the tests), then
  `build/native-clang/tests/RelWithDebInfo/forgedcc_fit_ltc source/forgedcc/render/data/ggx_area_64.bin 3`. The last
  number is the threads; it takes about a minute with 3.
- **Check it:** `ctest -R area_table` compares the file with a fresh fit at 100 points, and its errors with those in the
  renderer's [experiments](research/renderer-pipeline/experiments.md). `forgedcc_fit_ltc compare <a> <b>` says how far two tables are apart.
- **Never with fast-math:** `forgedcc_fit_ltc` uses the project's floating-point rules like every other target.

## Build cache
Native builds share an sccache, through the owner's fork (`C:\dev\sccache`) with named-pipe support on the `PATH`.
- `node tools/cache.mjs setup`, `stats`, `zero` and `stop`. **Never run `sccache` by hand:** a server started
  without these settings has no base directories, and one started without the pipe is a TCP server.
- The cache is `C:\dev\.forgedcc-cache`, with its own pipe; the tools are ported from coredcc's
  (coredcc `docs/debugging.md`, "Build cache and worktrees").
- Run `setup` again after adding or removing a worktree.
- Configure prints `forgedcc: using the build cache`, or why not.
- **A path in a compile definition** goes through `forgedcc_define_path` (`cmake/ForgedccPaths.cmake`). With a plain one, the
  cache can give a program another worktree's path; configuring stops at one ([debugging.md](debugging.md), "A test reads
  another worktree's files").

## CI
`.github/workflows/ci.yml` runs `tools/s3.mjs --full` on GitHub's Windows runners, one job per preset
(`native-clang-debug`, `native-clang-release`, `native-msvc-release`), and two more for each release preset's tests. It runs for each push to master and each pull request,
unless only documentation changed, and by hand with `gh workflow run ci`.
- **A release preset's tests are shared by three machines** (`tools/s3/parts.mjs`), as one took over 10 minutes: MSVC's since 2026-12-30, clang's since 2026-12-31.
  The job named after the preset builds and runs the tests that need the compiler, Node or the build tree. Then `<preset> tests 1 of 2` and `2 of 2` run the
  others side by side, on its programs, an artifact kept for a day.
  - A test's name decides its machine, so a new test needs no entry anywhere. Its command must be a program of the build, or it runs on the first machine.
  - MSVC on 2026-12-30, with kept shaders: 125 s on the first machine, then 242 s and 190 s, so 6.1 minutes of ctest after one another, not 10.5. The copied artifact is 183 MB.
    The other two machines have downloaded it and are ready to run about a minute after the first machine finishes its tests. The build still takes about 110 minutes.
  - The programs come without `.obj`, `.pdb`, `.lib` and the like. A test that reads such a file has to start through Node or CMake.
