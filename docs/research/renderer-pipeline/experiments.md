# Renderer pipeline: experiments

Copied from the renderer pipeline's implementation plan when it was removed. "The plan" below means that file; its
text is in git history at `docs/plans/2026-12-17-renderer-pipeline-implementation.md` (last in commit 31b82c8's tree).
The renderer as it is now is described in [docs/renderer/](../../renderer/README.md).

## Experiments
Run on 2026-12-17, before this plan. The programs were throwaway, so the methods are written down here.

- **Machine:** Core Ultra 9 386H, 32 GB, RTX 5050 Laptop. **Other sessions were building and testing on this machine throughout the
  experiments,** so all WARP times were measured under load, and some repeated ones differ by a factor of two. WARP had 3
  cores.
- **Open:** experiment 5 has no result. Its compile ran out of memory, and building stopped there.

### 1. The area light formula on our own GGX
- **Method (CPU, doubles):**
  - The lobe is `shaders/brdf.slang`'s: alpha = max(roughness, 0.02)², height-correlated Smith, Fresnel left out.
  - The fit minimizes the cubed difference with 32² samples from each of the two distributions, by Nelder–Mead from two
    starts. It searches in the logarithms of the widths. With plain widths it got stuck at middle roughness.
  - Error: the formula against 32,768 samples of the true lobe, for 144 random rectangles near the mirror direction, at
    NoV 0.05 to 0.98. 1.0 is a fully lit highlight.
- We measured how far the fitted formula is from the true lobe (rms and worst error):

  | Roughness | F0 = 0.04 | F0 = 1 |
  |---|---|---|
  | 0.02 | 0.000 / 0.000 | 0.000 / 0.001 |
  | 0.05 | 0.001 / 0.006 | 0.000 / 0.004 |
  | 0.10 | 0.005 / 0.033 | 0.008 / 0.060 |
  | 0.15 | 0.019 / 0.127 | 0.024 / 0.162 |
  | 0.20 | 0.022 / 0.107 | 0.033 / 0.161 |
  | 0.30 | 0.031 / 0.105 | 0.063 / 0.269 |
  | 0.50 | 0.057 / 0.214 | 0.068 / 0.284 |
  | 0.70 | 0.079 / 0.268 | 0.024 / 0.148 |
  | 1.00 | 0.074 / 0.314 | 0.001 / 0.006 |

  - The worst cases are at grazing angles.
- **For the lookup table,** the choice of stored values affects the error more than the table's size does. The table below gives the worst error at roughness 0.02 and at 0.05, with F0 = 0.04:

  | Stored, as half floats | 16² | 32² | 64² |
  |---|---|---|---|
  | The inverse matrix, as is usual | 0.998, 0.980 | 0.093, 0.322 | 0.029, 0.027 |
  | The lobe's two widths, its skew, and its angle past the mirror direction | 0.231, 0.057 | 0.100, 0.015 | 0.041, 0.005 |

  - **The chosen design** stores the values of the second row in a 64² `rgba16float` table of 32 KB. Roughness on one axis, √(1 − NoV) on the other.
  - The existing `brdfLut` gives the strength, as F0 · A + B, so no second table is needed.
  - Fitting 64² took 39 s on 3 cores with the first version of the fitter.
- **To choose how many sides approximate a disc,** polygons of the same area were compared with a 256-sided polygon. The figures are rms and worst errors:
  - Diffuse light: 4 sides are off by at most 0.0026.
  - Highlights with 8 sides: roughness 0.3 0.005 / 0.066; roughness 0.5 0.0004 / 0.005.
  - Highlights with 16 sides: roughness 0.05 0.017 / 0.45; 0.10 0.007 / 0.18; 0.2 0.002 / 0.047.
  - Highlights with 24 sides: roughness 0.05 0.007 / 0.18; 0.10 0.003 / 0.048.
  - The rim of a mirrored disc is off by +5.4% and −2.6% of the radius with 8 sides, +1.3% and −0.65% with 16, and
    +0.57% and −0.29% with 24.

### 2. Soft shadows with that formula
- **Method (CPU):** a floor under a 2 × 2 m panel, once behind a post, and once with the panel low over the floor. 30
  points, six roughnesses from 0.05 to 0.8, 32 random starts for each. The true diffuse light comes from 16,384 points
  on the panel, and the true highlight from 16,384 samples of the lobe.
- **Root mean square error,** as a share of the light without a shadow, behind the post. The mixed way is formula minus
  blocked light for diffuse and the ratio for the highlight:

  | Surface | Samples | One ratio | Two ratios | Mixed |
  |---|---|---|---|---|
  | Plastic, color 0.5 | 64 | 0.119 | 0.052 | 0.052 |
  | Plastic, color 0.5 | 16 | 0.148 | 0.092 | 0.092 |
  | Plastic, color 0.5 | 4 | 0.194 | 0.138 | 0.137 |
  | Plastic, color 0.02 | 64 | 0.125 | 0.100 | 0.100 |
  | Metal | 64 | 0.068 | 0.068 | 0.068 |

- With the panel low over the floor the mixed way still follows two ratios: 0.082 for both at 64 samples on plastic 0.5,
  and 0.142 against 0.136 at 16.
- Worst single points, 0.3 to 0.5 at 64 samples, are at the shadow edge of a sharp reflection. More samples help
  slowly there.
- In full shadow the mixed way leaves 0.002 of the light at 64 samples, 0.010 at 16 and 0.05 at 4.
- **To test several lights that share the same three targets,** the plan's pressure test simulated one blocked light and one
  open light on the CPU. Sharing the ratio cost about 0.01 of rms error against one ratio a light. The extra bias at single points was at
  most about 0.08 at 16 samples and 0.06 at 64. That was in doubles, with a constant Fresnel term, the formula taken as
  exact, and two lights.
- **The Fresnel factor of the diffuse light** (added after the pressure test, 233 random rectangles, Python): the formula
  takes it once, for the mean direction of the light. The diffuse light is then off by at most 0.3% for NoV above 0.8,
  1.8% from 0.4 to 0.8, and 7% below 0.4, with medians under 0.05%. Taking it from NoV alone is off by up to 75%.

### 3. Many shadowed lights on WARP
- **Method:** the pressure test's prototype with 101 boxes on a floor, one sample a pixel, 512² cube faces, 3 cores,
  best of 9. The boxes stood in the list in blocks of 4 × 4, so each group of 16 was compact. Two runs, both under load.
- **Drawing the maps,** milliseconds:

  | Lights | Picture | Everything in each face | Groups of 16 | Each object alone |
  |---|---|---|---|---|
  | 1 | 512² | 7.1 to 7.9 | 3.5 to 3.9 | 2.4 to 2.9 |
  | 4 | 512² | 46 to 53 | 15 to 16 | 11 to 12 |
  | 16 | 512² | 247 to 283 | 62 to 65 | 46 to 98 |
  | 16 | 1024² | 142 to 823 | 62 to 563 | 43 to 190 |

  - The maps don't depend on the picture's size. The spread of the last two rows is the load.
  - Draws fell from 9,696 to 4,432 with groups of 16, and to 2,187 with each object alone. Draft 1 said 5,312, because
    the program counted 16 for every group, and the last one holds 5. The times aren't affected.
  - With 1,025 boxes and 16 lights: 711 ms, 179 ms with groups of 16, and 214 ms with each object alone.
- **The main pass,** milliseconds, 16 lights:

  | | 512² | 1024² |
  |---|---|---|
  | Points, 9 taps | 141 to 152 | 533 to 577 |
  | Points, 1 tap | 38 to 40 | 157 to 166 |
  | Rectangles by the formula, 1 tap | 104 to 117 | 363 to 396 |
  | Accumulating, 4 targets, rectangles | 124 to 232 | 451 to 570 |
  | Accumulating, 4 targets, discs of 8 sides | 165 to 247 | 618 to 621 |

  - With one light, accumulating a rectangle took 11 ms at 512² and 32 ms at 1024² (second run).
- **Estimates calculated from these measurements:**
  - A single frame with 16 point lights would take about 0.2 s at 512² and about 0.6 s at 1024².
  - 64 samples with 16 sized lights: about 12 to 19 s at 512² and 33 to 40 s at 1024².
  - The formula is now the largest cost, ahead of the taps and the maps.
  - **Averaging isn't in these numbers.** The passes that add each sample to the running sums weren't part of the
    prototype (B10 in "Before building").
- **RTX 5050:** each of these passes took under 10 ms.

### 4. Shadow bias, the near plane and small parts
- **Method:** a cube map simulated on the CPU, with each texel stored as a float, against rays cast at the same
  points. 9,000 points a case. A point counts as deep when every ray within 3 texels agrees. Then pictures on WARP and
  the RTX 5050.
- **What it leaves open** (corrected after the pressure test):
  - **The numbers come from the CPU alone.** They have no rasterizer and no rasterizer bias, as planned for stage 4b.
  - **The GPU pictures had more bias than the plan.** Their cube pipeline also set a depth bias of −16 and a slope bias
    of −1.5, left over from the sun's. They show that the fit works. They don't test the bias rule.
  - **Grazing light was skipped.** Points where the light arrives less than 1.1° above the surface (NoL up to 0.02)
    weren't counted.
  - B7 in "Before building" repeats it with the planned pipeline and with grazing light.
- **Cases:** a 20 mm part with a 0.3 mm rib and a 0.5 mm step, lit from 50 mm, 0.3 m and 2 m; the same part in
  millimetres; a 6 m room in metres and in millimetres; that room with the light 2 cm under the ceiling; the part on a
  table in that room.
- We used the same bias settings for all of these cases: we moved each point along its normal by 1.5 texels and compared depths
  with a relative bias of half a texel. No deep point was wrong on the CPU, with 1 or 9 taps, at 512². Without the normal offset up to 24%
  of them were.
- **Metres and millimetres gave the same numbers,** because every term is a share of the distance to the light.
- **No fixed relative bias works in every case.** A relative bias of 0.0005 caused no errors in a room, but let light through a part that was 2 m from the light.
- **The near plane** was 1e-4 of the farthest caster's distance.
- When the pressure test simulated 32-bit floats with exact positions, it found no wrong points for any k up to 1,000, at
  either 512² or 1024². With positions off by 4 units in the last place, surfaces lit at 85° from their normal went wrong in 0.6%
  (512²) and 2.8% (1024²) of the points at that limit.
- **Small parts run out of texels,** see difference 2. Picture, plain on the left and fitted on the right, with the light
  at 60 mm, 0.3 m and 2 m (with the extra bias named above):
  `c:/dev/artifacts/small-part-shadow-map-plain-and-fitted_forgedcc_forgedcc-1_2026-12-17.png`.

### 5. The cost of programs with everything off: B2
- **The question:** every material program gets code for AO, local shadows and area lights. The design measured 11 to 27%
  slower frames on WARP at 512² with all of it switched off. Which way of making a plain version avoids that?
- No measurement has been made beyond the figure from the design.
- **What to measure,** when the owner allows building again. Stage 3a's table decides from it.
  - Five texts, with the same scene and the same picture: today's; one version with run-time switches; one with a
    specialization constant (`[vk::constant_id]`, which should become a WGSL `override`); one where the switch is known
    at compile time; and one module with two entry points, plain and full.
  - The design's 8 cases at 512², 3 cores, the best and the median of 25 frames, with the programs run in turns, at
    least 4 rounds. The pictures must be byte-identical.
- **Result (B2, 2026-12-18): the specialization constant costs nothing measurable; run-time switches cost 9 to 42%.**
  - **Method:** a throwaway branch (`b2-experiment`, not merged) gave the renderer the full version's data and bindings:
    per-light `right`, `up` and `shadow`, an `effects` field, and stand-ins for the AO texture, the point lights' cube
    array and the area lights' table (bindings 7 to 9).
    - The full code is the pressure test's: AO read from 4 texels, 9 cube taps a casting light, and a table read a
      light with a size.
    - Each text is a copy of the shaders, linked into a program of its own in place of the embedded ones. A sixth text,
      compile-time *on*, shows what the code costs when it runs.
    - 5 rounds, the 6 programs in turns, 25 frames a case, WARP on 3 cores. The CPU load was 6% to 66%, from other
      sessions.
  - **Slower than today's text, worst of the 8 cases:**

    | Text | Median over rounds of the best frame | Median of the per-round ratios |
    |---|---|---|
    | Run-time switches | +41% | +42% (+9% to +42% by case) |
    | Specialization constant | +2.5% | +1.1% |
    | Compile-time constant | +3.7% | +3.8% |
    | Two entry points in one module | +3.1% | +3.9% |
    | Compile-time on (the code running) | +43% | +43% |

    - The machine switched for stretches of a run into a mode where frames took half as long. The per-round ratios
      leave out the runs in that mode.
    - The compile-time and two-entry-point texts become the same code as today's (below). Their 3–4% is the noise of
      these measurements, so the three ways of making a plain version are equal.
  - **The pictures** of all five texts are byte for byte today's, in all 8 cases. That holds also with the code
    compiled in and switched off at run time.
  - **What Slang writes:**
    - `[vk::constant_id(0)] const bool kFull` becomes `@id(0) override kFull_0 : bool = false;` in the WGSL.
    - A generic `litAt<let V : int>` is specialized for each value. The plain entry point's functions contain none of
      the full code, and the second entry point is emitted beside it.

## Before building
**Stage 1 waits for none of these.** Neither do 2a and 6a. Each row runs before the stage it blocks, so they are in the
order of the stages. All need a compiler, and all but B4 need the GPU.

| | Experiment | Blocks | What it decides |
|---|---|---|---|
| B1 | Back faces marked on closed solids with thin wedges and T-junctions (claim 25) | the marking in 2b, not the rest | The depth bias of that pass. If no bias leaves closed solids unmarked, marks must cover at least 2×2 pixels to be drawn. **Done (2026-12-17):** no bias clears T-junctions, so marks are drawn in 2×2 squares only, with a bias of −4 and a slope of −1. See stage 2b's outcome. |
| B2 | Experiment 5, with the fifth text (claims 13, 14) | 3a | The row of 3a's table. **Done (2026-12-18): the second row,** a specialization constant. See experiment 5. |
| B3 | Ids, depths and normals from the prepass with faces, byte for byte against the plain one, on both adapters (claim 26) | 3b | Whether the two share one vertex shader |
| B4 | The paths of 10,000 faces, timed (claim 21) | `faceAt` in 3b | Whether a result looks up all its faces at once or each when asked |
| B5 | One pipeline with a bind group made from an equal layout (claim 4) | 4a | One object bind group or two. **Done (2026-12-18): one.** Dawn accepts the cache's object group, made with the main layout's group 2, as `castLayout_`'s group 1, on both adapters. See stage 4a's outcome. |
| B6 | The sun's map from today's shader and from `cast.slang`, byte for byte, on both adapters (claim 1) | 4a | Which vertex shader the casters use. **Done (2026-12-18): `cast.slang`.** The four sun's maps of `forgedcc_render_dump` are byte for byte the same, as are all its pictures. See stage 4a's outcome. |
| B7 | Experiment 4 again on the GPU: no rasterizer bias, points compared with rays, and light down to 1° above the surface (claims 8, 9) | 4b | The bias rule, and whether the cube's pipeline needs a slope bias of its own. **Done (2026-12-18): a slope bias of −1.5,** the plan's own fallback. Without one, surfaces lit from under about 9° shadowed themselves (up to 20% of deep lit points on a floor, visibility 0.84 to 0.89). With −0.75, −1.5 or −3 no deep point is wrong, in light or in shadow, down to 0.36°. See stage 4b's outcome. |
| B8 | 64 samples at 4096² on both adapters (claim 28) | 5 | How many samples go into one submit, and how often to wait. **Done (2026-12-19): one sample a submit, a wait every 8th,** as the stage has it. No way of submitting failed or grew the process's memory, on either adapter, and waiting every 8th submit cost nothing measurable against waiting only at the end. See stage 5's outcome. |
| B9 | One sized light whose points lie on both sides of d = 1.5 r (claim 6) | 6c | Whether each sample has its own fit, or the light has one **Done (2026-12-19): each sample has its own fit.** With 34 of 64 points fitted and 30 not, the error is 0.0133 (rms), the same as with the fit off, on both adapters. See stage 6c's outcome. |
| B10 | Two panels, one blocked, with four half-float targets, and a light almost touching a surface. Also the time of the averaging passes (claims 7, 11, 12) | 6c | Whether lights share the three highlight targets; the limits on a sample's light **Done (2026-12-19): all lights share the three targets, and both limits stay.** Two panels are within `soft_panel`'s limits, and a panel 1 cm over a floor leaves no dark pixel at 64 samples. The averaging passes take 3.7 ms a sample at 512² on WARP. See stage 6c's outcome. |
| B11 | Stage 7's method against rays, in C++ first and then on both adapters: the error at 16, 64 and 256 samples, the 64 × 32 copy and the limit, the sequence of directions, and the map's size and bias (added 2026-12-19) | 7 | Whether the stage is built as planned. **Done (2026-12-19): the method holds; the copy and the limit don't.** Directions come from the picture itself, so no limit is needed. The map has 2,048 texels a side. See "B11" in stage 7. |

- **Each of B1 to B7 can be a small program** that uses the library without changes to it. B2 is the one whose compile ran out of memory. B3, B5 and B6
  fit into one program.
- **B8 to B11 need the code of the stage before them.** They are the first step of their stage.
- **Frame times (claim 27) aren't an experiment.** Every pull request measures them.
- **If an answer is no,** the stage's text says what is built instead.

## B11: the experiment (2026-12-19)
A unit block on a floor, in C++ with exact rays, then the built stage on both adapters. Errors are shares of the open
floor's irradiance.
- The method passed this experiment. The table gives the blocked light's error at each sample count (rms over the floor), and the error at the worst point for 256 samples.

  | Sky | 16 | 64 | 256 | 1,024 | Worst at 256 |
  |---|---|---|---|---|---|
  | Even | 0.0815 | 0.0285 | 0.0089 | 0.0041 | 0.034 |
  | One spot, 2° wide | 0.0339 | 0.0110 | 0.0036 | 0.0024 | 0.033 |
  | Gradient | 0.0550 | 0.0201 | 0.0076 | 0.0035 | 0.036 |
  | Gradient with a sun | 0.0260 | 0.0108 | 0.0049 | 0.0035 | 0.078 |

- **The 64 × 32 copy and the limit fail for concentrated light.**
  - The limit takes nothing from the even and the gradient sky, 8.1% from the spot, 26.7% from the gradient with a sun,
    and 59.3% when one texel holds the light. The worst errors are then 0.10 to 0.74.
  - Without the limit, with the copy's own light, the spot's light spreads over 5.6°, a texel of the copy. At 1,024
    samples the error is 0.022 (worst 0.257); from a copy of 128 × 64 0.007 (0.087), of 256 × 128 0.003 (0.031).
  - **Instead, directions come from the picture itself,** halved only until it is at most 1,024 columns wide. Every
    direction then carries the same light, so a bright texel makes no noise. There is nothing to limit and no note to give.
- **Directions come from the Halton (2, 3) sequence,** which the light points also use. Halton (5, 7) and Sobol are no better, each with or without a shift
  of its own. *Since 2026-12-30 the axes are swapped, (3, 2)*, because of the pixel's shift
  ([why](../../debugging/rendering.md#a-thin-bright-line-in-the-corner-between-two-walls-with-shadows-from-the-environment)).
  - R2 in step with the pixel's shift stalls: 0.0104 against 0.0041 at 1,024 samples under the even sky.
  - Sharing the light points' sequence can't bias the picture: the mean of the lights and the mean of the environment
    are added, never multiplied.
- **The nine spherical harmonics introduce an error of their own,** which is present with or without `environmentShadows`.
  That error is up to 0.05 of the open floor's light under the spot, and up to 0.017 under the gradient.
- **To size the shadow map,** the worst error at 256 samples was measured on the RTX 5050 for each map size, with the harmonics' error left out, on floors of 8 m and 40 m:

  | Map | Even, 8 m | Even, 40 m | Spot, 8 m | Spot, 40 m |
  |---|---|---|---|---|
  | 512 | 0.025 | 0.487 | 0.177 | 0.568 |
  | 1,024 | 0.026 | 0.411 | 0.088 | 0.267 |
  | 2,048 | 0.027 | 0.036 | 0.047 | 0.218 |
  | 4,096 | 0.029 | 0.026 | 0.023 | 0.026 |

  - At 1,024 texels, light leaks in under the block's walls on the 40 m floor. At 2,048, the sun's own size, it doesn't.
  - What is left under the spot are points next to the shadow's edge, which a texel puts on its wrong side, as in a sun's
    shadow.
  - The sun's bias needs no change near the horizon or from below the floor.
