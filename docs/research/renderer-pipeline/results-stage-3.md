# Renderer pipeline: results of stages 3a to 3c

Copied from the renderer pipeline's implementation plan when it was removed. "The plan" below means that file; its
text is in git history at `docs/plans/2026-12-17-renderer-pipeline-implementation.md` (last in commit 31b82c8's tree).
The renderer as it is now is described in [docs/renderer/](../../renderer/README.md).

## Stage 3a: one lighting struct, program versions, AO

### Tests
| Case | Checks |
|---|---|
| `ao_plane` | 1 on an open plane, within 0.02 |
| `ao_corner` | a right-angled corner against cosine-weighted rays in C++, within 0.08, more than 3 texels from the edge |
| `ao_direct` | light from the sun and a point light, and emission, are byte-identical with AO on and no environment |
| `ao_rod` | a 3-pixel rod: the largest error is recorded, since this is the design's known limit |
| `forgedcc_render_dump` | byte-identical with AO off, for the fixed material and for networks |
| `network_versions` | a network drawn with each version that exists gives the same bytes with everything off |

- The tolerances for AO are proposals. The first measured errors may move them, and the PR says so if they do.
- On WARP, AO had 8 ms to spend at 512² and 28 ms at 1024². The prototype took 6.6 and 23 ms.

### Outcome (2026-12-18)
Built on branch `renderer-3a`. B2 came first (experiment 5's result above); then the code, its tests and the docs.
- **B2 chose the second row:** one module a material, with `[vk::constant_id(0)] const int kProgramVersion`, which
  Slang writes as `@id(0) override` in WGSL. A pipeline for the full version sets constant "0" to 1 when it is made.
  B2's first compile ran out of memory because the machine's free commit was nearly gone (7.3 of 56.9 GB free, most
  of it held by other sessions' processes), not because of one large file. B2 was then built alone at `-j 2`, with
  more than 8 GB free, and finished.
- **What was built:** every part of the stage, with these differences from its text.
  - **`litAt` takes `FragmentIn`, not `VertexOut`.** Passing `VertexOut` to any function other than the entry point
    makes Slang write invalid WGSL ("'@interpolate' can only be used with '@location'", the C4 N4 problem in
    `docs/debugging.md`). `FragmentIn` has the same fields and no semantics; the tail copies one from the other. The
    line is `Lit litAt(FragmentIn i, int version)`, as the second row says.
  - A program whose WGSL has no `@id(0) override kProgramVersion_0` is *unversioned*: every key maps to its plain
    pipeline, and no second version is compiled. The override is matched by name (review of PR #17), not by `@id(0)`
    alone. In practice Slang writes it even when `litAt` ignores the version, since the tail passes it.
  - **Id 0 is the version's.** A program's own specialization constant at id 0 fails to compile ("'@id' values must be
    unique") and its objects get the fixed material, with the problem in the frame. Constants at other ids keep their
    values with either version.
  - `reachingAt`, `litBy`, `noLight`, `addLit` and `oneTarget` are in `mesh_interface.slang`. The network compiler
    writes `return litBy(s, r, version);` for one lobe of weight 1 and sums with `addLit` otherwise.
  - The main pipelines are `KeyedPipeline`s found by `ProgramKey` (`pipelineFor`, `pipeline/pipelines.cc`); the fixed
    material's are keys of program 0.
  - **GTAO differs from the prototype in five places,** each found by `ao_plane` (see `docs/debugging.md`, "AO is
    darker than it should be on an open plane"): slices spaced evenly around the view direction and projected to the
    screen; each sample moved back into its slice along the tangent plane; the clamp after the blur, not before; the
    blur's window shifted inside the texture at its border; and the blur's depth test following the centre's slope
    (`gentlerStep`, 25% of the depth) with the 2% tolerance on top.
  - The renderer can read the half-size AO back (`OutputSet::ao`, `FrameOutputs::ao`, readback slot 7), for the tests.
  - `targetUsages` gives pooled targets of one format and sample count the union of their usages. Without it,
    `ao_raw` and `ao` (bound) never shared a texture with `normal` (copied), and `pipeline_lives` found no shared pair.
  - The warning compares the environment's mean irradiance (its constant harmonic) with the sun's, or with the
    brightest point light's at the centre of the drawn bounds. The default settings' environment (0.05 against a sun of
    3) gets it.
  - `forgedcc_render_times` gained `--ao`.
- **Pictures:** with AO off, `forgedcc_render_dump` gives all 58 files byte for byte the same as master's (57fae19), on
  WARP and on the RTX 5050, for the fixed material and for networks. For the owner:
  `c:/dev/artifacts/stage3a-ao-off_forgedcc_forgedcc-1_2026-12-18.png` and `stage3a-ao-on_…`, `ao_corner`'s scene
  (a box and a sphere on a floor, the environment only) on the RTX 5050.
- **Tests:** I ran each of the following tests on WARP and on the RTX 5050. Both adapters gave the same numbers.
  - `ao_plane`: the automatic radius is 5% of the diagonal; the largest error is 0.0000 orthographic and 0.0003 in
    perspective. **Tolerance moved:** texels within 8 of the picture's edge are recorded, not checked; they reach
    0.0234, since many of their samples fall off the screen.
  - `ao_corner`: 2,354 texels, the largest error 0.0798 and the mean 0.0055, against 0.08. Only texels whose radius is
    on the screen are compared (within 1.2 of the corner along the floor). The worst lie at the far end of that.
  - `ao_direct`: the sun, a point light and emission are byte for byte the same with AO on and no environment; the
    warning is given with AO on and nothing is said with it off.
  - `ao_rod`: a rod 3 pixels wide, the largest error 0.0179, the mean 0.0001. **Checked since the review of PR #17**:
    within 0.022, since no occlusion at all would be 0.0255 off; and the occlusion drawn, summed over the texels, is
    1.05 (WARP) and 1.01 (RTX 5050) times the rays', checked from 0.5 to 1.5.
  - `ao_settings` (since the review): `ao.radius` and `ao.strength` are checked with AO off too, as a script's mistake
    either way. AO off with a strength of 2, a radius of NaN or of −1 is refused; AO off with a radius of 3 and a
    strength of 0.5 draws the default settings' bytes.
  - `programs_own_constant` (since the review): a program's own constant at id 0 fails and says why; at id 1, drawn
    with AO on (the full version, strength 0), it keeps its value and the picture is the fixed material's.
  - `network_versions`: a mixed network and a fixed metal box with AO strength 0, switched off, on, off, on: versions
    compiled 1, 1, 0, 0, and the four pictures byte for byte the same.
  - `forgedcc_smoke` sets `ao.on` and `ao.strength` from a script, reads `aoRadius`, and checks the refusal of a
    strength of 2.
- **Frame times** (`forgedcc_render_times 100 warp <size> --cores 3 --repeat 15`): master's program, 3a's, and 3a's
  with `--ao`, in turns, on a quiet machine (CPU load 3% to 18%, 9.3 to 10.1 GB free, on mains power).
  - **512², 6 rounds:** the unchanged frame's render medians were 45.29 ms before and 45.09 ms after (−0.5%). With AO
    on: 54.93 ms, **+9.6 ms (+21%)**. Round to round they stayed within 1.9 ms.
  - **1024², 4 rounds:** 133.27 ms before, 134.19 ms after (+0.7%). With AO on: 167.21 ms, **+33.9 ms (+25%)**.
  - AO needs about 20% more time than its budget gives it (8 ms at 512², 28 ms at 1024²). But the whole frame is 2.4
    times as slow as stage 2b measured on the same program (45.3 against 18.85 ms), so the machine was in the slow
    state B2 also saw, and the budget came from the prototype's 6.6 and 23 ms, measured in the fast one. In
    proportion, AO adds 21–25% to the frame; it was not measured in the fast state.
  - The default frame plans the two AO passes away and runs today's main pass with the plain version.
  - **On 2026-12-18 the owner accepted the current cost of AO.** The condition was that AO be timed on the hardware adapter
    before stage 3b. The timing was done and is reported below.
  - **On the RTX 5050** (`forgedcc_render_times 100 hardware <size> --cores 3 --repeat 40`), 6 rounds at each size,
    the same three programs in turns. The unchanged frame's render medians:

    | Size | Master | 3a, AO off | 3a, AO on | AO's share of the frame |
    |---|---|---|---|---|
    | 512² | 2.53 ms | 2.48 ms (−2.2%) | 2.66 ms (+0.13 ms, +4.9%) | about 5% |
    | 1024² | 7.57 ms | 7.51 ms (−0.8%) | 7.72 ms (+0.15 ms, +2.0%) | about 2% |

    - The load: CPU 5% to 43% at 1024², 9.0 to 12.3 GB free. At 512², rounds 4 and 5 ran while another program took
      the CPU to 85–94% and the free memory to 5.9 GB. Their frames were up to twice as slow. The three quiet rounds
      alone (1, 3 and 6, CPU 8–34%) give 2.46, 2.41 and 2.49 ms: AO adds about 0.1 ms.
    - So on the GPU, AO costs a few percent of a frame, far under the prototype's WARP figures. The CPU's share of a
      hardware frame (submitting, reading back) hides most of it. Only WARP's cost exceeds the budget, and the owner
      accepted that. Nothing here needs speeding up before 3b.
- **The suite** (`node tools/s3.mjs native-clang-release --jobs 2`): 595 of 595 passed at the first run, with no retry;
  coredcc's own `extern/litestl` stayed uninitialized, and coredcc's submodule was clean afterwards.
- **MSVC** (`native-msvc`, RelWithDebInfo): `forgedcc.node`, the render, network, pipeline, scene, view, GPU and host
  tests, the dump and the times build with no `warning C` from forgedcc's files. The only warnings are litestl's C4068
  (`math/predicates/expansion.h`). `render_ao_*`, `network_versions` and `pipeline_*` pass in that build too.
- **After the review's changes:** the render tests (`ctest -L render`, 152) pass on both adapters; the suite gave 599 of
  599 at the first run, with no retry and coredcc's own `extern/litestl` uninitialized; MSVC builds `forgedcc.node`
  and the render tests with only litestl's C4068, and `render_ao_*` and `render_programs_own_constant` pass there.
- **Docs:** `docs/rendering.md` ("Ambient occlusion", `ao.*`, `aoRadius`), `CLAUDE.md`'s "Layout", the C5 row of
  `docs/tasklist.md`, `docs/index.md`, two entries in `docs/debugging.md`, and the comments of `network/compile.h` and
  `world.h`.

## Stage 3b: faces, lines, and the two presets

### Tests
- `lines_outline`: on a stepped part, lines lie where rays in C++ find a change of face, object or depth, within 1 pixel,
  and nowhere else. A 0.1 mm step on a 200 mm part is found.
- `lines_smooth`: a cylinder of 64 facets has lines only at its rims and its silhouette.
- `lines_cavity`: 1 on flat areas, above 1 on a convex edge, below 1 on a concave one.
- `lines_sharpen`: no pixel leaves the range of its neighbours; a flat picture is unchanged.
- `extract_faces` (no GPU): uses a box, an L-shaped solid and a solid with a face removed. The test checks that the three
  vertices of every triangle carry the same face number. It checks that this number is in the role's range and equals the row of the
  face that the triangle lies on.
- `scene_faces`: `faceAt` on each side of a box gives a path that resolves, and the six are different. After an edit that
  removes a face, the others keep their paths.
- `post_plain`: a red whose radiance is (0.8, 0.05, 0.05) comes back within 1 of 255.
- `scene_preset`: `inspect` sets exactly its fields; ids, depth and normals equal those without it.
- **Time:** `inspect` takes at most 50 ms at 512² on WARP, the median of 15 frames after the first, 3 cores, for the
  design's part and for 100 boxes.

### Outcome (2026-12-18)
Built on branch `renderer-3b`, on master 4338eeb (coredcc 994f78e with `GeometryRole::Face`, UberTopo 665da5a). B4
and B3 came first, each before the part it decides; neither went against the plan.
- **B4 held: the result looks up every face when it is made.** 10,000 face paths take 5.3 ms at best and 6.0 ms at the
  median (`render_extract_face_paths`, against 20 ms), so the fallback (keeping the version, and an error after an
  edit) wasn't needed.
- **B3 held: the prepass with faces gives the same bytes.** On WARP and the RTX 5050 its depths, normals, ids and the
  picture are byte for byte those of the plain prepass, for meshes with face numbers and without
  (`render_faces_prepass`). Both prepasses keep their own entry points, and data outputs don't change.
- **What was built:** every part of the stage, with these differences from its text.
  - The geometry source's method is `faceRef(lib, block, number)`, which gives a `coredcc::StableRef` (the block's
    pointer, `.faces["<key>"]`, type `ubertopo.Face`); the host formats it. The plan called it `facePath`. Building the
    text by appending to the block's text gave an invalid path, since the type comes last.
  - `extract_faces` checks a box, an L and an open L made by `addSolid` (new in `host.h`, a solid from loops, for tests)
    and `tests/render/doc_solids.h`: every triangle's three vertices have one number, in range, the row of the face it
    lies on.
  - The face table is merged across a sheet's tiles, so `faceAt` works on sheets too.
  - **Outlines** decide whether two neighbouring pixels lie on one surface by their planes: each must be as far from
    the other's plane as the angle between their normals explains (`together` in `shaders/lines.slang`). Pixels that
    aren't are a jump in depth or a step between parallel faces, and the nearer takes the line; this is what finds the
    0.1 mm step. Pixels that are, on different faces, get a line on the right, lower and lower diagonal side only,
    faded by the smooth angle.
  - **Cavity** sums, along x and y, the change of normal across `2 × width` pixels projected on the direction between
    the two points: positive is convex. Neighbours of another object or not on the pixel's surface are left out.
  - The tone map with lines is a third tone map pipeline (`post, lines`), which binds the factor and the back-face mask
    or a 1×1 stand-in. Without lines the tone map's pipelines are as before.
  - `OutputSet::factor` reads the lines' factor back, for the tests. Both prepasses may write the prepass's targets;
    `planFrame` checks that only one of them makes each, through their uses' conditions.
  - **The inspection lights are an environment of 0.7 and a light of 0.6**, raised from 0.5 and 1.5. With the plan's
    values the open faces were 212 of 255 and the floor by the pocket's far wall 201; with 0.7 and 0.6 they are 216
    and 201, so AO shows a third more, and the faces facing the camera stay under white. 1.0 and 1.0 clipped them to
    255.
    The owner accepted these values (2026-12-18).
  - `studio` sets `sharpen.strength` to 0.3, as "light sharpening".
  - `forgedcc_render_times` gained `--faces`, `--outline`, `--cavity`, `--sharpen`, `--preset`, `--part` (the design's
    part from the prototype's camera) and `--png`.
- **Pictures:** with every new effect off, `forgedcc_render_dump` gives all 58 files byte for byte the same as
  master's (4338eeb) on WARP and on the RTX 5050. For the owner, the design's part at 512 × 384 on the RTX 5050:
  `c:/dev/artifacts/stage3b-inspect_forgedcc_forgedcc-1_2026-12-18.png` (inspect, the final lights),
  `stage3b-inspect-plan-lights_…` (inspect under the plan's 0.5 and 1.5, on WARP) and `stage3b-face-colors_…`.
- **Tests:** I ran each of the following tests on WARP and on the RTX 5050. Both adapters gave the same numbers.
  - `lines_outline`: a stepped part of 200 mm from two sides; 2,152 and 2,620 line pixels, none without a change of
    face, object or depth within 1 pixel by C++ rays; 1,986 and 2,305 changes, none without a line within 1 pixel. The
    0.1 mm step: 159 and 123 changes, all outlined.
  - `lines_smooth`: a cylinder of 64 facets; 1,054 line pixels, none away from its rims and silhouette, and none of the
    5,549 changes of facet outlined.
  - `lines_cavity`: 35,182 flat pixels at 1.0000; 165 of 179 pixel pairs across convex edges above 1.1, and 68 of 68
    across the concave edge under 0.9.
  - `lines_sharpen`: no value leaves the range of its 5 taps; 7,354 (WARP) and 7,845 (RTX 5050) values change on the
    test scene, none on a flat picture.
  - `post_plain`: (0.8, 0.05, 0.05) comes back as (231, 63, 63), 0.19 of 255 from the exact values.
  - `scene_faces`: a sheet of a box's six sides names six different faces whose paths resolve. After an edit
    (`test.killFace`, an EditCommand of a test kit) removes the bottom, the other five keep their paths.
  - `scene_preset`: each preset sets exactly its fields, another name is refused naming both; on the design's part,
    inspect's ids, depths and normals are the same bytes as without it, and its passes are `prepass_faces ao ao_blur
    main lines tone_map`.
  - `pipeline_combinations` plans lines and sharpening with and without faces; `forgedcc_smoke` uses the inspect
    preset, `faceAt` and a refused `outline.width` from a script.
- **Frame times** (`forgedcc_render_times 100 <adapter> 512 --cores 3 --repeat <n>`), master's program and 3b's with
  each new effect, 4 rounds in turns, on a quiet machine (CPU load 3% to 21%, 10.5 to 10.7 GB free). The unchanged
  frame's render, the median of the rounds' medians:

  | Run | WARP (`--repeat 15`) | RTX 5050 (`--repeat 40`) |
  |---|---|---|
  | master | 18.77 ms | 2.21 ms |
  | 3b, nothing new on | 19.10 ms (+1.7%) | 2.18 ms (−1.6%) |
  | `--faces` | 19.83 ms (+1.06) | 2.88 ms (+0.67) |
  | `--outline` | 26.71 ms (+7.94) | 2.25 ms (+0.04) |
  | `--cavity` | 23.09 ms (+4.32) | 2.26 ms (+0.05) |
  | `--sharpen` | 20.76 ms (+1.98) | 2.25 ms (+0.04) |
  | `--preset studio` | 24.52 ms | 2.28 ms |
  | `--preset inspect`, 100 boxes | **29.01 ms** | 2.96 ms |
  | `--part` | 16.77 ms | 2.01 ms |
  | `--part --preset inspect` | **34.38 ms** | 2.88 ms |

  - The default frame is within the 3% rule: its rounds (19.23, 18.96, 19.15, 19.05) overlap master's (18.56, 19.24,
    18.99, 18.53), and it plans the same passes with the same pipelines.
  - **`inspect` is under 50 ms** at 512² on WARP: 29.0 ms for 100 boxes and 34.4 ms for the design's part.
  - On the RTX 5050 the lines and sharpening cost a few hundredths of a millisecond. Faces cost about 0.7 ms there,
    which is reading the face output back, not drawing it: outlines draw face numbers without reading them and cost
    0.04 ms.
  - The machine was in its fast state this time (master 18.8 ms, against 45.3 ms when 3a was timed).
- **The suite** (`node tools/s3.mjs native-clang-release --jobs 2`): 619 of 619 passed at the first run, with no retry;
  coredcc's own `extern/litestl` stayed uninitialized, and coredcc's submodule was clean afterwards.
- **MSVC** (`native-msvc`, RelWithDebInfo): `forgedcc.node`, the render, scene, view, pipeline and extract tests, the
  dump and the times build with no `warning C` from forgedcc's files, after one fix (C4456, a local named `last`
  twice in `nameFaces`). The stage's tests (`faces`, `lines_*`, `post_plain`, `preset`, `pipeline_*`, `extract_*`)
  pass in that build.
- **Docs:** `docs/rendering.md` ("Faces", "Outlines, cavity and sharpening", "Presets", and the settings' and result's
  tables), `docs/color.md` (the plain tone map), `CLAUDE.md`'s "Layout", `docs/index.md`, the C5 row of
  `docs/tasklist.md`, one entry in `docs/debugging.md`, and the comments of `complex_source.cc` and `renderer.h`.
- **PR #19's review (2026-12-18): widths stopped scaling above a height of 512.** `makeGpuLines` scales
  `outline.width` and `cavity.width` by height / 512, but `lines.slang` then clamped them to 8 pixels, so at a height of
  1024 or more any width above 8 × 512 / height came out thinner, without a word.
  - **The fix:** the shader's cap is now 256 pixels, the largest valid width (8) at the largest height (16384). It only
    bounds the loops; `checkLines` keeps the range. In `outlineAt` the bounds check now comes before `surfaceAt`.
  - **`lines_width`** (WARP and the RTX 5050): a width of 8 draws an outline 16 pixels wide at a height of 1024 and 32
    at 2048, and the cavity marks 16 and 32 pixels across a convex edge. The cavity's pixels spread over twice that,
    since `together` refuses a pixel whose sample lies about as far across the edge as the pixel is from it.
  - **The worst case costs** (`forgedcc_render_times 100 <adapter> 2048 --cores 3 --repeat 5 --outline --cavity
    --line-width <w>`, which gained `--line-width`; CPU load 2%, 10.9 GB free). The unchanged frame's render, best
    of 5:

    | Run at 2048² | WARP | RTX 5050 |
    |---|---|---|
    | no lines | 191 ms | 23.1 ms |
    | widths 1 (4 pixels) | 580 ms | 23.0 ms |
    | widths 2 (8 pixels, what the old cap drew for any width from 2 up) | 920 ms | 23.8 ms |
    | **widths 8 (32 pixels)** | **2,897 ms** (2,971 on a second run) | **30.5 ms** |
    | widths 8 at 512² (8 pixels), for scale | 66 ms | 2.1 ms |

    - On the RTX 5050 the worst case adds 7.5 ms to a 4-megapixel frame. On WARP it takes 2.3 s more than widths of 1:
      the outline reads 8 × 32 neighbours a pixel. The cap's change is what the review asked for; whether to bound that
      cost (fewer taps at large widths, say) was left to the owner, who accepted it as it is (2026-12-18).
  - With the effects off, `forgedcc_render_dump` still gives all 58 files byte for byte the same as master's on both
    adapters.
  - `ctest -L render` passed on both adapters, and the suite (`node tools/s3.mjs native-clang-release --jobs 2`) 621 of
    621 at the first run, with no retry; coredcc's own `extern/litestl` stayed uninitialized. In `native-msvc`,
    `forgedcc.node`, the render tests and the times build with no warning from forgedcc's files, and `lines_width`,
    `lines_outline` and `lines_cavity` pass there on both adapters.

## Stage 3c: comparing two renders

### Tests
- **Tests:** when one box of ten is moved, the comparison reports that box's bounds and only its name. A document that is drawn twice
  compares as `same`, and so does a face that is triangulated another way.

### Found while building (2026-12-18): the depth tolerance does not hold
- **Pressure test:** this stage has no record of its own; the plan's "Pressure test" section (the last) covers every
  stage, this one included.
- **How it was measured:** `forgedcc_scene_tests compare_tolerance <adapter>`, run by hand. It draws the L of
  `tests/render/doc_solids.h`, then splits an edge of its end face in the middle by an edit (`test.splitEdge`), which
  triangulates the faces again on the same surface. It does this from three camera heights at three sizes.
  - Starting a face's loop at another corner did not triangulate it another way: the depths were the same bytes.
- **The plan's rule fails in 5 of 9 cases.** A relative depth tolerance of 1e-5 reports 42 to 294 changed pixels:

  | Eye height, size | Worst change / depth | Worst change in pixel footprints, along the view | Along the normal | 1e-5 rule |
  |---|---|---|---|---|
  | 4.0, 256 × 192 | 2.3e-5 | 1/192 | 1/494 | 125 changed |
  | 4.0, 512 × 384 | 9.7e-6 | 1/228 | 1/590 | same |
  | 4.0, 1024 × 768 | 7.4e-6 | 1/149 | 1/384 | same |
  | 2.5, 256 × 192 | 3.2e-5 | 1/140 | 1/347 | 93 changed |
  | 2.5, 512 × 384 | 1.7e-5 | 1/130 | 1/601 | 106 changed |
  | 2.5, 1024 × 768 | 1.4e-5 | 1/80 | 1/389 | 292 changed |
  | 2.1, 256 × 192 | 4.2e-5 | 1/106 | 1/671 | 42 changed |
  | 2.1, 512 × 384 | 2.9e-5 | 1/76 | 1/476 | 159 changed |
  | 2.1, 1024 × 768 | 4.3e-6 | 1/256 | 1/1604 | same |

  - The table is WARP's. The RTX 5050's is within a few percent of it.
  - A pixel's footprint is its width in the world at its depth.
  - The change follows the pixel's size, not the depth. That points at the rasterizer (D3D12 snaps vertices to 1/256
    of a pixel), though this wasn't proved.
  - Measured along the surface's normal, it is under 1/346 of a footprint in every case.
- **Adopted instead (the coordinator, 2026-12-18; a difference from the plan):** a pixel's depth changed when its
  point moved along the surface's normal by more than 1/32 of the pixel's footprint.
  - In numbers: |Δdepth| × max(|cos θ|, 1/64) > footprint / 32, with θ the angle between the pixel's ray and the
    first render's normal.
  - That is a margin of 10 over the worst case measured.
  - Normals are required, as ids and depth are.
  - **So moves under 1/32 of a pixel go unreported.** For the design's part at 512 × 384, a
    footprint is about 0.5 mm, so a 0.1 mm step is still found.
  - **Seen almost edge-on,** the cosine counts as 1/64 at least. So there a depth must move by 2 footprints along
    the view to count.
- **A second rule the test needed:** with the depth rule alone, the edge split still reported 1 pixel in one view
  (2.5, 256 × 192, on both adapters). It sat on the edge between the end face and the top, and it showed the other face
  after the split: the edge's new vertex is snapped to another place.
  - Such a pixel is the same when both renders hit it, its depths agree to 1/32 of a footprint along the view, and
    each render's surface there is one of the other render's 8 neighbours.
  - The limit it implies: where two faces meet at a shallow angle, their edge can move by up to a pixel unseen, as
    long as their depths stay that close. An edge moved 2 pixels, a face renamed, or a depth off by 1/16 of a footprint
    is still a change (`scene_compare_edges`).
- **Also found:** objects are named by their blocks' ids, which differ from document to document. So two documents
  built the same way differ at every pixel. A comparison is of one document before and after an edit, which is what the
  design asks for.

### Outcome (2026-12-18)
Built on branch `renderer-3c`, on master 0e302e8. No experiment of "Before building" blocks 3c. The one that decided
something, on the depth tolerance, ran during the build; see the section above.
- **What was built:** `forgedcc::compareRenders(before, after)` and `RenderDifference`, in `host/render/compare.h`
  and `compare.cc`, bound for scripts.
  - The fields and methods are the plan's.
  - Faces are named as `faceAt` names them.
  - It works on the CPU, from what the results hold. The frame is untouched.
- **Differences from the plan:**
  - The depth rule, along the normal in pixel footprints, and the edge rule (see above).
  - Normals are required, as ids and depth are. Faces and the picture are compared when both results have them,
    and one result with them and the other without is an error naming the setting.
  - A sheet is refused as "The first render is a sheet of 2 views. Render one view to compare it.", not with
    `useCameraOf`'s message. Different sizes have a message of their own.
  - Comparisons work within one document, before and after an edit. Objects are named by their blocks' ids, so two
    documents built the same way differ everywhere (`scene_compare_triangulation` checks this).
  - The triangulation test splits an edge by an edit (`test.splitEdge`), because starting a loop at another corner
    gave the same triangles.
- **Tests** (`forgedcc_scene_tests`, each on WARP and the RTX 5050, with the same counts on both):
  - `scene_compare_moved`: one box of ten moved by `core.object.setWorld`.
    - Framed again, the comparison is refused naming the camera.
    - With `useCameraOf`, 1,037 pixels change: the pixels the box covers in either render.
    - Their bounds are the box's two places projected by the camera, to the pixel.
    - Only the box and its 3 visible faces are named, and 53 pixels are only shaded.
  - `scene_compare_same`: a document drawn twice is the same, with no shaded pixel.
  - `scene_compare_triangulation`: the edge split is the same; the L moved 1 mm toward the camera has 9,453 changed
    pixels.
  - `scene_compare_tolerance`: after the edge split, the comparison reports `same` in all 9 views (three heights, 256 to
    1024 wide). The test also prints the table above.
  - `scene_compare_small_move`: a move along the end face's normal of 1/8 of a footprint changes 99.9 to 100% of that
    face's pixels, and under 0.2% of the top's, which slides in its own plane. A move of 1/64 changes no pixel of the
    end face. This holds at 256 and 1024 wide in perspective and 512 wide orthographic.
  - `scene_compare_grazing`: a slab's top is seen at |cos θ| from 0.010 to 0.017 (under the 1/64 floor) and from 0.040
    to 0.066. The edge split is the same; a move of 1/8 of a footprint along its normal changes all of its pixels.
  - `scene_compare_edges`: made-up results, without a GPU.
    - The comparison reports `same` for an edge that moved 1 pixel at the same depth.
    - These are changes: the edge moved 2 pixels, or 1 pixel with the depth 1/16 of a footprint off; a face renamed;
      normals tilted on one face.
  - `scene_compare_refused`: eight refusals, each checked against its whole message.
  - `forgedcc_smoke`, from a script:
    - A material edit is the same, with shaded pixels.
    - Hiding a box changes its pixels and names only it, and `writePicture` writes a PNG.
    - A render without depth is refused by name.
- **Picture for the owner:** `c:/dev/artifacts/stage3c-moved-box_forgedcc_forgedcc-1_2026-12-18.png`, the moved box's
  difference picture on the RTX 5050.
- **Pictures:** with nothing new, `forgedcc_render_dump` gives all 58 files byte for byte the same as before, on WARP
  and on the RTX 5050. "Before" is the files from master 4338eeb, which 3b also matched. Frame times weren't taken:
  3c doesn't touch the frame.
- **The suite** (`node tools/s3.mjs native-clang-release --jobs 2`): 637 of 637 passed at the first run, with no retry.
  coredcc's own `extern/litestl` stayed uninitialized, and coredcc's submodule was clean afterwards.
- **MSVC** (`native-msvc`, RelWithDebInfo): `forgedcc.node` and `forgedcc_scene_tests` build with no warning from
  forgedcc's files. The eight compare cases pass there on both adapters.
- **Docs:**
  - `docs/rendering.md`, "Comparing two renders".
  - `CLAUDE.md`'s "Layout".
  - `docs/index.md`.
  - The C5 row of `docs/tasklist.md`.
  - One entry in `docs/debugging.md`.
