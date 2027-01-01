# Renderer pipeline: results of stages 1 to 2b

Copied from the renderer pipeline's implementation plan when it was removed. "The plan" below means that file; its
text is in git history at `docs/plans/2026-12-17-renderer-pipeline-implementation.md` (last in commit 31b82c8's tree).
The renderer as it is now is described in [docs/renderer/](../../renderer/README.md).

## Stage 1: the pass list and the target pool

### Tests
- `pipeline_plan` (no GPU): each output alone and all together run the expected passes; an unused pass is skipped; a
  missing maker, a second maker and a late writer of `id` are refused with their names in the text.
- `pipeline_combinations` (no GPU): every combination of the switches in `FrameInfo` and of the outputs gives a plan
  without an error. Each later stage adds its switches, so a conflict between two conditions fails here and not in a
  script.
- `pipeline_lives` (no GPU): targets share a texture only when their lives don't overlap, and an output never shares one
  with a later target.
- `render_outputs_kept`: with all five outputs asked for, each equals the one from a call that asks for it alone.
- `render_picture_off`: the first call of a process, without a picture, works; ids equal the ones drawn with the picture;
  no program is compiled; 20 such calls release no program; switching `picture` back and forth encodes no bundle after
  the first picture.
- `render_pool`: alternating two sizes 20 times makes each texture once; a size not used for 8 renders is gone; the limit
  of 256 MiB holds across a change between two large sizes.
- `forgedcc_render_dump` before and after, as in "Rules for every stage".

### Outcome (2026-12-17)
Built on branch `renderer-build`, in four commits, in the order of work above.
- **Pictures:** `forgedcc_render_dump` gives all 58 files byte for byte the same before and after, on WARP and on the
  RTX 5050. Two runs on one adapter are identical, so the check is exact.
- **Times** (`forgedcc_render_times 100 <adapter> 512 --cores 3 --repeat 15`, the old and new programs in turns):
  | Adapter | Rounds | Machine load | Before, median of the medians | After |
  |---|---|---|---|---|
  | WARP | 5 | 12–34% | 20.1 ms (render), 21.0 ms (total) | 19.4 ms, 20.3 ms |
  | RTX 5050 | 4 at `--repeat 40` | | 2.34 ms, 3.33 ms | 2.31 ms, 3.37 ms |
  WARP is about 3% faster, from the tone-mapped image that is no longer stored. The RTX 5050 is the same within its
  noise (a first run of 15 frames showed 9% slower; 40 frames in swapped order showed no difference).
- **Memory:** the default frame takes 68 bytes a pixel in 5 textures (`pipeline_lives`). Alternating 256² and 320²
  makes 10 textures once; 8 frames at 384² destroy them; after 2048² then 2000², 499 MiB are live and 240 MiB of
  them unused (`render_pool`).
- **Without the picture:** the first frame runs the prepass alone, compiles nothing, and gives the ids, depths and
  normals of the picture byte for byte. The first picture after it encodes 6 bundles (the prepass's again, for the
  new group 0); switching back and forth afterwards encodes none and writes 0 bytes (`render_picture_off`).
- **Tests:** `pipeline_plan`, `pipeline_combinations` (160 plans, 96 refused: an output of the picture without it),
  `pipeline_lives`, and `render_outputs_kept`, `render_picture_off`, `render_pool` on both adapters. Also
  `scene_picture_off`, not in the list above: the same through `forgedcc::render`, with `colorAt` −1, no exposure
  warning, and the refused picture file. Every test that existed passes unchanged, `test_rules.cc` included.
- **Full suite:** `node tools/s3.mjs native-clang-release --jobs 2` passed, 570 of 570, with no retry with coredcc's own
  litestl, which stayed uninitialized. **MSVC** (`native-msvc`, RelWithDebInfo): `forgedcc.node` and the host,
  renderkit, extract, network, render, pipeline and scene tests, the dump and the times build with no `warning C` from
  forgedcc's files (the only ones are litestl's C4068 on `#pragma STDC` in `predicates/expansion.h`).
- **Saved documents** (`tests/data/`): `renderkit_lights_v1.coredcc`, written by `forgedcc_renderkit_tests write_v1`
  in a bare Runtime, which reads it back with no issue and no placeholder; `scene_lights_v1.coredcc`, written by
  `forgedcc_render_dump save-scene`, which also draws it as its first document. The light that doesn't cast is a
  point light (`Lamp`), and the one with an image path is a second environment (`Studio`), which today's extractor
  leaves out with a warning.

What differs from the text above:
- `PassDesc` has `bool bundles`: `checkPasses` has to know which passes draw through bundles to refuse a pooled
  target there (the "Risks" item).
- `FramePlan::Life` has `standIn`. `FrameContext` has the pass's `position`, `view(name)` and `store(name)` (store
  when a later pass or an output uses the target, else discard), and the pool is not const: bind groups are kept in it.
- **A target's texture usage flags don't change between frames** (`targetUsages`). The flags are attachment, binding if any pass reads it,
  copy source if it can be an output. Otherwise `normal` would need a new texture whenever the normals were asked for.
- `sun_map` is not pooled and the main pass only `Reads` it. Without the shadow pass the plan marks it a stand-in, and
  the renderer binds what it binds today: the real map once a picture has made it, the 1×1 `noShadow_` before.
- **Files not in the table:** `pipeline/handles.h` (releasing handles, making textures and bind groups, which
  `renderer.cc` had to itself), `passes/lists.cc` (bundles, shared by the drawing passes) and `passes/frame.cc` (the
  list of passes and targets). `host/render/` has `settings.h` and `result.h`, which `render_api.h` includes.
- The error for a picture file without the picture says what to do: "… Leave out displayPath, or set picture to
  true." At the renderer, asking for `display` without the picture fails in the plan ("The output 'display' is made
  by no pass that runs in this frame.").

## Stage 2a: readable data

### Tests
- `output_id_colors` (no GPU): the two promises above.
- `output_depth_png` (no GPU): white and black are the reported depths, and the steps between are even.
- `scene_position`: for 200 pixels on a box 1 m away and on one 1 km away, `positionAt` is on the box's face within 1e-5
  of the distance.
- `scene_camera_again`: a framed render, then one with `useCameraOf`, are byte-identical. The same with a scene camera
  of EV100 9, and the scene's lights.
- Node: each field and function from a script, and `legend()` against `objectOf`.

### Outcome (2026-12-17)
Built on branch `renderer-2a`, in three commits: the code with its tests, the guide, and this outcome.
- **What was built:** every row of the table above, as specified.
  - `render/output/readable.h` holds `idColor` and `depthGrey`. They are pure functions in `forgedcc_render`, so their
    tests need no GPU. `output/files.h` writes them as PNGs.
  - `RenderSettings::useCameraOf` returns a `Status`: it fails, and changes nothing, for a result whose render failed.
  - The exact frame is kept in fields that are not bound (`hasExactCamera`, `exactCamera`, `exactEye`, `exactTarget`,
    `exactUp`; in the result, `cameraWorld` and `hasCamera`).
- **The frame is untouched.** The renderer's code didn't change, and the new outputs reuse the existing id, depth and
  normal targets. Because of that, no times were taken.
- **Pictures:** `forgedcc_render_dump` gives all 58 files byte for byte the same as stage 1's, on WARP and on the RTX
  5050. They also match the hashes in `tests/data/render_dump/`.
- **Tests:**
  - `output_id_colors`: the plan's two numbers hold. Ids 1 to 64 are at least 27 apart, ids 1 to 4,096 give 4,096
    colors, and id 1 is `#1253f3`.
  - `output_depth_png`: a 256-step ramp gives the grey levels 255 to 0, one step each, and the background is
    transparent black.
  - `scene_position` and `scene_camera_again`, on both adapters.
  - The Node case "render: readable data, and the same camera again".
- **Differences from the plan:**
  - **`scene_position` renders 256 pixels square, not a size the plan named.** At 64 pixels the 1 m box failed by a
    little: 1.04e-5 of the distance against 1e-5. The cause is D3D12's vertex snapping to 1/256 of a pixel. It moves the
    depth by that fraction of the depth's slope across a pixel, and a small image has a steep slope per pixel. With an image of 256
    pixels, the largest depth error at a distance of 1 m is 3.9e-6 on WARP and 5.1e-6 on the RTX 5050. At 1 km it is 6e-7.
  - **The depth PNG has grey and alpha, and its background is transparent.** Without alpha, the background would look
    the same as the farthest depth. `writePng` now takes 2 channels.
  - **The ends of `legend()` are fixed here.** It lists the objects whose id appears in the id pixels, in the id
    table's order, as `#rrggbb id object`. It is empty when ids weren't made.
  - **`hit` reads the ids, else the depth, else the normals.**
  - **`cameraTarget` clamps to the near clip** when the scene's centre is behind the camera.
- **`useCameraOf` with only eye, target and up** (without the exact frame), on the framed box scene of
  `scene_camera_again`, happened to give the same pixels too. The exact frame stays in, because the plan's reason
  still holds: the matrix can differ in its last bits.
- **Full suite:** `node tools/s3.mjs native-clang-release --jobs 2` passed, 576 of 576, with no retry with coredcc's own
  litestl, which stayed uninitialized. That run was before the rename below, and a third run, after it, was the same.
  - The second run printed the retry line. It was for coredcc's NW.js `testapp_napi`: its cases "A1: a command that
    runs itself fails at the nesting cap" and "reset()" failed. That test isn't forgedcc's code, and it passed on the
    retry and in the run after.
  - The retry had initialized coredcc's `extern/litestl`, so it was deinitialized again before the third run.
- **MSVC** (`native-msvc`, RelWithDebInfo):
  - It found one warning that clang hadn't: in `document.cc`, a `uint16_t h` that hid the parameter `Host &h` (C4457).
    It was renamed.
  - After that, `forgedcc.node` and the output, scene and render tests, the dump and the times build with no
    `warning C` from forgedcc's files. The only warnings are litestl's C4068, on `#pragma STDC` in
    `predicates/expansion.h`.
  - The new tests pass in that build too.
- **Docs:** the new guide `docs/rendering.md`, listed in `docs/index.md` under "Guides", and the `host/render_api.h`
  line of `CLAUDE.md`'s "Layout".

## Stage 2b: views

### Tests
- `world_lookat` (no GPU): straight down, straight up, and along `up` for the three axes give finite, rigid frames. A
  direction 1° from `up` gives the same matrix as today, bit for bit.
- `scene_views`: an L-shaped solid, its sides along the axes, from each of the 7 views, against ids ray-cast in C++. In
  the six straight views its outline fills the picture within 2 pixels of the 5% margin.
- `scene_hide`: the picture equals one of a document without the object; the next frame with it shown uploads no mesh.
- `scene_back_faces`: a box with one face missing and one with a face turned over show magenta where C++ rays say so, and
  the count agrees. A closed box, a wedge of 1° and a solid with T-junctions give the same bytes as with "hidden".
- `scene_sheet`: each tile equals its view drawn alone; drawn twice, the sheet encodes no bundle; `useCameraOf` refuses it.

### Outcome (2026-12-17)
Built on branch `renderer-2b`. Experiment B1 came first; then the code, its tests and the docs, in several commits.
- **B1** (`tests/render/experiment_b1.cc`, `forgedcc_experiment_b1 warp|hardware [bias,slope ...]`, run by hand):
  - Shapes: a box, wedges of 1° and 0.2°, three boxes with T-junctions (the top cut 7×7, the sides cut in 9 strips,
    and both), a plate 1/1000 as thick as it is wide, a sphere, and two controls: a box with its top missing and one
    with a face turned over. Each is drawn from 16 directions, in perspective and orthographic, at 256² and 97×61, at
    scales 1 and 1000: 128 views a shape. Biases tried: constant 0 to −16, slope 0 to −4.
  - Box, 1° wedge and sphere: no pixel marked at any bias, on either adapter.
  - 0.2° wedge and thin plate: on WARP, 6 and 4 pixels at no bias, none from a constant of −4 or with a slope of −1.
    None on the RTX 5050 at any bias.
  - **T-junctions: marked at every bias, the same on both adapters.** 2 pixels in 2 views (top cut), 34 in 28 (sides),
    30 to 32 in 24 to 26 (both). They are cracks: the ids show the background there (all but 2 of them, at no bias),
    so the front faces leave a hole one pixel wide and the far side's back face shows through. A depth bias can't
    close a hole in the front faces.
  - None of those pixels lies in a 2×2 square of marks. Of the controls' 386,300 marked pixels, 386,064 (99.94%) do.
  - **Claim 25 therefore broke for T-junctions.** I built the plan's fallback, which draws a mark only where it is part
    of a whole 2×2 square (`inMarkedSquare` in `post.slang`; `output::backFaceDrawn` in C++, the same rule). The pass
    keeps a bias of −4 with a slope of −1 (`RendererTuning`), which clears the thin wedge and plate on WARP.
- **What was built:** every row of the table, with these choices.
  - `back_faces` is `passes/back_faces.cc`. It draws the lists' bundles (pass kind `BackFaces`) with the prepass's
    depth as a read-only attachment. `PassUse` gained `attachment`: a bundles pass may use a pooled target that way,
    since bundles don't hold it. `checkPasses` still refuses a bundles pass that reads a pooled target as a binding.
  - The tone map uses a second pipeline and bind group, with the mask, only when back faces are marked. The default
    frame runs the same tone map as before.
  - Hiding is `RenderObject::visible`, read by the cache's lists, the id table, the bounds and the shadow fit.
    `applyVisibility` and `placeCamera` (`host/render/views.cc`) match names against the id table's pointer texts.
  - `renderSheet` (`host/render/sheet.cc`) renders each view through `renderFrame`, the render without its files, and
    copies the readbacks into one. Up to 3 views make a row; more make a grid of ⌈√n⌉ columns. The sheet's counts and
    times are the tiles' sums. `document.cc` was split into `renderFrame` and `finishRender` (files and pixels) for it.
  - `view` is also refused with `cameraFrom` "scene"; with "auto" it takes the settings' camera.
- **Pictures:** `forgedcc_render_dump` gives all 58 files byte for byte the same as stage 2a's, on WARP and on the RTX
  5050.
- **Frame times** (`forgedcc_render_times 100 warp 512 --cores 3 --repeat 15`): 2a's program, 2b's, and 2b's with
  `--back-faces` (added for this), in turns, 6 rounds, on a quiet machine (CPU load 1% to 21%, 13 GB free).
  - The unchanged frame's render medians: 18.85 ms before, 18.97 ms after (+0.6%), and 21.69 ms with back faces marked
    (+14%, 2.7 ms). Round to round they stayed within 0.7 ms.
  - The default frame doesn't run the new pass: it only plans it away. The marked frame's cold render encodes 4
    bundles instead of 3.
  - Earlier runs on a busy machine (CPU 65% to 100%) gave −0.2% over 4 rounds, with a spread of ±10%. They are
    superseded by these.
- **Tests:**
  - `render_world_lookat`.
  - `scene_views`, `scene_hide`, `scene_sheet` (`tests/render/test_views.cc`, on both adapters). In the six straight
    views the L's outline is within 1 pixel of the margin on its larger side and centred to the pixel.
  - `render_back_faces` (`tests/render/test_back_faces.cc`, on both adapters): 12 views of each control; 0 of 117,416
    pixels away from edges differ from the rays, and magenta is where the 2×2 rule says and nowhere else. The closed
    box, the 1° wedge and the T-junction box draw the same bytes as with back faces hidden in all 12 views.
  - `pipeline_combinations` covers `backFaces` and the `back_mask` output: 480 plans, 544 refused. `pipeline_lives`
    includes the mask.
  - The Node case "render: a named view, hiding, back faces and a sheet".
- **Differences from the plan:**
  - **`scene_back_faces` is `render_back_faces`, on the renderer.** A document can only make closed boxes, so the
    open and turned meshes are made in the test (`tests/render/solids.h`, shared with B1).
  - **`backFacePixels` counts the pixels drawn magenta,** not the mask's ones: with the 2×2 rule, the mask holds
    cracks that aren't drawn.
  - **The L of `scene_views` is two boxes,** objects of their own, since the document makes boxes. From the left the
    small one is hidden behind the big one.
  - "The lists it was in are encoded again; no other bundle" holds by construction (a list whose items don't change
    keeps its signature), but no test has two programs to show it.
- **Full suite:** `node tools/s3.mjs native-clang-release --jobs 2` passed, 585 of 585, with no retry line, and
  coredcc's own litestl stayed uninitialized.
  - A first run gave 579 of 585: UberTopo's `test_daylit_road` and its five long UV tests failed to allocate memory,
    while other programs held most of the machine's memory. It was run again once they had finished.
- **MSVC** (`native-msvc`, RelWithDebInfo): `forgedcc.node`, the output, scene, view, render, world and pipeline tests,
  the dump, the times and B1 build with no `warning C` from forgedcc's files. The only warnings are litestl's C4068.
  The new tests pass in that build too.
- **Docs:** `docs/rendering.md` ("Views", "Hiding", "Sheets", "Back faces", and the new fields), `CLAUDE.md`'s
  "Layout", the C5 row of `docs/tasklist.md`, and B1 and claim 25 above.
