# Debugging guide

Running notes on how to diagnose problems in this project. Add an entry whenever a bug
took real effort to find, or when you learn a diagnostic technique worth reusing.

## Entry format

- **Symptom:** what you saw
- **Cause:** what was actually wrong
- **Fix:** what changed (commit hash if useful)
- **How to spot it next time:** the check, log, or tool that reveals it

## Entries

### Headless: "What info did is lost. No document is open." after a worker was killed
- **Symptom:** `forgedcc_headless` fails now and then, in `restarts.ts`, "without a document a restart changes nothing for the client":
  `restarted` is that text, not `undefined` (CI run 52420907484, about 1 run in 3).
- **Cause:** the supervisor gives the client its answer before the worker's checkpoint (`kept`) arrives. A worker killed between
  the two left the request marked as lost, even with no document open and a request that can't make one.
- **Fix:** `Supervisor.keep` marks a request lost without a document only for `document.new` and `document.open`. `restarts.ts`
  tests both cases deterministically, by ending the worker after the answer and before the checkpoint (`diesOnceAfter`).
- **How to spot it next time:** a restart notice that names a request which changes nothing. Look at where the kill lands
  relative to the `kept` message, not at the request.

### MSVC: fatal error C1128 in one of UberTopo's tests or benchmarks
- **Symptom:** only the `native-msvc-release` job fails, while building, with "number of sections exceeded object
  file format limit: compile with /bigobj" for a file under `extern/UberTopo/source/ubertopo/tests/dcc/`.
- **Cause:** a dcc test or benchmark grew past `cl`'s section limit after an UberTopo pin. UberTopo's own CI
  doesn't build them with `cl` at RelWithDebInfo, so forgedcc's MSVC job is the first to fail.
- **Fix:** in UberTopo, where the target is made: `ut_test` gives every dcc test `/bigobj` (UberTopo#17), and the
  benchmarks' loop gives it to them (UberTopo#22).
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
- **How to spot it next time:** the error names the second alternative of the pattern as a command.

### S3 tests fail with "does not contain a CMakeLists.txt" in coredcc's extern/litestl
- **Symptom:** `host_litestl_config_*` and `spike_napi` fail, and the report says coredcc's own `extern/litestl`
  was already initialized.
- **Cause:** two `tools/s3.mjs` runs at once. One initialized coredcc's `extern/litestl` (its second pass) while the
  other's tests were reading it half cloned.
- **Fix:** `s3.mjs` takes a lock (`build/s3/s3.lock`) and refuses to start while another run holds it.
- **How to spot it next time:** a run whose report says "initialized" at the start, when the previous one
  deinitialized it.

### A depth output is off by up to 5e-5 relative, on WARP and hardware alike
- **Symptom:** C2's prepass test found linear depth 2–4e-4 above the ray-traced value on some faces, the same
  on WARP and the RTX 5050, though the shader computes it in float from positions near the camera.
- **Cause:** not precision. D3D12 rasterizers snap vertex positions to 1/256 pixel, which moves a triangle by up
  to about 1/512 pixel. Any attribute at a pixel's centre is exact only for the moved triangle, so where the
  depth changes 0.1 a pixel (a face seen nearly edge-on), it is off by about 2e-4.
- **Fix:** the test allows a shift of 1/256 pixel along the gradient, traced in C++
  (`tests/render/test_renderer.cc`, `testPrepass`).
- **How to spot it next time:** divide the error by the attribute's gradient in pixels. A shift of 0.002 pixel
  or less, the same on every adapter, is snapping; 0.5 is a pixel-centre convention; anything else is a bug.

### A background pixel fails once MSAA is on, though one sample passed
- **Symptom:** with 4 samples, C2's `render_main` and `render_ibl_image` found a few "background" pixels off by
  up to 0.15, all on one row along the plane's far edge. Interior face pixels were fine, and so was the image
  with 1 sample.
- **Cause:** the tests. They checked that face pixels were away from edges (`interior`), but took every pixel
  whose centre ray missed everything as background. The plane's far edge passed within 0.005 pixel of that row's
  centres. With one sample, the centre decided the pixel, so the test agreed by luck. With four, the pixel is
  rightly a blend.
- **Fix:** background pixels go through `interior` too (C2 step 7).
- **How to spot it next time:** find where the failing pixel's neighbours change in the 1-sample image. Pixels on
  one row or column at a silhouette are an edge that the test didn't exclude. Solve for the edge's row
  analytically before suspecting the rasterizer.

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

### A new block made by a command has the previous call's values
- **Symptom:** in C3 step 3, `render.material.new(name='Steel' metallic=1.0)` right after
  `render.material.new(name='Red' baseColor=(0.8, 0.05, 0.05))` made a red metal; the picture showed a dark red box
  where a grey metal was expected.
- **Cause:** coredcc's `invoke` fills inputs the call didn't give from the command's last-used values
  (`LastUsedStore`), and only then from their defaults. Every input of a top-level command is remembered unless
  its def has `PropAccess::NotRemembered` (or is a Pointer or a Collection).
- **Fix:** inputs that describe a block being made are `NotRemembered`, so what a call leaves out is the default
  (`kits/renderkit/src/material.cc`). Remembering is right for an operator's settings (an extrude's distance), not
  for the values of a new thing.
- **How to spot it next time:** a value that depends on what ran before. Run the same call in a fresh document; or
  read `commandDefaults["<command>"]` on the root, which shows what the next call would take.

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

### A generated program fails with "'@interpolate' can only be used with '@location'"
- **Symptom:** C4 N4's compiled networks all fell back to the fixed material; the frame's problem read "WGSL
  errors: line 80: '@interpolate' can only be used with '@location'". N2's hand-written program, which reads
  `VertexOut`'s fields inside `mainFragment`, compiled.
- **Cause:** the generated code passed `VertexOut i` to a function in `nodes.slang`. Slang's WGSL then declares
  `VertexOut` as an ordinary struct for that parameter, and keeps `@interpolate(flat)` on its `nointerpolation`
  field (`slot`) without a `@location`, which Dawn's WGSL reader refuses.
- **Fix:** pass the fields a function needs (`principled(i.position, i.normal, …)`), never the entry point's
  input struct (`render/shaders/nodes.slang`).
- **How to spot it next time:** an `@interpolate` error in a program's problem. Keep `VertexOut` inside entry
  points.
- **Again in renderer stage 3a (2026-12-18):** the plan's `litAt(VertexOut i)` hit the same error in every program.
  `litAt` takes `FragmentIn` (`mesh_interface.slang`), a struct with the same fields and no semantics, and each entry
  point copies `VertexOut` into one.

### AO is darker than it should be on an open plane
- **Symptom:** renderer stage 3a's `ao_plane`: a flat plane, where AO must be 1, came out at 0.88 at worst in
  perspective, and less so orthographic. Each fix below took a piece off; none alone was enough.
- **Causes, in the order found:**
  - A sample's screen position snaps to a texel, so its depth belongs to a point slightly off the slice. On a plane
    seen at a slant, that point is above or below the slice's line and reads as a horizon. Fix: move each sample's
    position back along the tangent plane into the slice before using it (`ao.slang`).
  - The first pass clamped each texel to [0, 1], so noise above 1 was cut and the blur's mean fell. Fix: clamp after
    the blur.
  - At the picture's border the blur's 4×4 window was cut short, and the texels left were all on one side. Fix: shift
    the window inside the texture.
  - The blur dropped texels by a fixed depth difference, which on a grazing plane dropped most neighbours. Fix: compare
    each texel with the depth the centre's slope predicts (`gentlerStep`, `ao_blur.slang`).
  - Slices spaced evenly on the screen are not spaced evenly around the view direction in perspective. Fix: space
    them around V and project each slice's direction to the screen.
- **What is left:** texels within 8 of the picture's edge, many of whose samples fall off the screen, are up to
  0.023 dark; the test records them and checks the rest (0.0003 at worst).
- **How to spot it next time:** print the half-size AO as a grid of numbers (`FrameOutputs::ao`, `OutputSet::ao`)
  and look where the error sits: the whole plane, the border, or grazing parts.


### A new pipeline fails with "Entry point "X" doesn't exist in the shader module"
- **Symptom:** every frame fails with "a pipeline failed: validation error: Entry point ""meshFaceVertex"" doesn't
  exist in the shader module [ShaderModule "mesh"]", although the entry point is in the `.slang` file (stage 3b).
- **Cause:** `gpu::compileForLayout` compiles only the entry points it is given, and the module's WGSL holds only
  those. A new entry point in an existing file has to be added to that list, in `Renderer::init` or the pass's own
  init (`initLines`).
- **How to spot it next time:** the entry point named in the error is missing from the list beside the module's
  name in the `compileForLayout` call.

### compareRenders reports changes after an edit that keeps the surface (another triangulation)
- **Symptom:** an edit that only triangulates a face again, such as a vertex in the middle of an edge, gives
  `same` false (stage 3c). It reports tens to hundreds of pixels, mostly on faces seen at an angle, and more at
  small sizes.
- **Cause:** the depth moves by a fraction of a pixel's footprint, up to 1/76 along the view in stage 3c's nine
  views. That follows the pixel's size, not the depth, so a tolerance relative to the depth (the plan's 1e-5) can't
  hold. A few pixels on an edge also flip to the neighbouring face, because the edge's new vertex is snapped to
  another place.
- **Fix:** compare the move along the surface's normal in footprints, which stays under 1/346. Forgive a face flip
  whose depth agrees and whose faces neighbour each other. See `host/render/compare.cc`.
- **How to spot it next time:** `forgedcc_scene_tests compare_tolerance` prints the table. If a change on an
  unedited face goes with a depth change of a small fraction of a footprint, it is the triangulation, not the edit.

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

### A shadow test calls lit points wrong where nothing is wrong
- **Symptom:** `cube_*` (`tests/render/test_cubes.cc`, stage 4b) reports points "deep in light" with a visibility of
  0.6 to 0.9. They are either inside another solid or a few centimetres from the light.
- **Cause, inside a solid:** the deep test casts rays from a grid of points around the pixel. A ray that starts inside
  a box meets only its back faces, which a front-face test doesn't see, so the point looked lit. A 7 × 7 grid also
  stepped over a sliver of 0.175 mm between two parts.
- **Cause, near the light:** the visibility is read back through Reinhard, x / (1 + x), in half floats. Where x is in
  the hundreds, 1 − x / (1 + x) is a few ulps, and its inverse can't tell 1 from 0.8.
- **Fix:** 13 × 13 points, each kept only if nothing lies between it and the pixel's point (a two-sided segment test),
  and pixels whose unshadowed Reinhard is over 0.95 counted as "too bright to judge" instead.
- **How to spot it next time:** print the wrong points' world positions. Points inside a part, or ones whose
  visibility doesn't change with the bias at all, are the test's, not the renderer's.

### An accumulated edge misses 0.03 at one pixel with 64 samples
- **Symptom:** the first version of `render_samples` (`tests/render/test_samples.cc`, stage 5) asked every pixel along
  a slanted edge to be within 0.03 of its true coverage at 64 samples. The worst pixel was off by 0.0755.
- **Cause:** the sequence, not the code. A pixel's error is the R2 points' discrepancy for one half-plane, which falls
  only as about N^-3/4. Over all edge angles and offsets some pixel reaches about 0.075 at 64 samples, with R2 and
  with Halton (2, 3) alike; the mean along the edge is 0.028 to 0.030.
- **Fix:** the tests judge the mean along the edge (at most 0.03) and the worst pixel (at most 0.08), and check that
  both fall from 16 to 64 to 256 samples.
- **How to spot it next time:** before blaming the shift or the averaging, compute the same coverage on the CPU from the
  sequence alone. If the CPU gives the same worst pixel, the limit is wrong.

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

### `area_light` finds the diffuse light 8% off at grazing angles on a smooth floor, and only there
- **Symptom:** while stage 6b's test was written, the diffuse light was 8% too low at 3 of 680 points, all at roughness 0.05
  and NoV near 0.2, where the light's mirror image covers the pixel. Everywhere else it was within 5%.
- **Cause:** the test, not the shader. Diffuse light is the difference of two pictures, a white floor and a black one, read
  as half floats. Under a bright highlight (30) a half float's step is 0.016, and the diffuse light there is 0.2.
- **Fix:** the test allows one step of the larger value (`test_area.cc`).
- **How to spot it next time:** errors only where a large value is subtracted. Compare the error with the half float's
  step, value / 1024.

### Shadows from the environment leave light under a block's walls, on a wide floor only
- **Symptom:** while stage 7 was written, `sky_even` passed with a floor of 8 m and failed with one of 40 m: points at the
  foot of the block's walls were up to 0.41 of the open floor's light off, however many samples there were.
- **Cause:** the map's size, not the method. A map of 1,024 texels over 40 m has texels 4 to 6 cm wide, and the bias
  grows with them, so the foot of a wall counts as lit.
- **Fix:** the map has 2,048 texels a side, as the sun's (`FrameSettings::environmentShadowSize`).
- **How to spot it next time:** more samples don't shrink the error. Draw the same view with a map twice as large and see
  whether it does.

### An object with a negative scale is drawn inside out, almost black
- **Symptom:** a mirrored object shows its far sides instead of its near ones, and `backFaces` "marked" marks a closed solid.
- **Cause:** a matrix with a negative determinant turns every triangle round, and the pipelines cull by which way they go.
- **Fix:** the cache draws such an object with a second index buffer, each triangle the other way round
  (`RenderCache::syncTurned`). The shadow maps draw both sides and never needed it.
- **How to spot it next time:** the test `render_mirrored` compares every output with a mesh made already mirrored. Code
  that makes a mesh winds it for the mesh's own frame and leaves mirroring to the renderer.

### forgedcc_smoke times out in esbuild on CI
- **Symptom:** `spawnSync … ETIMEDOUT: …/esbuild-wasm/bin/esbuild (limit 60 s)` after `== suite`, and the test fails at
  about 65 s. Seen twice on CI (runs 50532637405 and 50557884272), never here.
- **Cause:** not known. It is stuck, not slow: the steps before it took 4 s together, and esbuild takes a few seconds in
  runs that pass.
- **Fix:** `tests/node/run.mjs` runs a bundling step that timed out once more. esbuild only writes its own output file,
  so a second run is safe. That was not enough: in run 51418081055 both tries got stuck. Since then the suites are
  bundled by the native `esbuild` package, not `esbuild-wasm`, as coredcc's `tests/wasm` has been since coredcc `4e591cc`.
  An old `tests/node/node_modules` with only `esbuild-wasm` makes the test skip: run `npm ci` there.
- **How to spot it next time:** the log says "trying it again (2 of 2)". If that gets common, look at esbuild-wasm's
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

### A scene test fails once on CI with a wrong or unwritable file, and passes on the next run
- **Symptom:** one of a pair such as `scene_hdr` and `scene_hdr_hw` fails and the other passes. Seen as "can't write
  the .hdr file scene_sky.hdr" (`scene_transparent`, run 50719437727) and as a sheet's file with another picture's size
  (`scene_hdr`, `tiles.width == 2 * kWidth`, run 50721647708). The same code passes in other runs.
- **Cause:** ctest runs a case on WARP and on the hardware adapter at the same time. Both ran in one folder and wrote
  the same relative file names, so one could read or lock the other's file.
- **Fix:** `forgedcc_add_test` (`cmake/ForgedccTestPolicy.cmake`) runs each test in a folder of its own,
  `<build>/test-folders/<name>`.
- **How to spot it next time:** two tests that started together and use the same path. Files written to a fixed name in
  the temporary folder can still collide; add the process id to the name, or a `RESOURCE_LOCK`.

### A cut shows an object's old shape after it was hidden, edited and shown again
- **Symptom:** the cut face has the area and outline from before the edit, although the picture without a cut is right. It takes
  this order: a render with the cut, the object hidden, a render without the cut, the edit, the object shown, the cut again.
- **Cause:** the extractor forgot a mesh that no object used, and numbered its versions from 1 again when it came back. The cut
  view finds closed parts by mesh and version, and lets go of unused ones only in renders with a cut.
- **Fix:** one count of versions for all of an extractor's meshes, so none is given twice.
- **How to spot it next time:** a cache keyed by an id and a version is only as good as the promise that the pair never comes
  back. Look for a count that lives in something that can be dropped. `cut_view_hidden_edit` checks this one.

### A cut fails with "two meshes have the id 9223372036854775809", and the next one gives area 0
- **Symptom:** a render with a cut fails when several objects share one complex, such as linked duplicates. The same cut again
  gives area 0 for them, without a warning, also when all but one are hidden.
- **Cause:** objects that the plane cuts alike share a cut mesh. `SceneCut::apply` moved it from the kept meshes into the world once for each
  object, so the second move took an emptied mesh, and `restore` put that one back last.
- **Fix:** each mesh is lent once a frame (`host/render/cut.cc`).
- **How to spot it next time:** an id with its top bit set (9223372036854775808 and up) is a mesh that the cut made. Where data is
  moved out and put back, ask what happens when two users name the same item. `cut_view_linked` checks this one.

### A material's own vertex shader: "'@location(0)' appears multiple times", or UVs from the wrong set
- **Symptom:** Dawn refuses the WGSL of a generated program with "'@location(0)' appears multiple times". With that fixed, a
  program with two UV sets draws, without any error, the second set where it asks for the first, and 0, 0 for the second.
- **Cause:** two of Slang's rules.
  - A struct with semantics (`VertexIn`, `VertexOut`) that no entry point of the module takes gets location 0 for every field.
    The vertex shader used them as locals to call `transformVertex`.
  - A number at the end of a semantic is added to the location, even to one written out: `[[vk::location(5)]] ... : UV1`
    is at 6.
- **Fix:** the program calls `placeVertex`, which takes and returns no semantics (`mesh_interface.slang`), and its semantics end
  in letters, `UV_A` on (`programs.cc`, `withEntryPoints`).
- **How to spot it next time:** `network_nodes_uv` reads up to four sets at once and compares each. A test with one set, or
  with two equal ones, passes with the second fault.

### An accumulated frame's scattering is a few percent short near shadow edges, and more samples don't fix it
- **Symptom:** the light that scattering carries across a shadow's edge is a smooth 5 to 8% too low in a 16-sample frame,
  though each single frame matches Burley's profile within 1.5%. It looks like a bias, not noise.
- **Cause:** every pixel of a sample used the same offset of the radii's strata. The frame then integrated the profile's
  tail, which carries the light farthest, with one point a sample, and that quadrature error is the same in every pixel.
  Averaging 16 single frames drawn at samples 0 to 15 gave the same shortfall, which ruled out the tap count.
- **Fix:** in an accumulated frame each pixel shifts the sample's offset by a hash of its own (`scatter.slang`,
  `view.scatterPixel.w`). The error becomes per-pixel noise that falls with the samples.
- **How to spot it next time:** `render_scatter_edge`'s "16 samples" line prints the column 8 pixels into the shade
  against the reference. A smooth gap there that a single frame doesn't show is a shared sequence, not too few taps.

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

### Gathered light seems a few percent too bright in all, but only in some rooms
- **Symptom:** in rooms lit by a glowing panel 1 cm below the ceiling, the sum of the gathered light was 2 to 5% above path
  tracing's. It looked as if light got out through the gap.
- **Cause:** only every 25th point was judged. The strip of ceiling beside the panel is far brighter than the rest and narrower
  than the distance between two points. The blur spreads it to its neighbours, so whether the sum is right depends on which of
  these points are judged. With every point judged it was 0.999.
- **Fix:** none to the code. The tests judge the errors point by point, and the sum only loosely.
- **How to spot it next time:** `forgedcc_gather_times checks --scene "hanging" --every 1` against `--every 25`. If the sum
  changes by more than the noise, the points are too few.

### A test for light through walls passes although the test for walls is switched off
- **Symptom:** a dark room beside a lit one stayed dark in every picture, also with `HitGroups::divide` disabled.
- **Cause:** the wall stood exactly on the border of two cells. Cells are counted from the scene's centre, and the scene was
  symmetrical about the wall, so no cell ever had both sides in it.
- **Fix:** the worlds in `tests/render/gather/worlds.cc` aren't symmetrical, and `render_gather_walls` moves the camera a pixel
  at a time, so that a wall is also met by the blur in every position.
- **How to spot it next time:** break the code on purpose before trusting a test that expects 0.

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
  - Configuring stops when a target of forgedcc's own, or one of its sources, has a compile definition with a plain
    absolute path. Not seen: a path that a script writes into a generated source.
  - **UberTopo's tests** have such paths too (`UT_PROC_DATA_DIR` and three more), and `test_proc_run` deletes the folder that
    `UT_PROC_GRID_DIR` names. `forgedcc_rewrite_defined_paths` changes them in forgedcc's build when it is configured.
    coredcc has none: it compiles its fixture in as bytes.
  - `__FILE__` can still name another worktree, and so can a compiler warning from the cache and the debug info. In
    forgedcc, coredcc, UberTopo and litestl `__FILE__` is only printed. Don't open files relative to it.
- **How to spot it next time:** `grep -aoE 'C:/(\./)?dev/forgedcc[^/]*/(tests|extern|source|build)/' <program> | sort | uniq -c`
  names a worktree that isn't yours. Programs are right after the next build with the fix.

### A test that reads values from a picture's colors is slightly off, and more so on one adapter
- **Symptom:** `forgedcc_smoke` failed on the RTX 5050 only, in `uv.test.ts`: the UVs read from the colors were off by 0.0157, and 0.015
  is allowed. WARP had 0.0102.
- **Cause:** the scene had no light, so the render used its settings' default lights. They go by the exposure, so `ev100` = 30 doesn't
  make them dark, and even a black material reflects them: 0.004 to 0.01 was added to each channel. That also put blue on the border
  between two bytes, 231 and 232, and the adapters rounded it differently.
- **Fix:** the test's scene has a sun of its own, which that exposure does make black. The test also checks that blue is the same at every pixel.
- **How to spot it next time:** draw the scene with the emission off. The picture should be black.

### Black tiles past pixel 2048, in other places each run
- **Symptom:** tiles of 8 or 16 pixels just past x or y = 2048 or 4096 are black, or a soft shadow's color is off by one step there.
  Only on the RTX 5050 (driver 616.56), in about half the pictures, never seen in a process's first one.
- **Cause:** the driver. In a pass with two targets it can put the second target's clear on top of what the pass draws. A program
  with Direct3D 12 alone shows it too, and the debug layer finds nothing wrong with it.
- **Fix:** `tone_map`, `average_ratio` and soft shadows' `average` draw every pixel, so they load their targets, not clear them, and the pool
  clears new textures in a submit of its own ([renderer/frame.md](renderer/frame.md), "Full-screen passes don't clear").
- **What only looks like a fix:** clearing to 0, a submit for the pass, Dawn's `clear_color_with_draw`. Each still failed in some setting.
- **How to spot it next time:** make the pass's clear color magenta. If the tiles turn magenta, it is this. Compare many pictures:
  asking for more outputs, such as ids or depth, can hide it. The test is `render_average_wide_hw`.

### A cut face stays open though the mesh is closed
- **Symptom:** the cut view's warning about an outline that crosses itself, for one scene in hundreds.
- **Cause:** `arrange()` ran out of rounds. A crossing's point is rounded, so the halves bend and can cross a neighbour again.
- **Fix:** more rounds, and near splits after the fourth ([outcome](plans/2026-12-26-faster-cut/outcome.md), "Scene 314").
- **How to spot it next time:** `Arrangement::rounds` is `kMaxRounds`. If crossings double each round, segments nearly lie on each other.
