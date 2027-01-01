# Renderer pipeline: results of stages 5 and 6a

Copied from the renderer pipeline's implementation plan when it was removed. "The plan" below means that file; its
text is in git history at `docs/plans/2026-12-17-renderer-pipeline-implementation.md` (last in commit 31b82c8's tree).
The renderer as it is now is described in [docs/renderer/](../../renderer/README.md).

## Stage 5: accumulated frames

### Tests
- `average_exact`: 7 samples, each also drawn alone with its shift, averaged in C++. The sums agree within 1e-5, relative.
- `average_one`: N = 1 is byte-identical to a render without the setting, also right after a call with N = 16.
- `average_rules`: a repeated call with N = 16 writes 0 bytes and encodes nothing. One moved object writes 176 bytes.
- `average_data`: ids, depth and normals equal those for N = 1.
- `average_edge`: a slanted black and white edge at N = 64 is within 0.03 of its true coverage.
- `average_again`: two processes give the same bytes.
- **Time:** 64 samples with one shadowed point light at 512² take at most 1.5 s on WARP. *Provisional:* a sum of the parts
  in experiment 3, which doesn't include the averaging.

### Outcome (2026-12-19)
Built on branch `renderer-5`, on master f23ee3e and the docs commit c1d36b3.
- **Pressure test:** this stage has no record of its own; the plan's "Pressure test" section (the last) covers every
  stage, this one included. B8 settles claim 28 there.
- **B8** (`tests/render/experiment_b8.cc`, run by hand): a made-up sample pass and `average` at 4096², 64 samples, each
  way of submitting run twice in both orders.
  - **RTX 5050,** 1,500 steps of `sin` a pixel, 115 to 235 ms a sample: every way took about 7.3 s once the clocks had
    risen. The longest wait was 116 ms waiting after each submit, 912 ms every 8th, 913 ms with 8 samples a submit, and
    3.5 s only at the end. No error, no lost device; private memory stayed at 0.84 to 0.89 GB.
  - **WARP,** 64 steps, about 0.9 s a sample: every way took 55.8 to 57.5 s. WARP's submits block, so the waits change
    nothing. Private memory stayed at 0.68 to 0.69 GB.
  - **The real renderer,** 1,000 boxes at 4096² with 64 samples: 1.35 s on the RTX 5050 with 16 lights, AO, outlines
    and cavity (3.0 GB at most); 16.6 s on WARP with AO (3.1 GB at most), which also gave the slow call's warning.
  - **So the stage's way is built:** one sample a submit, a wait after every 8th (`kSamplesBetweenWaits`), with no
    fallback needed.
- **What was built:**
  - `settings.accumulate` (1 to 4,096) and `result.samples`, through `FrameSettings::accumulate` and
    `FrameOutputs::samples`.
  - `PassRate` (`Once`, `PerSample`, `FirstSample`) on each pass, and `TargetDesc::carries`. `planFrame` gives each
    pass its rate, the samples' first and last positions, and lives that cover the samples where a target carries, is
    used both in and after them, or is made in sample 0 only. An output made in the samples that doesn't carry is
    copied at the end of sample 0 (`Life::early`). A pass that runs once between per-sample passes is refused.
  - `Renderer::submitSamples`: one encoder and one submit a sample. Passes that run once before the samples go into
    sample 0's encoder, those after them into the last one's.
  - The passes `average` and `average_lines` (`passes/average.cc`, `shaders/average.slang`): sums that take turns,
    `radiance_sum_0/1` in `rgba32float` and `factor_sum_0/1` in `r32float`. The tone map reads them with the exposure
    over N, and the lines' factor over N.
  - The view's `UniformRecords` holds one record a sample. `reserve` grows only the big buffer, so bind groups made
    on the small one stay valid. Each sample's projection is shifted by `shiftedView`; the sun's map, the cubes and
    culling use the unshifted view.
  - `render/lights/samples`: R2 shifts and AO's turn (the golden ratio's sequence), no GPU.
  - The warning for calls over 10 s (`RendererTuning::slowCallSeconds`).
- **Differences from the plan:**
  - **`average_edge` judges the mean along the edge, not each pixel.** No 64 points place every pixel's coverage
    within 0.03: R2 and Halton both leave a worst pixel of about 0.075, since the half-plane discrepancy falls as
    N^-3/4. The test asks for a mean of at most 0.03 and a worst pixel of at most 0.08. On the GPU, 64 samples give a
    mean of 0.015 and a worst of 0.046, against 0.21 and 0.47 for one sample. `render_samples` checks the sequence
    itself, without a GPU.
  - **Two outputs and one setting for tests:** `outputs.radiance` (sample 0's light before the tone map),
    `outputs.radianceSum` (the sum; refused with N = 1) and `FrameSettings::firstSample` (draw sample i alone).
    `average_exact` uses them.
  - **The sequences don't depend on the light's place yet:** lights have no size until 6b, so only the sample number
    matters.
  - **The prepass runs in every sample only when AO or lines are on;** otherwise it runs in sample 0, as does
    `back_faces`.
- The tests below all pass on WARP and on the RTX 5050.
  - `render_average_exact`: 7 samples against each drawn alone, summed in C++; the worst relative error is 0.
  - `render_average_one`: N = 1 is byte for byte a render without the setting, also right after N = 16.
  - `render_average_rules`: the first call writes 95,560 bytes and encodes 2 bundles; again, 0 and 0; one moved
    object, 176 bytes and 0 bundles.
  - `render_average_data`: depth, normals, ids, faces, the back faces' mask, AO, the lines' factor and sample 0's
    light equal N = 1's; the picture does not.
  - `render_average_edge` (above) and `render_average_again`: two processes give the same hash.
  - `render_samples` (no GPU) and `pipeline_samples`: the plan for 2 and 3 samples run pass by pass on the assigned
    textures, over 64 switch combinations and 255 sets of outputs; no read finds another target's content. With the
    lives' stretching removed it does, which shows the test can fail. It also has made-up lists for a target made
    before the samples, and for a pass that runs once between them.
  - `forgedcc_smoke`: `accumulate = 8` through Node, its passes and ids, and 5,000 refused.
- **The diff, reviewed:**
  - **How long targets live:** the sums carry, so they live from the first sample's pass to the tone map; a target
    made before the samples and read in them lives to the last sample, so no sample's pass is given its texture.
    Both are in `pipeline_samples`.
  - **The small view buffer** holds the last sample's view after an accumulated call; record 0 is copied into it at
    the start of every call, which `average_one` checks after N = 16.
  - **The running sum's precision:** at 4,096 samples a float32 sum of half floats is off by at most 1e-6 relative
    for values from 0 to 1, and 9e-6 with 1% of samples at 1,000 times the rest. Both are far under 1/255.
- **Frame times** (`forgedcc_render_times`, 512², `--cores 3`, 15 repeats, 4 rounds in rotating order; the median of
  the rounds' medians of the unchanged frame's render time). Before is c1d36b3. Load 4 to 13%.

  | | 100 boxes | 1,000 boxes | 100, one shadowed point light | 100, 64 samples | 100, 1 light, 64 samples |
  |---|---|---|---|---|---|
  | WARP, before | 19.05 ms | 46.05 | 23.76 | | |
  | WARP, after | 18.77 | 46.37 | 23.80 | 601.7 | 871.6 |
  | RTX 5050, before | 2.19 | 4.54 | 2.23 | | |
  | RTX 5050, after | 2.20 | 4.44 | 2.33 | 7.40 | 7.75 |

  - **Single frames are unchanged:** within −1.5% to +0.7% on WARP, and within 0.1 ms on the RTX 5050.
  - **64 samples with a shadowed point light take 0.87 s on WARP,** under the limit of 1.5 s. A sample costs about
    half a single frame, since the main pass has no multisampling.
- **The suite** (`node tools/s3.mjs native-clang-release --jobs 2`, one run, no retry): 672 of 672. coredcc's own
  `extern/litestl` stayed uninitialized, and coredcc's submodule was clean afterwards.
- **MSVC** (`native-msvc`, RelWithDebInfo): `forgedcc.node`, the renderer, the host, `forgedcc_render_tests`,
  `forgedcc_pipeline_tests`, `forgedcc_samples_tests`, `forgedcc_experiment_b8`, `forgedcc_render_dump` and
  `forgedcc_render_times` build with no warning from forgedcc's own files, after two fixes in the new tests (C4459,
  C4456). There, `pipeline_*`, `render_samples` and every `average` case pass on both adapters, and the dump on WARP
  matches clang's 62 files.
- **Pictures:** at N = 1, all 62 dump files are the same as before on both adapters, and so is every test's picture.
  - `c:/dev/artifacts/stage5-edges_forgedcc_forgedcc-1_2026-12-19.png`: the design's part under the inspect preset
    on the RTX 5050, a crop enlarged 3 times: one sample a pixel, 4 multisampled, and 64 accumulated. Only the last
    smooths the outlines, which are drawn after the multisampled pass.
- **Docs:** `CLAUDE.md`'s "Layout", `docs/rendering.md`'s "Accumulated frames", the C5 row of `docs/tasklist.md`, B8 in
  "Before building" and claim 28, and `docs/debugging.md`'s entry on the edge's worst pixel.

## Stage 6a: the light block's units

### Tests
- `renderkit_light_v1`: the document saved in stage 1 loads with the right value in the right member for each of its
  lights, nothing in `unread`, and no issue in the report. Saved again and loaded, it is the same.
- `renderkit_light_alias`: read, write and undo through `intensity`, for each kind, and after a change of kind. A watcher
  on either name fires for a write to the other, and for its undo.
- `scene_lights_v1`: stage 1's document with geometry draws the same bytes as lights made by commands with the same
  values.
- The existing tests that use `intensity` by path stay as they are, as the proof for scripts. New tests use the new names.
  `test_renderkit.cc:487` reads the C++ member, which goes, so that line changes.

### Outcome (2026-12-19)
Built on branch `renderer-6a`, on master b07d461.
- **Pressure test:** this stage has no record of its own; the plan's "Pressure test" section (the last) covers every
  stage, this one included. Claims 17 to 20 are about this stage; see "The coredcc behaviour relied on" below.
- **The coredcc behaviour relied on,** checked by reading at coredcc 994f78e before building, and then by the tests:
  - A write by path notifies only the member named: `api/resolve_write.cc`'s `writeAt` posts
    `(owner, member name)` and then calls the member's update function.
  - Undo and redo go through `core.property.set` (`command/set_property.cc`). With a `save`, they call its restore and
    then `written()`, which posts and calls the update function; without one, `setStoredValue`, which is `writeAt`.
  - `BlockReader::bag()` leaves an entry no def takes in `unread`, and `BlockReader::version()` gives the payload's
    version (`lib/block_io.h`).
  - A payload newer than the registered version makes the block a placeholder (`lib/io/fill.cc`, `why`).
- **What was built:**
  - `render.Light`: `illuminance` (100,000 lux), `luminousIntensity` (1,000 cd) and `luminance` (5,000 nits), each
    with its unit family and the range 0 to 1e12, in place of `intensity`. `defaultIntensity` is gone;
    `renderkit::lightIntensity` gives the member for a light's kind, which the extractor reads.
  - Payload version 2. Reading version 1 takes `intensity` from `unread` into the member for the light's kind, and
    only when `in.version()` is below 2. A value its def wouldn't have taken (not a number, or out of range) stays in
    `unread`, as `bag()` would have left it.
  - `intensity`: a Private member without storage, whose accessor reads and writes the kind's member and whose `save`
    keeps all three.
  - Update functions on `kind`, `intensity` and the three members that post a change of the whole block.
- **Differences from the plan:**
  - **The renderkit tests' harness moved to `tests/renderkit/bare.h`,** so the new cases could have a file of their
    own: `test_renderkit.cc` was at 32.6 KB.
  - **`forgedcc_renderkit_tests` links coredcc's `coredcc_bind`,** for the catalog check. The kit itself links
    nothing new, and `renderkit_scan` passes.
  - **The soft ranges** (for sliders) are mine: 0 to 200,000 lux, 0 to 100,000 cd and 0 to 100,000 nits.
- **What a script or a saved file sees beyond the plan:**
  - The light block declares **units for its three new members** (lux, candela, cd/m²), so that a UI window can show the units. No window was looked at.
  - **A write of `kind`, `intensity` or one of the three members posts every aspect of the block,** through the
    update function, besides the member's own post. Watchers re-read the block's paths, and graph kernels that follow
    the block run again; nothing else changes.
  - **The C++ `renderkit::defaultIntensity` is gone,** and `Light::intensity` with it. No host besides forgedcc uses
    them.
- **Tests,** all passing:
  - `renderkit_light_v1`: `renderkit_lights_v1.coredcc` loads with no issue and no placeholder, each light's value in
    its kind's member, the other two at their defaults, nothing unread, and `intensity` by path equal to the member.
    Saved again (version 2) and loaded, it is the same, and saving that gives the same bytes. An `intensity` entry
    in a version 2 file stays in `unread`, and the sun keeps its 50,000 lux.
  - `renderkit_light_alias`: for each kind, `intensity` is its member, and a write, its undo and its redo change only
    that member. Across a change of kind, each of three undos and redos gives all three members back. With the kind
    changed without undo after a write of `intensity`, undoing that write still puts back all three; without the
    `save`, it wrote 100,000 cd. Watchers of `intensity` and `illuminance` each hear a write of the other, its undo and
    its redo; a watcher of `luminance` stays quiet. The catalog leaves `intensity` out and lists the three.
  - **The tests can fail:** with the version check, the update functions and the `save` all removed, `light_v1`
    failed on the stray `intensity` and `light_alias` 7 times.
  - `scene_lights_v1` (WARP and the RTX 5050): `scene_lights_v1.coredcc` draws the same picture, depth and ids as the
    same scene made now with the new members, and the same warning.
  - `renderkit_light` reads `illuminance` where it read the C++ `intensity`. The tests that use `intensity` by path
    (`render_extract_lights`, `scene_match`, `forgedcc_smoke` and others) are unchanged and pass.
- **The review:**
  - As described above, **undo after a change of the light's kind** restores the old values exactly.
  - **An `intensity` in a version 2 file** stays in `unread`: above.
  - **An older forgedcc with a version 2 file,** tried: b07d461's `forgedcc_render_dump` drew a version 2 copy of
    `scene_lights_v1.coredcc` with its boxes and camera, but "lights from settings": the five lights were placeholders.
    Only `scene_display.png` differed from its picture of the version 1 file.
  - **The catalog and the window:** both leave out Private members (`bind/catalog.cc`, and `bind/meta.cc`'s
    `writeStruct`, which the window reads). The catalog is checked in `light_alias`.
- **Pictures:** all 62 dump files are the same as stage 5's on both adapters, `scene_*` (the version 1 document)
  among them.
- **The suite** (`node tools/s3.mjs native-clang-release --jobs 2`, one run, no retry): 676 of 676. coredcc's own
  `extern/litestl` stayed uninitialized, and coredcc's submodule was clean afterwards.
- **MSVC** (`native-msvc`, RelWithDebInfo): `forgedcc.node`, the kit, `forgedcc_renderkit_tests`,
  `forgedcc_scene_tests`, `forgedcc_extract_tests` and `forgedcc_render_dump` build with no warning from forgedcc's own
  files, and no fix was needed. There, the `renderkit_*`, `render_extract_*` and `forgedcc_scene_tests` cases pass, 64 of
  64, `scene_lights_v1` on both adapters among them. The dump on WARP matches clang's 62 files.
- **Docs:** `docs/rendering.md`'s "The scene's lights", the C5 row and the open item about units in
  `docs/tasklist.md`, the line in `docs/plans/2026-12-03-c3-neutral-blocks.md`, `CLAUDE.md`'s "Layout", and
  `docs/debugging.md`'s entry on a restored file that ninja didn't rebuild.
