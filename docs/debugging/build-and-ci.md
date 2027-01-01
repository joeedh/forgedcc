# Debugging: Builds, CI and the test harness

Part of the [debugging guide](../debugging.md), which says how an entry is written.

### Every GPU test runs twice on CI, and each takes half a minute
- **Symptom:** the `_hw` tests passed on GitHub's runners, which have no graphics card, and took as long as those on WARP.
  Nearly every GPU test took 20 to 30 s, whatever it drew (2026-12-29).
- **Cause:** two things. Dawn gave WARP itself for "the hardware adapter", under a type other than CPU, so nothing was skipped.
  And each test started a process that compiled every shader again: only `forgedcc.node` used the disk cache.
- **Fix:** `gpu/device.cc` reports Microsoft's software adapter as a CPU, the tests use `gpu::processDiskCache()`, and a test runs many
  cases on one renderer ([building.md](../building.md), "Test programs and their time").
- **How to spot it next time:** suspect this when tests that draw very different things take the same time. Check the
  adapter's name, which each GPU test prints in its first line.

### A test crashes or fails only since it shares an executable with other test files
- **Symptom:** after the test files of a group were put into one executable (2026-12-29), a few crashed or failed that had passed alone,
  some only under one compiler, and nothing was said when they were linked.
- **Cause:** two files each defined a type or an inline function of the same name, outside an unnamed namespace, and differently.
  The linker keeps one of them for both files, without a message.
- **Fix:** put a test file's own helpers in an unnamed namespace, or rename one.
- **How to spot it next time:** the group checks (litestl's `build_files/check_test_groups.mjs`, coredcc's `tools/check-test-groups.mjs`) list such
  names, also those in the tests' headers.

### MSVC: fatal error C1128 in one of UberTopo's tests or benchmarks
- **Symptom:** only the `native-msvc-release` job fails, while building, with "number of sections exceeded object
  file format limit: compile with /bigobj" for a file under `extern/UberTopo/source/ubertopo/tests/dcc/`.
- **Cause:** a dcc test or benchmark grew past `cl`'s section limit after an UberTopo pin. UberTopo's own CI
  doesn't build them with `cl` at RelWithDebInfo, so forgedcc's MSVC job is the first to fail.
- **Fix:** add the option in UberTopo, which makes these targets. `ut_test` now gives every dcc test `/bigobj`
  (UberTopo#17), and the loop that makes the benchmarks gives them `/bigobj` too (UberTopo#22).
- **How to spot it next time:** `gh run view <id> --log-failed | grep C1128`. A new test that isn't made with
  `ut_test` needs `/bigobj` of its own.

### A subproject ignores a variable the root set (CMP0126)
- **Symptom:** the first configure behaves as if a variable set in the root `CMakeLists.txt` were unset, and the
  second configure uses it. Here, the first configure would clone coredcc from GitHub instead of using
  `extern/coredcc`, and litestl would skip `binding_napi`.
- **Cause:** UberTopo (`cmake_minimum_required 3.20`) and litestl (3.15) run with policy CMP0126 OLD. There, a
  `set(X ... CACHE ...)` removes a normal variable `X` that a parent set, on the configure that creates the
  cache entry.
- **Fix:** the root sets every variable meant for a subproject as `CACHE ... FORCE` (`option()` variables are
  fine: CMP0077 is NEW). Found by S3's pressure test, before it bit.
- **How to spot it next time:** configure from an empty build folder, twice, and diff the two caches.

### `ctest -R 'a|b'` runs nothing through devshell.cmd
- **Symptom:** `'b' is not recognized as an internal or external command`, and ctest writes no results.
- **Cause:** `tools\devshell.cmd` runs the command through `cmd.exe`, which reads `|` as a pipe.
- **Fix:** run the `ctest.exe` beside the CMake that configured the build directly (its folder is
  `CMAKE_COMMAND` in `CMakeCache.txt`), as `tools/s3.mjs` does. coredcc's `docs/building.md` notes the same for
  label patterns.
- **How to spot it next time:** look for an error that reports the pattern's second alternative as a command.

### S3 tests fail with "does not contain a CMakeLists.txt" in coredcc's extern/litestl
- **Symptom:** `host_litestl_config_*` and `spike_napi` fail, and the report says coredcc's own `extern/litestl`
  was already initialized.
- **Cause:** two `tools/s3.mjs` runs at once. One initialized coredcc's `extern/litestl` (its second pass) while the
  other's tests were reading it half cloned.
- **Fix:** `s3.mjs` takes a lock (`build/s3/s3.lock`) and refuses to start while another run holds it.
- **How to spot it next time:** a run whose report says "initialized" at the start, when the previous one
  deinitialized it.

### A deliberate break is still in the binary after the file was restored
- **Symptom:** in C2 step 9, after a deliberate break in `render/extract/extract.cc` was put back, a new test
  still saw the broken behaviour (an identity matrix). A debug print added to the same file then showed the
  right values, and the failure went away.
- **Cause:** the file was restored with PowerShell's `Copy-Item` from a backup. `Copy-Item` keeps the backup's
  modification time, which is older than the object file, so Ninja saw nothing to rebuild and kept the broken
  object. Every binary built from it, `forgedcc.node` included, was still the broken one.
- **Fix:** restore with something that writes the file anew (`cp` without `-p`, `[IO.File]::WriteAllText`), or
  touch it afterwards; then rebuild.
- **How to spot it next time:** a result that contradicts the source. Before debugging it, check that the
  object file is newer than the source, or add a print and see whether it appears.

### CI's MSVC job fails on a warning the local build never shows
- **Symptom:** C3 steps 2 to 4 passed S3 locally (clang-cl Debug), and CI's `native-msvc-release` job failed:
  `material.cc(189): warning C4458: declaration of 'lib' hides class member`, made an error by `/WX`.
- **Cause:** a local `Library &lib` in a method of a struct with a member `lib`. MSVC warns about a local that
  hides a member (C4456 to C4459); clang-cl doesn't, without `-Wshadow`. S3 builds clang only.
- **Fix:** the local renamed `l` (`kits/renderkit/src/material.cc`).
- **How to spot it next time:** before pushing new native code, build its targets with MSVC:
  `tools\devshell.cmd cmake --preset native-msvc`, then
  `tools\devshell.cmd cmake --build build/native-msvc --config RelWithDebInfo -j 4 --target <targets> -- -k 0`
  and look for `warning C` in the output. `-k 0` keeps going, so one run lists them all.

### `forgedcc_smoke` times out at 300 s in CI, with nothing after "== suite" (open)
- **Symptom:** CI run 49823850820 (`1d84feb`, 2026-12-16), native-msvc-release only: the test hit ctest's limit
  and the log ends at `== suite`. It takes 24 to 36 s there otherwise, and the GPU tests beside it ran at their
  usual speed, so it was stuck, not slow. The commit changed only docs and `spikes/`.
- **Cause:** not known.
  - 150 runs of the suite on the same pins (MSVC, 3 at a time on 4 cores, Windows 11) all finished.
  - Every wait in `source/forgedcc/gpu` has a timeout, so it is below or outside our code: Dawn, WARP, Node, or
    process exit (the process's renderer is never destroyed, so Dawn's device is live then).
  - Node prints `network.test` before `smoke.test`, and neither was printed. So the network suite was stuck, or
    the bundling just before it.
- **Until it is found:** `tests/node/run.mjs` stops a stuck suite 30 s before ctest's limit of 300 s
  (`FORGEDCC_SMOKE_LIMIT` sets the suite's own seconds), and a stuck preparing step after 60 s. Until 2026-12-24
  the suite had a fixed 150 s, and in run 51447683535 (clang-release, `--full`) the smoke and headless suites were
  still busy when it ran out: a log whose processes used a lot of CPU is slow, not stuck. For the suite it prints the case each process was in, or "exiting", and writes
  minidumps to `<out>/hang`, with the addon and its pdb.
- **How to spot it next time:** "the suite is still running after N s" in the log. The dumps are in the run's
  `logs-<preset>` artifact, under `<build>/tests/smoke/<config>/hang`: open them in Visual Studio and read the
  threads' stacks.

### `render_extract_face_paths` fails its 20 ms budget on CI's MSVC job
- **Symptom:** CI run 50426886449 (`0e302e8`, 2026-12-18), native-msvc-release only: `FAILED (line 614): named ==
  10000 && times[2] <= 20.0`, with 10,000 face paths at best 22.54 ms and median 45.78 ms. Locally they take 5.3 ms at
  best and 6.0 ms at the median. The same commit's PR run passed.
- **Cause:** a timing check under load. ctest runs 4 tests at once, and on CI UberTopo's `_long` tests (8 to 16
  minutes each) run beside it. The median of 5 runs follows that load.
- **Fix:** the test runs alone (`RUN_SERIAL`, `tests/CMakeLists.txt`) and checks the best of its 5 runs.
- **How to spot it next time:** a time check that fails on one CI job and passes on the rerun or on the other
  presets. Read the times it printed against those in its plan before calling the code slow.

### A test still fails after the source was restored from a copy
- **Symptom:** after a deliberate break of `kits/renderkit/src/light.cc` (to see that stage 6a's tests can fail),
  the file was put back with PowerShell's `Copy-Item` from a backup and everything rebuilt. The build reported
  nothing to do for it, and `renderkit_light_v1` and `renderkit_light_alias` still failed as if broken.
- **Cause:** `Copy-Item` keeps the source file's last-write time. The backup was older than the broken build's
  object file, so ninja saw the restored file as unchanged and kept the broken object.
- **Fix:** set the file's time after restoring it (`(Get-Item f).LastWriteTime = Get-Date`), or restore with
  `git checkout -- f` or a copy that doesn't keep times (`cp` in Git Bash without `-p`), then rebuild.
- **How to spot it next time:** a rebuild that relinks nothing right after a restore, and a test failing exactly as
  the broken version did. Look for the broken code's output in the test's lines.

### forgedcc_smoke times out in esbuild on CI
- **Symptom:** `spawnSync … ETIMEDOUT: …/esbuild-wasm/bin/esbuild (limit 60 s)` after `== suite`, and the test fails at
  about 65 s. Seen twice on CI (runs 50532637405 and 50557884272), never here.
- **Cause:** not known. It is stuck, not slow: the steps before it took 4 s together, and esbuild takes a few seconds in
  runs that pass.
- **Fix:** `tests/node/run.mjs` runs a bundling step that timed out once more. esbuild only writes its own output file,
  so a second run is safe. That was not enough: in run 51418081055 both tries got stuck. Since then the suites are
  bundled by the native `esbuild` package, not `esbuild-wasm`, as coredcc's `tests/wasm` has been since coredcc `4e591cc`.
  An old `tests/node/node_modules` with only `esbuild-wasm` makes the test skip: run `npm ci` there.
- **How to spot it next time:** the test prints "trying it again (2 of 2)" in its log. If that gets common, look at esbuild-wasm's
  version and Node's.

### The node tests crash at once under MSVC, but pass under clang
- **Symptom:** ctest reports `SEGFAULT` for every `nodes_image*` case built with MSVC, within a second or two, while the clang
  build passes. Run alone, the exit code is `-1073741571` (`0xC00000FD`), and the crash report says "stack: 1020 KB used of
  1024 KB", in a frame that is not deep (registering the shader nodes).
- **Cause:** MSVC reserves the locals of every block in the function's frame when it is entered, even in branches that don't
  run. After stage 3 split the node tests, `runNodeCase` and `runImageNodeCase` each held a `Bench` in a loop's branch. The
  call from one to the other held two, which nearly filled the main thread's 1 MB.
- **Fix:** each runner makes its `Bench` with `std::make_unique`.
- **How to spot it next time:** a crash in an ordinary place under MSVC only, with "stack: … used of 1024 KB" near the
  limit. Look for large objects declared on the stack along the call chain, not for deep recursion.

### `spike_napi` is Skipped, so coredcc's TS suites never ran
- **Symptom:** ctest lists `spike_napi` under "did not run" (Skipped, exit 77) while reporting 100% passed. With `-V`
  it says `skipped: missing dev dependencies; run "npm ci" in ...\extern\coredcc\tests\wasm`, though that folder has a
  `node_modules`.
- **Cause:** the `node_modules` was installed before coredcc `4e591cc`, which moved the suites from `esbuild-wasm` to the
  native `esbuild`. `run.mjs` looks for `node_modules/esbuild` and finds only the old package.
- **Fix:** `npm ci` in `extern/coredcc/tests/wasm` (its `node_modules` is ignored; the lockfile has everything). npm warns
  that esbuild's postinstall didn't run; the suites work without it, since the binary comes in `@esbuild/win32-x64`.
- **How to spot it next time:** ctest's "The following tests did not run" after a passing run. A skipped test didn't
  pass, so read the reason before counting it.

### A test reads another worktree's files, or can't find its data although the files are there
- **Symptom:** `forgedcc_render_dump`, built in one worktree, looked for its test data in another one, which had been deleted.
  While the other worktree exists, nothing fails: the program reads that worktree's files.
- **Cause:** the build cache. `tools/cache.mjs` gives sccache the folders of all worktrees as base directories, and sccache
  takes them out of the preprocessed source before it makes the key. A path from a compile definition is a string literal in
  that text. So two worktrees have one key, and the second gets the first one's object, with the first one's path in it.
  - Found in place on 2026-12-25: `forgedcc_renderkit_tests.exe` of one worktree had the `tests/data` of another in it.
  - A second definition with a hash of the checkout doesn't help. The key has the preprocessed text and not the `-D`
    options, so a definition that the source doesn't use isn't in it (tried in two folders with a cache of their own).
- **Fix:** `forgedcc_define_path(<target> <NAME> <path>)` (`cmake/ForgedccPaths.cmake`) defines the path as `C:/./dev/...`.
  That is the same folder, but sccache doesn't recognize it as a base directory, so it stays in the key. Only sources that
  use the path lose the sharing.
  - Configuring stops if a compile definition on any of forgedcc's own targets (or on one of their sources) contains a
    plain absolute path. This check doesn't see a path that a script writes into a generated source.
  - **UberTopo's tests** have such paths too (`UT_PROC_DATA_DIR` and three more), and `test_proc_run` deletes the folder that
    `UT_PROC_GRID_DIR` names. `forgedcc_rewrite_defined_paths` changes them in forgedcc's build when it is configured.
    coredcc has none: it compiles its fixture in as bytes.
  - `__FILE__` can still name another worktree, and so can a compiler warning from the cache and the debug info. In
    forgedcc, coredcc, UberTopo and litestl `__FILE__` is only printed. Don't open files relative to it.
- **How to spot it next time:** `grep -aoE 'C:/(\./)?dev/forgedcc[^/]*/(tests|extern|source|build)/' <program> | sort | uniq -c`
  names a worktree that isn't yours. Programs are right after the next build with the fix.

### Tests overflow the stack (0xC00000FD) only since a compiler flag changed
- **Symptom:** with clang-cl, `render_extract_faces` and `render_extract_face_paths` crash with "stack: 1020 KB used of 1024 KB" and
  no output, always, after `/Ob2` replaced `/Ob1` in RelWithDebInfo. MSVC's pass with the same flag.
- **Cause:** more inlining puts the locals of several functions into one frame, and the tests' functions hold whole
  documents and worlds as locals. The program's stack is 1 MB. No recursion is involved.
- **Fix:** the root's `CMakeLists.txt` sets `/Ob2` for cl only. It made cl's tests about a quarter faster, and clang-cl's no faster.
- **How to spot it next time:** a crash before the first line of output, in a test that didn't change. Put large locals in
  functions of their own or on the heap, or go back to the old flag.
