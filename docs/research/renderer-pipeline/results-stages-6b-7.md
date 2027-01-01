# Renderer pipeline: results of stages 6b to 7

Copied from the renderer pipeline's implementation plan when it was removed. "The plan" below means that file; its
text is in git history at `docs/plans/2026-12-17-renderer-pipeline-implementation.md` (last in commit 31b82c8's tree).
The renderer as it is now is described in [docs/renderer/](../../renderer/README.md).

## Stage 6b: area, sphere and spot lights

### Tests
- `area_table` (no GPU): the committed table equals a fresh fit within 1e-3 at 100 points, and its errors are at most 10%
  above those of experiment 1.
- `area_light`: a rectangle, a disc and a sphere, 5 roughnesses, 3 angles, against numerical integration in C++. Diffuse
  within 2% for NoV of 0.4 and above, and 7% below. Highlights within experiment 1's worst error for that roughness, plus
  0.02.
- `area_small`: a panel of 1 mm in candela matches a point light within 1%, straight ahead.
- `area_units`: the same panel in candela and in nits differs by at most 1 of 255. Switching, and undoing, gives the same
  stored bytes.
- `area_sides`: the four sides of a cube under a panel are lit, within 2% of integration where nothing blocks.
- `spot_edge`: the cone's edge lies where it should within a pixel.
- `renderkit_light_v2`: a document saved by 6a's build loads.
- **Time:** 16 rectangles with shadows in one frame at 512² on WARP take at most 400 ms. Experiment 3 gives about 180 ms
  with 1 tap, and 9 taps add about 100.

### Outcome (2026-12-19)
Built on branch `renderer-6b`, on master 5808099.
- **What was built:**
  - `render.Light`'s members of the table above, payload version 3, and `renderkit::lightArea`. `intensity` stands for
    `luminousIntensity` on a spot and on an area light in candela, and for `luminance` on one in nits.
  - `tools/fit_ltc` and `render/data/ggx_area_64.bin` (62 s on 3 threads), read by `render/lights/area_table`.
  - `shaders/area.slang`, the formula; `lighting.slang` uses it and the spot's cone; `lights/cube_shadow` fits a spot's
    cube.
  - Documents saved by 6a's build: `renderkit_lights_v2.coredcc` and `scene_lights_v2.coredcc`.
- **The provisional points:**
  - **The scene's length unit isn't needed.** coredcc stores every length in metres, whatever unit the scene shows
    (`docs/embedding.md`, `props/units.h`), so the area in m² is the block's own width × height, or π·width²/4.
  - **A spot's cube** has Z along the spot and k = 0.98 / tan(half the cone's angle), which puts the cone's edge at 98% of
    the +Z face. It is taken when that k is larger than the casters' fit, or than 1 among the casters, up to 1,000.
- **Differences from the plan:**
  - **A third program version, `Sized`,** beside plain and full. Only a frame with a sized light or a spot of some
    intensity uses it, so no other frame runs any of the new code.
  - The renderer gives a disc light 24 sides when the surface's roughness is below 0.15, although the switch was first at 0.1. With the switch at 0.1, a pixel on the rim of a sharp
    highlight changed by 5.9% of the highlight's brightest there; at 0.15 it changes by 1.8%. At 0.3, 1.2%.
  - **Diffuse light uses the highlight's sides,** 8, 16 or 24, because one loop over the edges does both.
  - The shader clips the light's polygon at the surface's horizon as well as at the lobe's horizon. At grazing views the fitted lobe reaches
    below the surface, so a light under the floor would have shown in it.
  - **`area_table` expects 0.041 at roughness 0.02,** the stored table's error in experiment 1's second table. The first
    table's 0.000 is the fit's alone, without the table's rounding and interpolation.
  - **The object's scale changes neither a light's size nor its direction,** except that mirroring along z turns it round, as
    it does a sun. The kit can't see the object, so scaling the size would have made `brightnessIn` change the picture.
    The owner confirmed this (2026-12-19), and that the panel or sphere itself isn't drawn, only its light and
    reflections.
  - A light smaller than a micron is drawn as one of a micron. By its candela it is the same light; its area would have
    left a float.
- **Measured against the tolerances** (worst of both adapters):

  | Test | Limit | Measured |
  |---|---|---|
  | `area_table`, against a fresh fit | 1e-3 | 4.9e-4 |
  | `area_table`, errors against experiment 1 | +10% | +8% (F0 1, roughness 0.02) |
  | `area_light`, diffuse, NoV 0.4 and above / below | 2% / 7% | 0.05% / 5.0%, after the allowance below |
  | `area_light`, highlight, F0 0.04, roughness 0.05, 0.1, 0.3, 0.5, 1 | 0.026, 0.053, 0.125, 0.234, 0.334 | 0.004, 0.006, 0.121, 0.221, 0.135 |
  | `area_light`, highlight, metal | 0.024, 0.080, 0.289, 0.304, 0.026 | 0.003, 0.005, 0.043, 0.077, 0.009 |
  | `area_small`, 1 mm against a point, diffuse | 1% | 0.33% |
  | `area_units`, candela against nits | 1 of 255 | 0 |
  | `area_sides` | 2% | 0.12% |
  | `spot_edge` | a pixel | no pixel wrong beyond one from the edge |
  | `area_switch`, energy / a pixel | none in the plan | 0.024% / 1.8% |

  - `area_light` covers 720 points: 680 in the light, 85 of them with the highlight more than half lit, and 40 behind the
    panel, which get none. A difference of two half floats is off by up to one of their steps, and the diffuse check allows for that.
  - The test `area_small` judges only the diffuse light. At roughness 0.9, the highlight of a 1 mm light differs from a point light's
    highlight by 7 to 17%, because the 1 mm light uses the fitted lobe and not the exact one. That is within experiment 1's errors.
  - **Where a panel touches the floor,** a strip of about a three-thousandth of its size right at its foot is too dark:
    the edge's angle comes too close to 180° for a float there.
- **Other tests:** `area_odd` (panels shining away, in the floor, standing on the point; points inside a sphere, on it and
  over one under the floor), `area_version`, `scene_area_scale`, `scene_area_left_out`, `scene_lights_v2` (the same bytes
  as made now), `renderkit_light_v2`, `renderkit_light_area`, and the cone in `render_cube_fit`.
  - **Undo of `brightnessIn`** gives back the exact bytes, also when the size, the shape, the kind and the scene's unit
    changed without undo in between. Watchers of `intensity` and of the member written hear it.
  - **The tests can fail.** With no rule for surfaces facing away from the centre, `area_sides` failed (the sides were
    black); without the lobe's skew, `area_light` failed 34 times; with a cone 0.3% off, `spot_edge` failed 12 times; with the
    area taken as 1 m², `renderkit_light_area` and `scene_area_units` failed.
- **Pictures:** all 62 dump files are the same as 6a's on both adapters. In `C:\dev\artifacts`:
  `stage6b-panel-disc-sphere-floors_forgedcc_forgedcc-1_2026-12-19.png` (floors of roughness 0.05, 0.15, 0.3 and 0.6) and
  `stage6b-spot-shadow_forgedcc_forgedcc-1_2026-12-19.png`.
- **Frame times** (100 boxes, 512², 4 samples, `--cores 3`, the median of 4 rounds' medians; 12 rounds for no light):

  | | No light | 1 point | 16 points | 1 rectangle | 16 rectangles | 16 discs | 16 spheres | 16 spots |
  |---|---|---|---|---|---|---|---|---|
  | WARP, before | 20.0 ms | 24.7 | 240 | | | | | |
  | WARP, after | 20.0 | 25.7 | 237 | 27.1 | **243** | 291 | 293 | 257 |
  | RTX 5050, before | 2.37 | 2.40 | 4.43 | | | | | |
  | RTX 5050, after | 2.34 | 2.39 | 4.39 | 2.49 | 4.81 | 4.96 | 4.99 | 4.58 |

  - On WARP, a frame with 16 shadowed rectangles takes 243 ms, under the limit of 400 ms. Nearly all of that time goes
    into the shadows, and 16 point lights pay for shadows too.
  - **This machine was about 2.3 times faster than on stage 4b's day,** when the same frame without lights took 46 ms and 16
    point lights 542. At that day's speed 16 rectangles would take about 550 ms, over the limit.
  - On 2026-12-19 the owner accepted WARP's time without changes, whether measured at today's machine speed or at that day's.
  - No light was timed in 12 further rounds, since the first 4 left a doubt (19.4 ms before, 20.4 after).
  - The load was 8 to 100%; two single rounds (a sphere's at 361 ms and a spot's at 1,547) were hit by it, and the
    medians leave them out.
- **The suite** (`node tools/s3.mjs native-clang-release --jobs 2`, one run, no retry): 702 of 702. coredcc's own
  `extern/litestl` stayed uninitialized, and coredcc's submodule was clean afterwards.
- **MSVC** (`native-msvc`, RelWithDebInfo): `forgedcc.node`, the kit, `forgedcc_fit_ltc` and the renderer's, extractor's,
  scene and kit's tests build with no warning from forgedcc's own files, and no fix was needed. 213 of 213
  of their cases pass there, on both adapters.
  - **The table made by the MSVC build is the clang one, byte for byte** (0 of 16,384 values differ), and a second run with
    clang gives the committed file again.
  - The slowest new test takes 6.8 s there (`area_table_fit`); the GPU cases take 2 to 4 s each.
  - The dump on WARP matches clang's 62 files.
- **Docs:** `docs/rendering.md` ("Area lights and spots"), `docs/building.md` ("The area lights' table"), `CLAUDE.md`'s
  "Layout" and the C5 row of `docs/tasklist.md`.

## Stage 6c: soft shadows of sized lights

### Tests
- `soft_panel`: the post of experiment 2, five surfaces, N = 64, against integration. The error over the floor is at most
  1.3 times the one in experiment 2's table.
- `soft_contact`: a cube under a panel: the sides lit, the ground dark beneath it.
- `soft_fit`: a small part under a panel whose points lie on both sides of 1.5 r, with the fit on and off. Both within
  `soft_panel`'s error of integration. This is the test of claim 6.
- `soft_many`: one blocked and one open panel over a glossy floor, against integration. This is the test of claim 7.
- `soft_rules`: a repeated call writes 0 bytes and encodes nothing.
- `soft_near`: a panel 1 cm above a floor, against integration, with no dark or black pixel around it.
- **Time:** 64 samples with 16 panels at 512² take at most 20 s on WARP. Experiment 3 gives 12 to 19 s, under load and
  without the averaging.
- **Docs:** `docs/rendering.md` gains soft shadows, with the cost for each light and sample.

### Outcome (2026-12-19)
Built on branch `renderer-6c`, on master 1da6367. "Pressure test" lists what was found wrong before building any
stage, this one included. B9 and B10 settle claims 6, 7, 11 and 12 there, and neither needed its fallback.
- **What was built:**
  - `lights/light_points`: the point of a light, or of the sun's disc, that each sample stands on.
  - `shaders/soft.slang`, what one sample adds, and the entry point `separateFragment` with its four targets, for the
    fixed material and every network; the pass kind `MainSeparate`.
  - `average` with `formula`, `average_ratio`, and `combine`. `sun_shadow` and `local_shadows` run in every sample when
    their light moves.
  - The sun's `angle`, and the warning above 256 lights times samples.
- **Differences from the plan:**
  - **The pass `combine` works out the light, not the tone map.** It writes the mean radiance, cut once to 0 to 65,000, into
    a texture that it shares with the samples' targets. The tone map stays as it was, and tests can read the light.
  - The sample points on a light come from the Halton sequence (bases 2 and 3), not from the R2 sequence that shifts the pixel. In step with that shift, R2 gave an error
    of 0.085 at 64 samples and 0.077 at 256 in a simulation, and Halton's 0.029 and 0.010. Each light mirrors or turns the
    points in one of 8 ways, by its place in the list.
  - **A sized light that casts no shadow goes wholly into `radiance`,** by the formula, without noise.
  - **Two more guards for half floats:** D is cut at 65,000 as S is, and `shadowed` and `unshadowed` shrink together when
    their sum over all lights would pass it.
  - **`soft_panel` has 3 surfaces at 6 roughnesses,** the rows of experiment 2's table at 64 samples.
- **How the errors are judged.** Experiment 2 took the formula as the truth for an open light. On the GPU the formula has an
  error of its own (stage 6b), so each test gives two numbers: the whole error against integration, and the shadow's alone,
  for which the reference is the open picture darkened as the integral is.
- **Measured** (root mean square, as a share of the light without a shadow, worst of both adapters):

  | Test | Limit | Shadow alone | Whole error |
  |---|---|---|---|
  | `soft_panel`, plastic 0.5 | 0.068 | 0.025 | 0.025 |
  | `soft_panel`, plastic 0.02 | 0.130 | 0.042 | 0.058 |
  | `soft_panel`, metal | 0.088 | 0.045 | 0.055 |
  | The same post seen from low, plastic 0.5 | 0.068 | 0.056 | **0.072** |
  | The same, plastic 0.02 | 0.130 | 0.075 | **0.156** |
  | The same, metal | 0.088 | 0.075 | **0.108** |
  | `soft_low`, 64 samples, plastic 0.5 / 0.02 / metal | 0.107 / 0.205 / 0.139 | 0.005 / 0.009 / 0.012 | 0.007 / 0.050 / **0.163** |
  | `soft_many`, plastic 0.5 / 0.02 / metal | 0.068 / 0.130 / 0.088 | 0.019 / 0.040 / 0.044 | 0.020 / 0.051 / 0.053 |
  | `soft_contact`, the ground | 0.068 | 0.013 | 0.037 |
  | `soft_fit`, own fits / plain cubes | 0.068 | 0.013 / 0.013 | 0.013 / 0.013 |
  | `soft_near`, 64 samples | 0.107 | 0.003 | **0.112** |
  | `soft_sun`, angle 0.17, 64 / 256 samples | 0.03 | 0.015 / 0.008 | |

  - **The bold ones are over the limit, and the tests judge only the shadow there.** An open light has the same error in
    those views (0.059 to 0.184 for the post seen from low, 0.162 for metal under the low panel, 0.112 for the near panel).
    The fitted lobe causes this error at grazing angles, and the error is within stage 6b's tolerances. More samples don't lower it. The owner
    accepted this (2026-12-19).
  - **The worst single points are sharp reflections of a shadow's edge,** as the plan says: 0.59 of the light at roughness
    0.05, and 0.79 seen from low, against 0.38 in the simulation. From roughness 0.35 up the shadow is off by at most 0.09.
  - We measured the width of the sun's penumbra from 10% to 90%: 0.241 m at angle 0.17 and 0.113 to 0.116 m at 0.08. Geometry
    predicts 0.234 m and 0.110 m.
  - **Near a light:** without the limit on the distance, `soft_near`'s shadow is off by 0.0175 at 16 samples, and with it by
    0.006. At 16 samples 1 lit pixel of 826 beside the block is black; at 64 none is.
- We measured the leak of stage 6b on a top that faces away from the panel's centre, behind a wall that blocks the whole panel.
  After one frame, all of the light still reaches the top. With 4 samples, 22% of it does on average and 53% at worst; with 16 or 64 samples, none does.
- **A spot with a radius:** 0.021 for a cone of 0.5 radians and 0.010 for 1.2, and no light outside the cone.
- **Other tests:** `soft_rules` (a repeated call writes 0 bytes and encodes nothing; a moved panel writes only records;
  only lights with a size draw their cubes again), `soft_switch` (1 and many samples in turn, a light moved, widened,
  switched off: the same bytes as a fresh cache's, and no bundle encoded twice), `soft_same` (without a soft light, the
  passes and maps of stage 5), `soft_data`, `soft_again` (another process), `network_soft`, `scene_area_soft`, and cases in
  `pipeline_samples` and `samples`.
- **The tests can fail.** Without taking blocked light away, `soft_panel`, `soft_contact` and `soft_leak` fail; without the
  ratio, or with `shadowed` 20% low, `soft_panel` and `soft_many`; with every point at the centre, `soft_panel` and
  `soft_fit`; with half the sun's angle, `soft_sun`. `soft_near` first passed without the limit on the distance, so it now
  judges 16 samples too, and then fails without it on both adapters (0.0175 against a bound of 0.01).
- **Pictures:** all 62 dump files are the same as 6b's on both adapters. In `C:\dev\artifacts`:
  `stage6c-panel-1-16-64-256-samples_forgedcc_forgedcc-1_2026-12-19.png` and
  `stage6c-sun-angle-0-0.0093-0.05-0.17_forgedcc_forgedcc-1_2026-12-19.png` (256 samples).
- **Times** (100 boxes, 512², `--cores 3`; medians of 3 rounds on WARP and 4 on the RTX 5050):

  | | One frame | One frame, 16 points | 64 samples | 64, 1 point | 64, 1 rectangle | 64, 16 rectangles | 64, 16 discs | 64, 16 spheres |
  |---|---|---|---|---|---|---|---|---|
  | WARP, before | 20.3 ms | 246 | 651 | 937 | | | | |
  | WARP, after | 20.2 | 239 | 646 | 950 | 1,448 | **9,864** | 13,147 | 14,074 |
  | RTX 5050, before | 2.44 | 4.42 | 8.50 | 8.46 | | | | |
  | RTX 5050, after | 2.54 | 4.62 | 8.55 | 8.66 | 16.6 | 115 | 112 | 114 |

  - **64 samples with 16 panels take 9.9 s on WARP; the limit is 20.** The frame without lights took 20 ms in the same
    session, as on stage 6b's fast day. At the speed of stage 4b's day it would be about 23 s, over the limit. The owner
    accepted the time at either speed (2026-12-19), without the saving below.
  - The single frame's WARP times are from 36 rounds. An earlier run of 14 had shown +3.6%. With a second copy of the old
    program among them, 36 rounds gave 20.26, 20.13 (the copy) and 20.16 ms.
  - **The averaging passes** take 0.24 s of 64 samples with one panel (3.7 ms a sample), and 3% of the time with 16.
  - **Letting 16 samples work out the formula** would save about 1.8 s of the 9.9 (18%) at 512². Without the formula at all
    the call took 7.5 s. It wasn't built.
- **Memory:** 168 bytes a pixel in pooled textures, 2.6 GiB at 4096², against 48 bytes for other accumulated frames.
- **The suite** (`node tools/s3.mjs native-clang-release --jobs 2`, one run, no retry): 736 of 736. coredcc's own
  `extern/litestl` stayed uninitialized. After it, only a few long lines were wrapped and a comment was extended; the dumps
  and the MSVC tests ran on the wrapped code.
- **MSVC** (`native-msvc`, RelWithDebInfo): `forgedcc.node` and the render, GPU and kit tests build with no warning from
  forgedcc's own files, and no fix was needed. 297 of 297 of their cases pass on both adapters, and the dump on WARP
  matches clang's 62 files. The slowest new test takes 27 s there (`soft_odd` on WARP), the next 20 s (`soft_panel`).
- **Docs:** `docs/rendering.md` ("Soft shadows"), the kit's description of `angle`, `CLAUDE.md`'s "Layout", the C5 row of
  `docs/tasklist.md`, B9 and B10 in "Before building", and claims 6, 7, 11 and 12.

## Stage 6d: the HDR file and a transparent background

### Tests
- **Tests:** a written file read back by `readHdrFile` is within the format's 1% of the radiance; a slanted edge's alpha is
  its coverage, within 1/4 with MSAA and 0.03 at N = 64; the opaque picture is unchanged.

### Outcome (2026-12-19)
Built on branch `renderer-6d`, on master 382ef40.
- **Pressure test:** this stage has no record of its own; the plan's "Pressure test" section (the last) covers every
  stage, this one included.
- **What was built:**
  - `settings.hdrPath`: the radiance that the tone map reads (`OutputSet::hdr`), as a Radiance `.hdr`
    (`output::writeHdr`), from a single frame, an accumulated one or one with soft shadows. `result.hdrToNits`.
  - `settings.transparent`: the main pass leaves the background out, so its alpha is the surfaces' coverage. The tone map
    divides by it and gives the pictures straight alpha.
- **Differences from the plan:**
  - **"Before exposure" holds only for the settings' and inspection lights.** The extractor multiplies the scene's lights by
    1 / (1.2 · 2^EV100), so their values are exposed. The result says by which EV100 (`ev100`) and gives the factor back
    to nits, `hdrToNits` (1.2 · 2^EV100; 0 when the units are relative).
  - At 64 samples, the test holds the alpha at an edge to the same two bounds as `average_edge`: 0.03 on average and 0.08 at worst. No sequence of
    64 points is within 0.03 in every pixel (stage 5).
  - **A warning counts the pixels cut at 65,000** in the `.hdr`. Negative values and NaN are written as 0, infinity as
    65,504.
- **Alpha on each path:**
  - Where the 8-bit alpha would be 0 (no coverage), the shader writes a color of 0 and divides nothing.
  - **Outlines and cavity:** an accumulated factor also holds the samples that show the background, at 1. They are taken
    out first; else a black outline fades to the surface's color where the edge is thinly covered.
  - **Sharpening:** a neighbour counts by its alpha, else every edge is brightened against the black of empty pixels.
  - **The exposure warning** weighs each pixel by its alpha.
  - **In a single frame** an outline is found at pixels' centres, so a pixel covered only beside its centre has no line, as
    in the opaque picture.
- **A bug found on the way:** `renderSheet` failed for a file whose data only its path asked for, such as `depthPath`
  without `depth` ("the frame has no depth output to write"). It writes the file now.
- **Measured** (the same on both adapters unless given):

  | Check | Bound | Measured |
  |---|---|---|
  | `hdr_file`: a file read back, share of the pixel's largest channel | 1% | 0.77% |
  | `scene_hdr`: a sky of 250 nits at EV100 7, by `hdrToNits` | 1% | 249.6 nits |
  | `transparent_edge`, 4 samples: alpha against coverage, worst | 0.25 | 0.216 |
  | `transparent_edge`, 64 samples: on average / at worst | 0.03 / 0.08 | 0.015 / 0.046 |
  | `transparent_paths`: laid over the background, against the opaque picture | 0.001 | 0.00013 |
  | `transparent_paths`: fully covered pixels that differ from the opaque picture | 0 | 0 |
  | `hdr_mean`: the picture's bytes with and without the `.hdr` | the same | the same |

- **The tests can fail.** Nine changes to the code were each noticed: no division by the coverage, no limit on a tiny
  one, outlines mixed with the background, sharpening against empty pixels, sharpening that drops the alpha, the
  background drawn, soft shadows' alpha divided twice, the sum written without its scale, and the exposure warning
  counting empty pixels. The limit and the sharpening first went unnoticed. `transparent_none` now draws a strip 0.006 of
  a pixel wide, and `transparent_lines` a darker band along the edge.
- **Other tests:** `scene_hdr` (errors, the warning at the limit, a sheet's files), `scene_transparent` (an environment's
  picture hidden, the inspect preset, sheets, `compareRenders`, the warnings), and a Node test that decodes the PNG.
- **Pictures:** with neither setting, all 62 dump files are the same as before on both adapters, which include no
  accumulated frame. So the hashes of `average_hash` and `soft_hash` (16 samples with AO and outlines, the second with
  soft shadows) were compared with a build of the sources before this stage: the same on both adapters. `C:\dev\artifacts` has
  `stage6d-transparent-over-checkerboard_forgedcc_forgedcc-1_2026-12-19.png` (inspect and studio, 64 samples).
- We timed the default frame with 100 boxes at 512², running two copies of the old program and one of the new in turns:

  | | Rounds | Before | New against before | The old program's two copies apart |
  |---|---|---|---|---|
  | WARP | 36 | 19.86 ms | +0.35 ms (1.8%), standard error 0.11 | 0.04 ms |
  | RTX 5050 | 20 | 2.46 ms | 0.00 ms, standard error 0.02 | 0.03 ms |

  The cost on WARP is probably the tone map's, which now tests for transparency in each pixel. A pipeline of its own for
  each of the tone map's three versions might avoid it; it wasn't built or measured. The owner accepted the
  cost (2026-12-19).
- **The suite** (`node tools/s3.mjs native-clang-release --jobs 2`, one run, no retry): 752 of 752. coredcc's own
  `extern/litestl` stayed uninitialized.
- **MSVC** (`native-msvc`, RelWithDebInfo): no warning from forgedcc's own files, and no fix was needed. 313 of 313 of the
  render, GPU and kit cases built there pass on both adapters, and the dump on WARP matches clang's 62 files.
- **Docs:** `docs/color.md`, `docs/rendering.md` ("The `.hdr` file", "A transparent background"), `CLAUDE.md`,
  `third_party/stb/README.md` and the C5 row of `docs/tasklist.md`.

## Stage 7: shadows from the environment

### Tests
- **Tests:** a block on a plane under an even sky against rays in C++, within 0.05 at N = 256; a sky with one bright spot
  matches a sun from there within 5%; a repeated call writes 0 bytes.

B11, the experiment this stage rests on, is in [experiments.md](experiments.md).

### Outcome (2026-12-19)
Built on branch `renderer-7`, on master f140430.
- **Pressure test:** this stage has no record of its own; the plan's "Pressure test" section (the last) covers every
  stage, this one included. B11, above, tested its method before the build.
- **What was built:**
  - `settings.environmentShadows`, off by default and on in the preset "studio".
  - `lights/environment_points`: each sample's direction, by the picture's brightness.
  - The pass `environment_shadow`: in every sample, the casters along that direction into a map of 2,048 texels a side,
    through the sun's pipeline and bias (`fitShadowAlong`).
  - The main pass takes the blocked light from the environment's diffuse light, through pipelines of their own
    (`ProgramKey::environment`). `combine` makes the mean and cuts it at 0 once, as for soft shadows.
- **Differences from the plan:**
  - The renderer takes the directions from the environment picture itself, not from a 64 × 32 copy. So there is no limit on one direction's light,
    and no note about what a limit took (B11). The owner accepted this (2026-12-20).
  - **A single frame ignores the setting.** The warning comes only when the script set it, not when the preset did, so
    "studio" with one sample keeps its picture byte for byte and gives no note.
  - **Against a sun and against rays:** the 5% for the bright spot holds against a sun from there. Against rays the whole
    error reaches 0.066, of which the nine harmonics' own error is most. Without it the worst is 0.047.
- **Found by the suite:** the setting's specialization constant first had id 1, which a material's program may use for a
  constant of its own; such a program then failed to compile (`programs_own_constant`). It has id 65,535 now, the last
  that WebGPU allows, and the test also draws such a program, and one that never calls `litBy`, with the setting on.
- **Measured** (shares of the open floor's light, 256 samples unless given; the same on both adapters within 0.001):

  | Check | Bound | Measured |
  |---|---|---|
  | `sky_even`: a block on a floor against rays, worst of floor and block | 0.05 | 0.027 |
  | The same with 16 and 64 samples, worst | none | 0.23 and 0.099 |
  | `sky_gradient`: the same under a gradient, worst | 0.05 | 0.036 |
  | `sky_spot`: a spot 2° wide against a sun from there, worst | 0.05 | 0.028 |
  | `sky_spot`: against rays, without the harmonics' error, worst | 0.05 | 0.047 |
  | `sky_open`: an open floor with the setting against without, largest change | a half float's last bit | 0.00094 |
  | `sky_ao`: what AO changes in the diffuse light, with the setting / without | 0 / more | 0.0006 / 0.19 |
  | `sky_soft`: the light taken, with and without a soft light in the frame | the same | within 0.0015 |
  | `sky_below`: a block's sides lit from under the floor, worst against rays | 0.05 | 0.036 |
  | `sky_stale`: after each of 12 changes, against a new renderer | the same bytes | the same |
  | A repeated call | 0 bytes | 0 bytes |

- **The tests can fail.** Thirteen changes to the code were each noticed: AO counted twice, nothing ever blocked, no cosine, a
  direction turned over, the sun's fit (which needs a sun), the mean not cut at 0, old directions kept after the picture
  changed, the intensity left out, the maps' matrices written over the sun's, no slope bias, the radiance scaled as a sum,
  the alpha divided twice, and a light without its direction's color. Old directions first went unnoticed: `sky_stale`
  compared with a new cache on the same renderer, whose directions were as old. It now makes a new renderer for each step.
- **Pictures:** with the setting off, all 62 dump files are the same as before on both adapters, and so are the hashes of
  accumulated, soft-shadow and transparent frames against a build of the sources before this stage.
  With more than one sample, "studio" pictures change by design, which the owner accepted (2026-12-20). `C:\dev\artifacts` has
  `stage7-sky-off-on-64-256_forgedcc_forgedcc-1_2026-12-19.png` and
  `stage7-studio-before-after_forgedcc_forgedcc-1_2026-12-19.png`.
- We timed the default frame the same way as in stage 6d (100 boxes, 512², two copies of the old program and one of the new in turns):

  | | Rounds | Before | New against before | The old program's two copies apart |
  |---|---|---|---|---|
  | WARP | 36 | 19.83 ms | +0.20 ms (1.0%), standard error 0.12 | 0.06 ms |
  | RTX 5050 | 20 | 2.12 ms | +0.01 ms, standard error 0.02 | 0.01 ms |

  Neither is clearly more than chance. Both tables were measured before the specialization constant's id changed, which
  changes no other code.

- We also timed the whole frame with the setting, at 512² and with no lights with a size:

  | Boxes | Samples | WARP, off | WARP, on | RTX 5050, off | RTX 5050, on |
  |---|---|---|---|---|---|
  | 100 | 64 | 0.60 s | 0.79 s | 7.3 ms | 9.9 ms |
  | 100 | 256 | 2.35 s | 3.04 s | 26 ms | 37 ms |
  | 1,000 | 64 | 1.29 s | 1.91 s | 28 ms | 61 ms |
  | 1,000 | 256 | 4.91 s | 7.48 s | 100 ms | 234 ms |

  - **For each sample:** about 2.8 ms with 100 boxes and 10 ms with 1,000 on WARP; 0.04 and 0.52 ms on the RTX 5050.

- **Memory:** the map is 16 MB (2,048², 4 bytes a texel), kept once it is made, and the mean is one more target of 8 bytes a
  pixel. The process's peak on WARP goes from 480 to 540 MB with 100 boxes, and from 1.31 to 1.72 GB with 1,000. It is the
  same with 64 and 256 samples. On the RTX 5050 it grows by 20 MB at most; the GPU's own memory isn't in that number.
- **The suite** (`node tools/s3.mjs native-clang-release --jobs 2`): 778 of 778, with no retry. coredcc's own
  `extern/litestl` stayed uninitialized.
- **MSVC** (`native-msvc`, RelWithDebInfo): no warning from forgedcc's own files. 339 of 339 of the render, GPU and kit cases built there pass on
  both adapters (the three `s2_*` tests weren't built), and the dump on WARP matches clang's 62 files.
- **Docs:** `docs/rendering.md` ("Shadows from the environment"), `CLAUDE.md`, `docs/debugging.md` and the C5 row of
  `docs/tasklist.md`.

- **From PR #29's review, for the next change here:** `environmentViews_` gets an entry only for a valid view, and is
  indexed by the sample. That is safe while a view's validity doesn't depend on its direction. `renderer.h` is close
  to 35 KB, so split it before adding to it.
