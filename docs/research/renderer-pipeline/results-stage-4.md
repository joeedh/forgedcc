# Renderer pipeline: results of stages 4a and 4b

Copied from the renderer pipeline's implementation plan when it was removed. "The plan" below means that file; its
text is in git history at `docs/plans/2026-12-17-renderer-pipeline-implementation.md` (last in commit 31b82c8's tree).
The renderer as it is now is described in [docs/renderer/](../../renderer/README.md).

## Stage 4a: groups of casters

### Tests
- `cast_groups` (no GPU; the grouping is a plain function): 1,000 random boxes and a floor; every caster in exactly one
  group, none over 16, the floor alone; the same input gives the same groups.
  - After each of 500 random moves, additions and removals: every caster is in exactly one group, none is over 16, and
    each group's bounds hold its members. After an addition or a removal, the limits on the number of groups and on their
    surface hold too. After a move they needn't, since moves never regroup.
  - A floor added last to 100 boxes is alone. One object replaced by another in the same slot joins by its own place.
- `rules_cast`: every row of the table above, with a shadowed sun, 40 objects and two programs. A count that is too low
  fails as well. The table comes from reading `cache.cc`, so this test decides.
- In `rules_cast`, each frame is also compared with one from a new cache, whose groups differ. They must be byte-identical.
- `forgedcc_render_dump` covers the sun. `test_renderer.cc`'s `shadow` case stays as it is.
- **Time:** the default frame within 3%, with 100 and with 1,000 boxes.

### Outcome (2026-12-18)
Built on branch `renderer-4a`, on master 2977ca9. B5 and B6 are the rows of "Before building" that block 4a; both
came out yes, so neither fallback was needed. Claim 3 of "Pressure test" (the table of events) is settled by
`rules_cast`, as that section's "What still needs an experiment" said it would be. B6 settles claim 1 and B5 claim 4.
- **The gate:**
  - **B5:** Dawn accepts the cache's object bind group, made with the main layout's group 2, as `castLayout_`'s group
    1. No error scope reports anything, on WARP or the RTX 5050. The cache makes one object group.
  - **B6:** the sun's map drawn by `cast.slang` is byte for byte the map `meshVertex` drew. The dump has a new output
    for this, the sun's map (`FrameOutputs::sunMap`), written for the four shadowed worlds. All 62 files are the same
    on both adapters, first with the lists through `cast.slang` and then with the groups.
- **What was built:**
  - `render/lights/cast_groups.h` and `.cc`: the grouping rules, as plain functions without a GPU.
  - `RenderCache::castGroups()`, with `CastItem`, `CastGroup` and `CastKind` as the plan has them. `PassKind::Shadow`
    is gone.
  - `cast.slang`, `castLayout_` (group 0 the map's 64-byte matrix, group 1 the objects), and the sun's pipeline
    `sunCastPipeline_`, with today's depth bias.
  - `pipeline::UniformRecords` in `pipeline/records.h`. The sun's map is its first user, with one record that is
    copied before the pass.
  - The shadow view (`sunView_`), its bind group and the old shadow pipeline are gone. A new environment, AO texture,
    grown material values or `shadowMapSize` no longer touches a shadow bundle.
  - New counts `castGroups`, `castersDrawn` and `shadowMaps`, in `FrameCounts` and in scripts' `RenderResult`.
- **Differences from the plan:**
  - **The view takes 1,024 bytes, 32 more than the plan's 992,** because `GpuView` grew in 3a. A move that changes the sun's fit writes
    176 + 1,024 + 64 = 1,264 bytes, against 176 + 2 × 1,024 before.
  - **"A program that was pending becomes ready" doesn't happen in a frame.** `render()` waits up to
    `pipelineWaitSeconds` for every pipeline before it draws, so no frame draws a program pending. `rules_cast` checks
    the row if it does happen, and otherwise prints that it didn't.
  - **"An object left out of shadows"** has no flag yet; stage 4b adds it, and the row with it.
  - **Groups are updated in place when no caster came or went:** the bounds, items and signatures change where they
    are, without the map from old signatures. This update follows the plan's rules. The plan didn't say how to apply them cheaply.
    At 1,000 boxes on the RTX 5050 this took the cache's cost for groups from 113 to 52 µs a frame.
  - **When a cache draws its first frame, it groups all the casters in one step** instead of joining them one by one.
  - **A group made afresh can be wider than the limit for joining,** which applies to joins only. In `rules_cast`, a
    sphere that came back after its mesh was empty started a group of its own for this reason. That still encodes one
    bundle, as the table says for an object added.
  - **The readback ring has 10 slots,** one for each output a frame can read back, the sun's map included. With 9 it
    would refuse the tenth copy.
  - `forgedcc_render_dump groups <png>` draws 1,000 boxes and a floor colored by group, for people to look at.
- **Tests:**
  - `render_cast_groups` (no GPU):
    - 1,000 random boxes and a floor make 64 groups: 62 of 16, one of 8, and the floor alone. The same groups come out
      of the casters in reverse order.
    - 500 random edits (188 moves, 150 additions, 162 removals) keep every caster in one group, of at most 16, inside
      the group's bounds. After each addition or removal the limits against a fresh grouping hold. No fresh grouping
      took over: there were 66 groups at the end, against 63 afresh.
    - A takeover: with three of every four boxes removed, 63 groups give way to 16. With one of every four removed,
      the groups stay.
    - A floor added last to 100 boxes is alone, and a box added after it doesn't join it. A box replaced by another in
      its place in the world joins the other cluster's group, where the newcomer is.
  - `render_rules_cast`, on WARP and the RTX 5050, with the same counts on both. It covers every row of the table that
    4a can produce, from a floor and 39 boxes under a shadowed sun with two programs. The groups' bundles are counted
    apart from the lists', and a count too low fails.
    - The first frame of each row encodes 4 list bundles and 4 group bundles.
    - Rows with 0 and 0: nothing changed (0 bytes), a move a little or far, the camera turned or moved, a mesh edited
      in place, objects reordered across lists, samples switched back to 4.
    - Rows with lists and 0 groups:
      - The lists only: objects reordered within a list (2).
      - All 4 lists: the material values grew, the environment made again, `shadowMapSize` changed, an object given
        another program.
      - Samples switched to 1: the main pass's 2.
      - A program used again after its release: 4, the list it left and its own new one; 2 when it left.
    - Rows with groups:
      - Another number of indices, new buffers, a mesh empty and back, another mesh, an object added, removed, hidden
        or shown: 2 lists and 1 group each.
      - The object buffer grew: 4 lists and all 6 groups.
      - The floor removed: 2 lists and 0 groups, since its group went with it.
      - One object removed and another added in its slot: 0 lists and 2 groups.
    - Every frame matches, byte for byte, the frame from a new cache, which makes all its groups again. That covers the display,
      the tone-mapped picture, the ids and the sun's map.
  - `forgedcc_smoke`: the box is one group in one map.
- **Picture for the owner:** `c:/dev/artifacts/stage4a-groups_forgedcc_forgedcc-1_2026-12-18.png`: 1,000 boxes on the
  RTX 5050, colored by group, under the sun's shadows.
- **Frame times** (`forgedcc_render_times`, 512², `--cores 3`, 15 repeats, 4 rounds in rotating order; the median of
  the rounds' medians of the unchanged frame's render time):
  | | WARP, 100 boxes | WARP, 1,000 | RTX 5050, 100 | RTX 5050, 1,000 |
  |---|---|---|---|---|
  | Before (master 2977ca9) | 19.02 ms | 47.16 ms | 2.48 ms | 4.99 ms |
  | After | 19.27 ms (+1.3%) | 46.59 ms (−1.2%) | 2.43 ms (−2.0%) | 5.13 ms (+2.8%) |

  - The load was 5–52% on WARP and 5–43% on the RTX 5050, with 10.2–10.7 GB of commit free. The higher loads came in
    single rounds; WARP's 100-box "after" has one round at 21.33 ms, against 18.87–19.40 for the other three.
  - A first run, before groups were updated in place, had 1,000 boxes on the RTX 5050 at +5.2% (5.04 against
    4.79 ms), at a load of 2–21%. Timing the parts showed the cause: 113 µs a frame for the groups in the cache, and
    about 25 µs more for the shadow pass, which runs 63 bundles where it ran one.
  - The cold frame encodes 9 bundles for 100 boxes (2 lists, 7 groups) where it encoded 3, and 65 for 1,000. The
    unchanged frame encodes none and writes 0 bytes. A moved box writes 176 bytes, and the cold frame writes 960
    fewer, without the shadow view.
- **The suite** (`node tools/s3.mjs native-clang-release --jobs 2`): 640 of 640 passed at the first run, with no
  retry. coredcc's own `extern/litestl` stayed uninitialized, and coredcc's submodule was clean afterwards.
- **MSVC** (`native-msvc`, RelWithDebInfo): `forgedcc.node`, `forgedcc_render_tests`, `forgedcc_cast_groups_tests` and
  `forgedcc_render_dump` build with no warning from forgedcc's own files. There, `cast_groups` passes, as do
  `rules_cast`, `shadow`, `rules_unchanged` and `rules_membership` on both adapters. The dump on WARP matches all 62
  files.
- **Pictures:** `forgedcc_render_dump`'s 62 files are byte for byte the same on WARP and the RTX 5050, against the
  files written with only the new sun's map output on master's code (commit df7e2be).
- **Docs:**
  - `CLAUDE.md`'s "Layout".
  - `cache.h`'s top comment.
  - `docs/rendering.md`'s counts.
  - The C5 row of `docs/tasklist.md`.
  - B5 and B6 in "Before building".

## Stage 4b: point light shadows

### Tests
| Case | Checks |
|---|---|
| `cube_fit` (no GPU) | every caster's corner falls in the +Z face when fitted; k and near for a light far away, near and inside |
| `cube_faces` | a light amid boxes: points deep in light and in shadow against rays in C++, at least 30 on each of the 6 faces and some on the seams, none wrong |
| `cube_small` | the 20 mm part lit from 50 mm, 0.3 m and 2 m, in metres and in millimetres, none wrong, and the 0.3 mm rib's shadow is there |
| `cube_far` | the same part with the light 100 m away, where k is at its limit: none wrong. Texels are then 0.39 mm, so the rib's shadow isn't expected |
| `cube_graze` | light from 1° to 10° above a floor and along a box's side: deep points against rays, with 512² and 2048² faces |
| `cube_above` | a light straight above and straight below a part |
| `cube_room` | the 6 m room, with the light in the middle and 2 cm under the ceiling |
| `rules_lights` | the events of 4a's table with two casting lights; a moved light encodes nothing |
| `scene_shadows_off` | `castShadows` off, and an object left out, against rays |
| `renderkit_object_shadows` | the attachment saved, loaded, copied and undone in a bare Runtime |

- **Time:** one light adds at most 14 ms at 512² on WARP. 16 lights take at most 250 ms a frame at 512². Experiment 3
  gives about 11 ms (4 for the map, 7 or a little more for the taps) and 200 ms, under load.

### Outcome (2026-12-18)
Built on branch `renderer-4b`, on master 11be6c5.
- **Pressure test:** this stage has no record of its own; the plan's "Pressure test" section (the last) covers every
  stage, this one included. B7 settles claims 8 and 9 there.
- **The gate, B7** (the row of "Before building" that blocks 4b), on WARP and the RTX 5050:
  - **The test showed that surfaces lit at a grazing angle shadow themselves** when the rasterizer adds no bias. The normal offset and the half
    texel of depth are enough for faces, seams and light from above 9°. Below that, on the floor and the box's side
    of `cube_graze` and the ceiling of `cube_room` with the light 2 cm under it, up to a fifth of the deep lit points
    came out at 0.84 to 0.89. Both adapters agree to within a few points.
  - **So the plan's fallback is built:** the cubes' pipeline has a slope bias of −1.5 (`RendererTuning::cubeSlopeBias`)
    and no constant bias. With −0.75, −1.5 and −3, no deep point is wrong, lit or shadowed, down to 0.36° above the
    surface; the 0.3 mm rib's shadow keeps the same pixels as without a bias. −1.5 is the middle of that range.
  - **Two corrections to the test came first.** A grid point of the "deep" test that lies inside another solid sees
    no hit, so the grid is 13 × 13 and every point must see the pixel's point. And pixels a few centimetres from the
    light read back through Reinhard can't tell 1 from 0.8 in half floats, so they count as too bright to judge.
    `docs/debugging.md` has the entry.
- **What was built:**
  - `render/lights/cube_shadow`: the fit (`fitCube`), M, near and each face's matrix, as the plan has them; no GPU.
  - The pass `local_shadows` (`passes/local_shadows.cc`): one `depth32float` cube array, 6 layers a casting light,
    bound as `localShadows` (8), with a 1×1 stand-in. Each face copies its 64-byte record and executes the groups'
    bundles in its view; the bundles are 4a's, one more kind (`CastKind::Cube`) with a pipeline of its own.
  - `lighting.slang`'s `pointVisibility`: the plan's lookup, 9 taps. It is in the full program version only, which a
    frame now uses when AO is on or a point light casts.
  - `GpuLight` of 128 bytes and `GpuView` of 2,560, laid out as the plan has them.
  - The kit `render`: the attachment `render.ObjectShadows` and the command `render.object.setCastShadows`, in
    `kits/renderkit/src/object_shadows.cc`; the extractor reads it and the light's `castShadows`. The sun's map and
    the cast groups leave such an object out.
  - `pointShadowSize` (512; 128 to 2048), `result.shadowedLights`, and the warning for coarse maps.
- **Differences from the plan:**
  - **The slope bias,** above.
  - **`shadowOrigin.w` holds 2 / N,** the taps' spacing over m', which the plan's struct leaves out.
  - **At 2048 the warning says only "Move the light closer."**, since it can't be raised further.
  - **A light that casts but finds no casters** (every object left out) keeps the frame on the full version; its
    visibility is 1.
  - **Another `pointShadowSize` makes the array with exactly the cubes this frame needs;** the same size only grows.
  - **`shadowMaps` counts a cube as one map,** and `castersDrawn` counts each face's draws.
  - **The rules:** a moved light writes the view and its 6 face records, 2,560 + 384 bytes, and encodes nothing. A
    turned camera writes no face record: the view, and the sun's record when its fit changes.
  - **Memory, not in the plan:** an array of 16 cubes takes 100 MB at 512 and 1.6 GB at 2048. On WARP that is the
    process's own memory.
- **The pressure test's notes for 4b, checked:**
  - **A light straight above or below:** the helper is the world's x once Z is within 26° of vertical
    (|Z.z| ≥ 0.9). `cube_fit` and `cube_above` cover it.
  - **`GpuLight.right` holds the spot's direction,** for 6b. A point light stores −1 and −2 as its cones' cosines.
  - **The bias across scales:** every cube case gives the same counts in metres and in millimetres. The bias is a
    slope in depth, and depth is near / m, which has no unit.
  - **A light among the casters** gets the world's axes and k = 1. `cube_faces`, `cube_graze` and `cube_room` all
    have the light inside the casters' bounds, with no wrong point.
- **All of these tests pass on WARP and the RTX 5050:**
  - `render_cube_fit` (no GPU): the corners inside the +Z face, the axes, k and near on both sides of the switch, a
    light straight above, and the faces' matrices against WebGPU's cube lookup.
  - `render_cube_faces`, `_small`, `_far`, `_graze`, `_above` and `_room`, as the plan's table, against rays in C++.
    `cube_far` stands the part on a plate of 60 mm, since texels of 0.39 mm leave no deep point on 20 mm, and
    `cube_graze` adds a low wall, so that deep shadow points exist at 14° to 3°. The lowest angle judged is 0.36°.
  - `render_rules_lights`: 4a's rows with two casting lights, plus a light moved, `pointShadowSize` changed, and an
    object left out of shadows and let cast again.
  - `scene_shadows_off`: through `forgedcc::render`, a point light's and the sun's shadow there, gone with
    `castShadows` off, gone with the box left out (which is still drawn), and back after undo.
  - `renderkit_object_shadows`: the attachment in a bare Runtime, made only to leave an object out, saved, loaded,
    copied, undone and redone.
  - `forgedcc_smoke` checks `shadowedLights` is 0 for the box under the settings' lights.
- **Pictures:** `forgedcc_render_dump`'s 62 files against 4a's. On WARP all 62 are the same. On the RTX 5050, 61 are,
  the four sun's maps among them; `scene_display.png` differs in 2 pixels by one level. That scene's point light
  "Bulb" casts now; at EV100 15 its light is a thousandth of the sun's.
- **Pictures for the owner,** in `c:/dev/artifacts`, on the RTX 5050:
  - `stage4b-small-part_forgedcc_forgedcc-1_2026-12-18.png`: the 20 mm part in millimetres, lit from 0.3 m, with the
    0.3 mm rib's shadow.
  - `stage4b-room_forgedcc_forgedcc-1_2026-12-18.png`: the 6 m room with the light in the middle.
  - `stage4b-six-lights_forgedcc_forgedcc-1_2026-12-18.png`: 300 boxes under 6 colored point lights
    (`forgedcc_render_dump lights`).
- **Frame times** (`forgedcc_render_times --lights N`, 512², 4 samples, `--cores 3`, 15 repeats, 3 rounds in rotating
  order; the median of the rounds' medians of the unchanged frame's render time). Before is master 11be6c5, whose
  point lights cast nothing; "0 lights" is the settings' sun.

  | | 100 boxes, 0 lights | 100, 1 light | 100, 16 | 1,000, 1 | 1,000, 16 |
  |---|---|---|---|---|---|
  | WARP, before | 45.98 ms | 37.97 | 57.54 | 83.98 | 123.45 |
  | WARP, after | 45.88 | 59.07 | 542.15 | 130.35 | 846.50 |
  | RTX 5050, before | 5.18 | 4.43 | 4.73 | 8.62 | 8.72 |
  | RTX 5050, after | 5.34 | 5.51 | 11.04 | 10.82 | 25.32 |

  - The load was 2–28% on the RTX 5050. On WARP it was under 25% for all but 5 of the 30 runs; 2 rounds of 3 agree to
    within 2% in every column.
  - **WARP exceeds the plan's limits.** One light adds 21 ms (the limit is 14), and 16 lights take 542 ms (the limit
    is 250). Timed apart, with the casters or the taps switched off, 16 lights at 100 boxes spend:
    - about 250 ms drawing the casters: 4,344 draws into 96 faces, 57 µs a draw. Experiment 3 drew 4,432 in 62 to
      65 ms. Neither the faces' size (128 or 512) nor the copies of the face records change it.
    - about 225 ms in the taps, against 141 to 152 ms in experiment 3 with one sample a pixel.
    - about 30 ms for 96 faces with nothing drawn.
  - The RTX 5050 stays far under the limits.
  - **On 2026-12-19 the owner accepted WARP's current cost.** A later change could reduce the draws for each cube face.
- **The suite** (`node tools/s3.mjs native-clang-release --jobs 2`, one run, no retry): 657 of 658. The one failure is
  UberTopo's `test_uv_expect_tutte_sd_long`, which stopped on "allocation error of size 1003514376 (Vector data)"
  while other sessions held much of the machine's memory; 4b changes nothing it runs. It was not run again, by the
  rule for runs stopped by memory. coredcc's own `extern/litestl` stayed uninitialized, and coredcc's submodule was
  clean afterwards.
  - **Run again after the merge, with the owner's leave (2026-12-19):** 658 of 658. One rerun before it failed 11 tests,
    every one for lack of memory (commit charge down to 1–5 MB while other sessions ran). testapp_napi failed once on
    coredcc's known "A1: … nesting cap" flake and passed on the retry with coredcc's litestl, which was deinitialized
    afterwards.
- **MSVC** (`native-msvc`, RelWithDebInfo): `forgedcc.node`, `forgedcc_render_tests`, `forgedcc_cube_fit_tests`,
  `forgedcc_scene_tests`, `forgedcc_renderkit_tests`, `forgedcc_render_dump` and `forgedcc_render_times` build with
  no warning from forgedcc's own files, after two fixes in the new tests (C4458, C4244). There, `cube_fit` and
  `object_shadows` pass, as do `rules_lights`, `rules_cast`, `cube_small`, `cube_faces`, `cube_above` and
  `shadows_off` on both adapters. The dump on WARP matches clang's 62 files.
- **Docs:** `CLAUDE.md`'s "Layout", `docs/rendering.md`'s "Shadows" and counts, the C5 row of `docs/tasklist.md`, B7 in
  "Before building" and claims 8 and 9, and `docs/debugging.md`'s entry on the deep test.
