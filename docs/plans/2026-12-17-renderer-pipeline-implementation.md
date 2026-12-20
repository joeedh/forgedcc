# Building the renderer's pipeline

- **State:** draft 2, 2026-12-17, with the results of a pressure test folded in (last section). **Every stage is built and merged**
  (2026-12-20); each has an Outcome.
- **Builds:** the approved design, [The renderer's pipeline](2026-12-17-renderer-pipeline.md) ("the design"), stages 1
  to 7 of its "Rough order". The cut view (8) and scattering (9) get plans of their own.
- **Read at:** forgedcc `3da3559`, coredcc `a1b0e39` (the role `face` at `c5b229e`), Dawn `0f88ff9`, Slang 2026.23.
- **Short on time?** Read "Differences from the approved design", "Before building", "The stages at a glance" and
  "Pressure test".

## Differences from the approved design
The first two change how something is built. **The owner approved both on 2026-12-17.**

### 1. Only the highlight uses the ratio
- **The design says:** the formula's light times shadowed over unshadowed, for all the light of sized lights.
- **This plan:** diffuse light is the formula minus the blocked light. Only the highlight uses the ratio.
- **Evidence (experiment 2):**
  - One ratio for both is wrong on glossy plastic by up to +0.36 and −0.29 at roughness 0.05, as a share of the
    unshadowed light. Random points on the light rarely hit a narrow highlight, so the diffuse part sets the ratio.
  - Two ratios fix it but need 56 color bytes a sample, and WebGPU allows 32.
  - The mixed way is as accurate as two ratios and needs the same three extra targets as the design.
- **If refused:** one ratio for both, as designed. The targets and passes are the same, and only the shader's sums
  change. Glossy plastic then shows wrong shadows below roughness 0.2.

### 2. The shadow cube is fitted to the casters
- **The design says:** a cube of 512² faces around each light, in the world's directions.
- **This plan:** when a light stands outside the casters, its space is turned and stretched so that they fill one face.
  Stage 4b defines it.
- **Evidence (experiment 4):** at 512², a 20 mm part lit from 0.3 m has blurred shadows, and from 2 m none. Fitted, a
  texel on the part is 0.05 mm from both distances, and the shadows are crisp.
- **Cost:** one 3×3 matrix a light. Faces that see nothing draw nothing.
- **Limit:** a large floor or a room among the casters takes the gain away, as it does for the sun.
- **If refused:** the matrix is the identity, and nothing else changes. A small part lit from far away then needs larger
  faces, up to 2048², and from 2 m even those lose its details. Stage 4b's warning about coarse maps says so.

### Smaller ones
- **Lists can't be culled for each face as they are.** The design has each cube face draw "only the lists it can see".
  A list holds all objects of one material, so that gains nothing in a scene of one material. Stage 4a adds groups of
  nearby casters.
- **The factor of cavity and outlines gets a target of its own.** The design puts its average in the radiance's fourth
  channel. A transparent background needs that channel for its coverage.
- **The design's times for 16 lights** are replaced by the ones in experiment 3. The design's "Cost" now says so.

## Experiments
Run on 2026-12-17, before this plan. The programs were throwaway, so the methods are written down here.

- **Machine:** Core Ultra 9 386H, 32 GB, RTX 5050 Laptop. **Other sessions were building and testing on it the whole
  time.** WARP times are therefore measured under load, and some repeated ones differ by a factor of two. WARP had 3
  cores.
- **Open:** experiment 5 has no result. Its compile ran out of memory, and building stopped there.

### 1. The area light formula on our own GGX
- **Method (CPU, doubles):**
  - The lobe is `shaders/brdf.slang`'s: alpha = max(roughness, 0.02)², height-correlated Smith, Fresnel left out.
  - The fit minimizes the cubed difference with 32² samples from each of the two distributions, by Nelder–Mead from two
    starts. It searches in the logarithms of the widths. With plain widths it got stuck at middle roughness.
  - Error: the formula against 32,768 samples of the true lobe, for 144 random rectangles near the mirror direction, at
    NoV 0.05 to 0.98. 1.0 is a fully lit highlight.
- **Error of the fit itself,** rms and worst:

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
- **The table:** what it stores matters more than its size. Worst error at roughness 0.02 and 0.05, F0 = 0.04:

  | Stored, as half floats | 16² | 32² | 64² |
  |---|---|---|---|
  | The inverse matrix, as is usual | 0.998, 0.980 | 0.093, 0.322 | 0.029, 0.027 |
  | The lobe's two widths, its skew, and its angle past the mirror direction | 0.231, 0.057 | 0.100, 0.015 | 0.041, 0.005 |

  - **Chosen:** the second row at 64², `rgba16float`, 32 KB. Roughness on one axis, √(1 − NoV) on the other.
  - The existing `brdfLut` gives the strength, as F0 · A + B, so no second table is needed.
  - Fitting 64² took 39 s on 3 cores with the first version of the fitter.
- **Sides for a disc,** a polygon of the same area against one of 256 sides, rms and worst:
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
- **Several lights in the same three targets:** the plan's pressure test simulated one blocked and one open light on the
  CPU. Sharing the ratio cost about 0.01 of rms error against one ratio a light. The extra bias at single points was at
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
- **What follows,** worked out from these numbers:
  - One frame with 16 point lights: about 0.2 s at 512² and 0.6 s at 1024².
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
- **One rule served all of them:** move the point along its normal by 1.5 texels, and compare with half a texel of
  relative depth bias. No deep point was wrong on the CPU, with 1 or 9 taps, at 512². Without the normal offset up to 24%
  of them were.
- **Metres and millimetres gave the same numbers,** because every term is a share of the distance to the light.
- **A fixed relative bias is wrong.** 0.0005 was harmless in a room, and let light through a part that was 2 m away.
- **The near plane** was 1e-4 of the farthest caster's distance.
- **In 32-bit floats** (the pressure test's simulation): no wrong point up to k = 1,000 at 512² and 1024² when positions
  are exact. With positions off by 4 units in the last place, surfaces lit at 85° from their normal went wrong in 0.6%
  (512²) and 2.8% (1024²) of the points at that limit.
- **Small parts run out of texels,** see difference 2. Picture, plain on the left and fitted on the right, with the light
  at 60 mm, 0.3 m and 2 m (with the extra bias named above):
  `c:/dev/artifacts/small-part-shadow-map-plain-and-fitted_forgedcc_forgedcc-1_2026-12-17.png`.

### 5. The cost of programs with everything off: B2
- **The question:** every material program gets code for AO, local shadows and area lights. The design measured 11 to 27%
  slower frames on WARP at 512² with all of it switched off. Which way of making a plain version avoids that?
- **What is known:** nothing beyond the design's number.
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

- **B1 to B7 are small programs** on the library as it is. B2 is the one whose compile ran out of memory. B3, B5 and B6
  fit into one program.
- **B8 to B11 need the code of the stage before them.** They are the first step of their stage.
- **Frame times (claim 27) aren't an experiment.** Every pull request measures them.
- **If an answer is no,** the stage's text says what is built instead.

## The stages at a glance
Each row is one pull request. It leaves every test passing and is useful alone. Sizes are guesses in changed lines,
tests included.

| | Stage | Gives | Needs | Size |
|---|---|---|---|---|
| 1 | Pass list and target pool | less memory; a call without the picture; the base for the rest | — | 1,700 |
| 2a | Readable data | id colors and legend, depth PNG, normals and positions by pixel, the camera used | 1 | 1,100 |
| 2b | Views | named views, framing on an object, hiding, a sheet of views, back faces marked | 2a | 1,300 |
| 3a | One lighting struct, program versions, AO | ambient occlusion | 1, experiment 5 | 1,500 |
| 3b | Face ids, outlines, cavity, sharpening, plain tone map, presets | `inspect` | 2b, 3a, the pin of coredcc's `face` role | 1,700 |
| 3c | Comparing two renders | what an edit changed | 3b | 600 |
| 4a | Groups of casters | faster shadows; the sun moves onto them | 1 | 900 |
| 4b | Point light shadows | shadows indoors | 3a, 4a | 1,300 |
| 5 | Accumulated frames | smooth edges and AO | 3b, 4b | 1,100 |
| 6a | The light block's units | brightness in lux, candela and nits | 1 | 900 |
| 6b | Area, sphere and spot lights | panels and lamps | 4b, 6a | 1,800 |
| 6c | Their soft shadows | soft shadows | 5, 6b | 900 |
| 6d | HDR file and transparent background | compositing | 5 | 500 |
| 7 | Shadows from the environment | a product grounded in HDR light | 6c | 700 |

- 2a, 4a and 6a can be built side by side. They share only the settings and the bindings.
- Stages 1 to 4a are in full detail, because the later ones stand on them. In 4b to 7, what is marked *provisional* may
  change once the stage before it is built.

## Rules for every stage
- **Pictures:** with the new settings at their defaults, `display`, `toneMapped`, `depth`, `normal` and `id` are byte for
  byte what the previous stage drew, on WARP and on hardware. The one exception is 4b, for documents with point lights.
  - The check is `forgedcc_render_dump`, which stage 1 adds before it changes anything. It draws 8 render worlds and
    writes their five outputs, as the design's pressure test did. It also draws two documents through
    `forgedcc::render`, so that the host and the extractor are covered: one with scene lights and a scene camera, one
    with a shading network. It runs before and after on one machine, and the files are compared.
- **Counts:** an unchanged frame writes 0 bytes and encodes no bundle. `tests/render/test_rules.cc` keeps every number
  it checks today.
- **Times:** `forgedcc_render_times` gains `--cores 3 --repeat 15` and prints the best and the median. A change is
  measured against the commit before it, in turns, at least 4 rounds. The machine's load is written beside the numbers.
  - No stage may slow the default frame on WARP at 512² by more than 3% at the median.
- **Settings** are checked in one place. An error says what is wrong and what to do: "The AO radius is -1. Use 0 for an
  automatic radius, or a length in scene units."
- **Scripts:** existing fields keep their names, meaning and defaults. New ones are plain members, so a script that
  doesn't know them sees today's behaviour.
- **Docs:** every pull request updates the C5 row of `docs/tasklist.md`, and adds an "Outcome" to its stage here with the
  measured times and errors. A bug that took effort goes into `docs/debugging.md`. What else a stage updates stands under
  its "Docs".

## How the code is divided
`renderer.cc` is 26 KB and would pass 35 KB in stage 3. New code goes into these folders from stage 1 on. Files that
exist keep their paths unless listed.

| Folder | Holds |
|---|---|
| `render/renderer.h`, `renderer.cc` | `Renderer`, its start, and the frame: plan, sync, records, passes, readback |
| `render/pipeline/` | `pass.h` (a pass's description), `plan` (what runs), `targets` (the pool), `records` (uniforms with a GPU copy), `pipelines` (from `renderer.cc`: `makePipelines`, `addMainPipeline`) |
| `render/passes/` | one file a pass: `shadow`, `prepass`, `main`, `tone_map` (these from `passes.cc`), then `ao`, `lines`, `sharpen`, `average` |
| `render/lights/` | `cast_groups`, `cube_shadow`, `area_table`, `samples` |
| `host/render/` | from `host/render_api`: `settings`, `result`, `document` (`renderDocument`), then `views`, `sheet`, `compare`; `render_api.h` stays and includes them |
| `tests/render/` | one test file a feature, each a set of cases as today |

## Stage 1: the pass list and the target pool

### Types
```cpp
enum class PassRate { Once, PerSample };
/* Needs: can't run without it. Reads: uses it when it is there. Makes: first writer. Changes: reads and writes. */
enum class UseKind { Needs, Reads, Makes, Changes };

struct TargetDesc {
  const char *name;              /* "radiance", "ao" */
  WGPUTextureFormat format;
  int divisor = 1;               /* 2: half the picture's size, rounded up */
  bool multisampled = false;     /* has the frame's samples, else 1 */
  bool pooled = true;            /* false: the main pass binds it */
};
struct PassUse {
  const char *target;
  UseKind kind;
  bool (*when)(const FrameInfo &) = nullptr;           /* null: always */
};

struct PassDesc {
  const char *name;
  PassRate rate = PassRate::Once;
  litestl::util::Vector<PassUse> uses;
  bool (*on)(const FrameInfo &);                       /* from the settings and the scene */
  void (*encode)(FrameContext &, WGPUCommandEncoder);
};

struct FramePlan {
  litestl::util::Vector<int> passes;                   /* that run, in order */
  struct Life { int target, first, last; };
  litestl::util::Vector<Life> targets;                 /* that exist, with their first and last pass */
};
coredcc::Result<FramePlan> planFrame(std::span<const PassDesc>, std::span<const TargetDesc>, const FrameInfo &,
                                     std::span<const char *const> outputs);
```

- `planFrame` touches no GPU, so it is tested without one. It first drops the uses whose `when` is false, then walks the
  list backwards:
  - A pass runs if it is on and it makes or changes a target that an output or a later running pass uses.
  - A running pass that needs a target which nothing makes is an error that names both. So are two passes that make one
    target in the same frame.
  - `Reads` of a target that nobody makes binds the target's 1×1 stand-in.
- **Every target that a running pass makes exists,** also one that nobody reads, since the pass draws into it. If no
  other pass and no output uses it, its contents are discarded at the end of the pass.
- `checkPasses` runs at startup, on what doesn't depend on the frame. It refuses two makers of a target when neither has
  a `when`, a use before the target is made, and any change to `depth`, `normal`, `id` or (stage 3b) `face` after the
  prepass.
- **Two writers in a row use two names.** In stage 3b the tone map makes `display_soft` when the picture is sharpened,
  and `sharpen` makes `display` from it. Otherwise the tone map makes `display`.
- `FrameContext` gives an `encode` the renderer, the cache, the view, the pool's views by target name, and the output
  counts.
- **This description is also the one that kits will fill in** (the design's item 10). Names are strings for that reason.
  Registration itself is not built.

### The passes in this stage
| Pass | Uses |
|---|---|
| `sun_shadow` | makes `sun_map` (not pooled) |
| `prepass` | makes `prepass_depth`, `depth`, `normal`, `id` |
| `main` | reads `sun_map`; makes `radiance`; with 4 samples also `color_msaa` and `depth_msaa`, with 1 `depth_main` |
| `tone_map` | needs `radiance`; makes `tone_mapped`, `display` |

- `prepass_depth` is discarded until a later pass uses it. Stage 2b's does.

### The pool
- A texture is found by format, size, sample count and usage. Two targets share one when their lives don't overlap.
- **An output lives to the end of the frame:** its `last` is `passes.size()`, one past the last pass. The copies for
  readback are recorded there (`renderer.cc:610-637`). Otherwise `normal` and `tone_mapped`, which have the same format
  and usage, could share a texture, and the normals file would hold the picture.
- A texture not used in 8 renders is destroyed, as material programs are. The pool counts every render.
- **A limit on what is kept:** textures that the current frame doesn't use may hold 256 MiB together. Above that, the
  least recently used go first, before new ones are made. So two documents of ordinary sizes don't make textures on every
  call, and a change from one 4096² size to another doesn't hold both.
- Bind groups made from pooled textures are kept with them and go with them.
- **Memory:** the default frame drops from 92 to 68 bytes a pixel. The prepass's targets take 20, and the main pass's
  1-sample depth, which a frame with 4 samples doesn't use, takes 4.

### Settings and results
| Field | Where | Default | Meaning |
|---|---|---|---|
| `picture` | `RenderSettings` | true | Draw the picture. False skips the main pass, the programs and the environment. |
| `passes()` | `RenderResult` | | The names of the passes that ran, in order |

- `picture = false` with a `displayPath` is an error: "A picture file was asked for, but `picture` is false."
- `colorAt` returns −1 without a picture, as it does outside the image.
- `checkExposure` is skipped without a picture.

### A call without the picture
The cache is still synced and the prepass's bundles still bind group 0, so three things have to exist.
- **Group 0 always has every entry.** `EnvironmentLighting` makes two 1×1 black cubes in `init()` and returns them until
  the first `update()`. `ready()` tests a flag instead of the view. The sun's map uses the existing 1×1 `noShadow_` until
  a frame with a picture makes the real one. That first picture then makes group 0 again, and encodes the prepass's
  bundles once more.
- **The lists keep their keys.** They are keyed by program, so a call without a picture must give every shader the id that
  a picture would. `resolvePrograms` becomes two functions:
  - `programIds` finds or adds an entry for each of the world's shaders and returns its id. It compiles nothing.
  - `requestPrograms` compiles the missing ones, and makes the pipeline for the sample count. Only a picture calls it. An
    entry without a module or an error is one that hasn't been compiled yet.
- **Calls without a picture don't age compiled programs.** An entry notes the last render that had its shader, and the
  last picture that did. A compiled one goes when it was in neither the last 8 renders nor the last 8 pictures. One that
  was never compiled goes after 8 renders, so that edits to a network don't pile up texts.
- **The view's bytes don't change with `picture`.** The sun's fit is still worked out, though its map isn't drawn, and
  the environment's part comes from what the last `update()` left. `FrameOutputs::shadow` is reported as not valid.

### Also in this stage
- The device asks for the adapter's `maxSampledTexturesPerShaderStage`, at most 48.
- **Two saved documents with lights, written by today's build,** go into `tests/data/`, with their values in a text
  beside them, for stage 6a. They have to be made before the block changes.
  - One has only blocks of the kit `render`, because `renderkit_light_v1` loads it in a bare Runtime and expects no
    issue. A block whose type isn't registered is reported as one (coredcc `lib/io/fill.cc`, `LibraryFiller::why`). It
    holds a sun of 50,000 lux, a point of 140 cd, an environment of 3,000 nits, one light that doesn't cast, and one with
    an image path.
  - The other has the same lights over two boxes and a floor from UberTopo, for `scene_lights_v1`.

### Order of work
1. `forgedcc_render_dump` and the two documents, on today's renderer. Run the dump, and keep its files.
2. The plan of a frame and its tests, without using it.
3. The pool and the passes, with the dump compared.
4. `picture`, `passes()` and the raised limit.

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

### Docs
- `CLAUDE.md`, "Layout": the line on `source/forgedcc/render/` (`passes.cc` goes; `pipeline/` and `passes/` come), the one
  on `host/render_api.h`, and a line for `tests/data/`.
- `docs/building.md`: how to run `forgedcc_render_dump` and compare its files, and the new options of
  `forgedcc_render_times`.
- The comments at the top of `renderer.h` and `render_api.h`, which describe the frame.

### Risks
- Bundles hold bind group 0, so nothing in it may come from the pool. `pooled = false` says so, and `checkPasses` refuses
  a pooled target that a drawing pass binds through group 0.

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
- **A target's texture usage is the same in every frame** (`targetUsages`): attachment, binding if any pass reads it,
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

### Settings and results
| Field or function | Default | Meaning |
|---|---|---|
| `settings.idColorsPath` | "" | The ids as a PNG, each in a color of its own |
| `settings.depthPngPath` | "" | The depth as a grey PNG, near light and far dark |
| `settings.normals` | false | Keep normals for `normalAt` |
| `result.idColor(id)` | | That color, as `#rrggbb` |
| `result.legend()` | | One line an object in the picture: color, id, object |
| `result.depthPngNear`, `depthPngFar` | | The depths of white and black in that PNG, in scene units |
| `result.normalAt(x, y)` | | The world normal; zero for the background |
| `result.positionAt(x, y)` | | The world position; needs `depth` |
| `result.hit(x, y)` | | Whether something is there, since a position has no spare value |
| `result.cameraEye`, `cameraTarget`, `cameraUp`, `orthographic`, `fovY`, `orthoHeight`, `nearClip`, `farClip` | | The camera that was used |
| `result.ev100` | | The exposure that was used: the scene camera's, else the settings' |
| `settings.useCameraOf(result)` | | Copies the camera and its EV100, so that a second render has the same view |

- **`idPngPath` keeps its raw ids.** A script may be decoding it. Its description points to `idColorsPath`.
- **The color of an id** depends only on the id. The background is black. With b = (id / 64) mod 64 and whole divisions:
  - hue = fraction(id × 0.618034);
  - lightness = {0.41, 0.51, 0.60, 0.71}[id mod 4] ± 0.012 × (b mod 8): plus for 0.41,
    minus for the other three;
  - saturation = {0.90, 0.79, 0.52}[(id / 4) mod 3] − 0.02 × (b / 8);
  - then HSL to RGB, rounded to 8 bits.
  - Ids 1 to 64 differ from each other by at least 27 in some channel, and ids 1 to 4,096 all differ. The pressure test
    found the table, because obvious ones fail. I computed both numbers again, with the wrap at 4,096 that it lacked.
- **`positionAt`** uses the camera in doubles: the point on the pixel's ray whose distance along the view is the depth.
- `cameraTarget` is the point on the view axis at the depth of the scene's centre.
- **`useCameraOf` also keeps the exact camera matrix,** in a member that scripts don't see, beside the eye, target and up
  it came from. The renderer uses it while those three are unchanged. Working the matrix out again from them can differ
  in its last bits, and then so can pixels.
  - It sets `cameraFrom` to "settings" and `frameAll` to false. The scene camera's EV100 wouldn't be read then, which is
    why `ev100` is copied.

### Tests
- `output_id_colors` (no GPU): the two promises above.
- `output_depth_png` (no GPU): white and black are the reported depths, and the steps between are even.
- `scene_position`: for 200 pixels on a box 1 m away and on one 1 km away, `positionAt` is on the box's face within 1e-5
  of the distance.
- `scene_camera_again`: a framed render, then one with `useCameraOf`, are byte-identical. The same with a scene camera
  of EV100 9, and the scene's lights.
- Node: each field and function from a script, and `legend()` against `objectOf`.

### Docs
- A new guide, `docs/rendering.md`: what a script can ask of `forgedcc::render` and read from its result. Each later stage
  adds its settings there. `docs/index.md` gets it under "Guides".
- `CLAUDE.md`, "Layout": the line on `host/render_api.h`, which splits into `host/render/`.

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
    depth by that fraction of the depth's slope across a pixel, and a small image has a steep slope per pixel. At 256
    pixels the largest error is 3.9e-6 on WARP and 5.1e-6 on the RTX 5050 at 1 m, and 6e-7 at 1 km.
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

### Settings and functions
| Field or function | Default | Meaning |
|---|---|---|
| `settings.view` | "" | `front`, `back`, `left`, `right`, `top`, `bottom` or `iso`: an orthographic view that frames the scene. "" uses the other camera fields. |
| `settings.frameOn` | "" | An object to frame instead of the whole scene, as pointer text |
| `settings.hide(object)`, `settings.isolate(object)`, `settings.showAll()` | | Leave objects out of this render, or draw only the chosen ones |
| `settings.backFaces` | "hidden" | "marked" draws back faces in magenta, where no front face is nearer |
| `forgedcc::renderSheet(host, settings, views)` | | Several views in one picture, `views` as "front, top, right, iso" |

- **Directions:** z is up and the front is towards −y, which `kFrameFrom` already assumes. `top` has +y up in the picture
  and `bottom` has −y up, so +x is to the right in both.
- `view` uses the settings' camera over the scene's. Together with `lookFrom` it is an error.
- **Framing a named view** fits what the camera sees, not a sphere: the eight corners of the bounds, projected onto the
  picture's two axes. The larger side then takes 1/1.05 of the picture, which leaves the 5% that `frameAll` leaves. The
  clip planes come from the sphere, as today. `frameAll` itself doesn't change, so existing pictures don't.
  - `frameOn` with `view` empty frames the object's bounds as `frameAll` frames the scene's.
- **Hiding:** `RenderObject` gains `visible`. A hidden object keeps its slot and its mesh, so showing it again uploads
  nothing. It leaves the lists, the id table, the framing and the shadows.
  - The lists it was in are encoded again. No other bundle is.
  - A name that isn't an object in the scene is an error that names it.
- **A sheet** draws each view as a tile of the picture. The result's pixels cover the sheet, and `idAt`, `depthAt`,
  `positionAt` and the rest find the tile first, and use its camera. `result.tileAt(x, y)` names the view.
  - A sheet has several cameras, so `cameraEye` and the other camera fields stay at their defaults. `useCameraOf` and
    (stage 3c) `compareRenders` refuse one: "This result is a sheet of 4 views. Render one view to use its camera."
- **Back faces** get a pass of their own, after the prepass:
  - `back_faces` needs `prepass_depth` and makes `back_mask` (`r8uint`). It draws the lists with front faces culled and
    writes 1 where a back face is nearer than the prepass's depth, which it doesn't write. A small depth bias pushes back
    faces away, so that the thin edge of a closed solid isn't marked (B1).
  - The tone map reads `back_mask` and writes pure magenta into the display there. So the tone map can't shift the color.
  - `back_mask` is read back as an output, and `result.backFacePixels` is the count of its ones.
  - Ids, depth, normals, the material programs and the main pass stay as they are. The marks have one sample a pixel, so
    their edges are jagged.
  - Draft 1 drew them in the main pass, which needed two pipelines, sent magenta through the tone map and had nothing to
    count.
- **The `lookFrom` fix:** `render::lookAt` takes +y as up when `up` is parallel to the direction: when the length of their
  unit vectors' cross product is under 1e-6, which is the kit's `render.lookAt`'s rule. If `up` is itself ±y, it takes +z.
  `frameAll`'s wider limit of 0.999 stays in `frameAll`. Here it would turn pictures of scripts that look down at an angle
  of up to 2.6° today.

### Effect on the rules
- `kPassKinds` grows from 4 to 5, and the readback ring from 5 slots to 6. With the defaults, nothing is encoded for the
  new kind.
- **A sheet can't keep the 0-byte rule.** Object matrices are relative to the camera, and each tile has another one. A
  repeated sheet writes the objects and the view once a tile. It encodes no bundle.

### Tests
- `world_lookat` (no GPU): straight down, straight up, and along `up` for the three axes give finite, rigid frames. A
  direction 1° from `up` gives the same matrix as today, bit for bit.
- `scene_views`: an L-shaped solid, its sides along the axes, from each of the 7 views, against ids ray-cast in C++. In
  the six straight views its outline fills the picture within 2 pixels of the 5% margin.
- `scene_hide`: the picture equals one of a document without the object; the next frame with it shown uploads no mesh.
- `scene_back_faces`: a box with one face missing and one with a face turned over show magenta where C++ rays say so, and
  the count agrees. A closed box, a wedge of 1° and a solid with T-junctions give the same bytes as with "hidden".
- `scene_sheet`: each tile equals its view drawn alone; drawn twice, the sheet encodes no bundle; `useCameraOf` refuses it.

### Docs
- `docs/rendering.md`: views, sheets, hiding, back faces.
- `CLAUDE.md`, "Layout": `host/render/` gains `views` and `sheet`.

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
  - **So claim 25 broke for T-junctions, and the plan's fallback was built:** a mark is drawn only where it is part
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

## Stage 3a: one lighting struct, program versions, AO

### What every material program calls
The generated text changes once, here, and then holds until after stage 7. `kCompilerVersion` becomes 3.
- **The network compiler writes `litAt` and nothing else.** `programs.cc` appends a *tail* that holds the entry points,
  before it compiles. A program is still found by the generated text alone. So a new entry point, such as 6c's with four
  targets, changes the tail and no network's text.
- The hand-written programs of `test_programs.cc` then define `litAt` too, not `mainFragment`.

```slang
public struct Reaching { public float sun; public float ao; public float lights[kMaxPointLights]; };
public struct Lit { public float3 color; public float3 formula; public float3 shadowed; public float3 unshadowed; };

Lit litAt<let version : int>(VertexOut i)            // generated: evaluates the network, then
{                                                    //   Reaching r = reachingAt<version>(i);
    ...                                              //   sum.add(weight, litBy<version>(surface, r)); for each lobe
}
// the tail, from programs.cc:
[shader("fragment")] float4 mainFragment(VertexOut i) : SV_Target { return oneTarget(litAt<kFull>(i)); }
```

- `reachingAt` works out the sun, each local light and AO once a fragment. It uses the mesh's own normal, not a lobe's.
- `formula`, `shadowed` and `unshadowed` stay zero until stage 6c, whose tail has an entry point with four targets.
- The fixed material in `mesh.slang` uses the same functions.
- **`version` is a type parameter only in the third row of the table below.** A specialization constant isn't known when
  Slang compiles, so it can't be one. In the first two rows the line reads `Lit litAt(VertexOut i, int version)`, and the
  tail passes the uniform or the constant. The bodies test `version == kFull` in all rows, so nothing else differs.

### Program versions, whichever way experiment 5 goes
A frame needs the **full** version when AO is on, a local light casts, or a light has a size. Otherwise the **plain** one
does. The renderer is built around a key, and only the last step depends on the measurement:

```cpp
struct ProgramKey { uint32_t program; ProgramVersion version; uint32_t samples; uint32_t targets; };
int pipelineFor(const ProgramKey &);   /* finds or makes it */
```

The first row that holds is built. "Slower" is the median against today's text, in the worst of the 8 cases.

| The measurement says | What is built |
|---|---|
| One version with run-time switches is at most 3% slower | One version. `version` is always Full, and the key keeps the field. |
| The specialization constant is at most 3% slower | One module a material. The constant is set when the pipeline is made. |
| The compile-time text is at most 3% slower | Two entry points in one module, `plainFragment` and `mainFragment`, which call `litAt` with two values. If Slang doesn't remove the code, two modules, from two texts of a small import. |
| None of them is | Stop. The struct itself costs. Look at the array in `Reaching` first, and report before building on. |

- **Two entry points in one module have not been tried.** They are the fifth text of experiment 5.
- A version is compiled when a frame first needs it. Switching AO on therefore costs at most one compile a material, and
  later switches cost none. The bundle key holds the pipeline, so a switch also encodes each main list once.
- The rest of this stage, and every later one, uses only `pipelineFor` and `litAt`, so they don't depend on the row.
- `result.programsCompiled` counts versions.

### Ambient occlusion
- **Passes:** `ao` (needs `depth`, `normal`; makes `ao_raw`) and `ao_blur` (needs `ao_raw`; makes `ao`). `main` reads `ao`.
  Both are full-screen fragment passes at half size, into `rg32float`: AO, and the linear depth it belongs to.
- **Method:** GTAO with 2 directions, 4 steps on each side, 16 depth reads. Directions turn in a 4×4 pattern. The blur is
  4×4 and drops texels whose depth differs by more than 2%, the tolerance of the pressure test's prototype.
- **In the main pass:** the four nearest texels, weighted by how well their depth matches the fragment's. If none does,
  the nearest in depth. The result multiplies the environment's diffuse part, and its highlight through Lagarde's
  estimate.
- **Bindings:** group 0 gains `ao` (7). It isn't pooled. It grows and doesn't shrink. A new texture re-encodes the prepass
  and main bundles once, through `viewGeneration_`.
- **`GpuView`** gains two fields and becomes 1,024 bytes:
  - `ao[4]`: radius, strength, on, and the turn for the sample (stage 5);
  - `aoSize[4]`: the width and height in use, and one over the texture's.
- **The automatic radius follows the scene's bounds.** With AO on and `ao.radius` 0, moving an object can therefore write
  the view too, as it can today through the sun's fit. Two renders that will be compared should set the radius.

| Setting or result | Default | Meaning |
|---|---|---|
| `ao.on` | false | |
| `ao.radius` | 0 | How far it looks, in scene units. 0 is 5% of the drawn scene's diagonal. |
| `ao.strength` | 1 | 0 to 1 |
| `result.aoRadius` | | The radius that was used |

- **Warning when it can't show:** "Ambient occlusion is on, but the environment light is too weak to show it. Raise the
  environment's brightness." Given when the environment's mean irradiance is under 10% of the direct light's on a surface
  that faces the brightest light.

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
- **Time:** AO adds at most 8 ms at 512² and 28 ms at 1024² on WARP. The prototype took 6.6 and 23 ms.

### Docs
- `docs/rendering.md`: AO, its radius, and the warning.
- `CLAUDE.md`, "Layout": `pipelines` in `render/pipeline/`, `ao` in `render/passes/`, and what the network compiler writes
  (`litAt`; the entry points come from `programs.cc`).
- The comments of `network/compile.h` and `world.h` (`RenderShader`), which say that a text defines `mainFragment`.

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
- **Tests** (all on WARP and the RTX 5050, the same numbers on both):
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
  - **AO is over the stage's budget** of 8 ms at 512² and 28 ms at 1024², by about 20%. But the whole frame is 2.4
    times as slow as stage 2b measured on the same program (45.3 against 18.85 ms), so the machine was in the slow
    state B2 also saw, and the budget came from the prototype's 6.6 and 23 ms, measured in the fast one. In
    proportion, AO adds 21–25% to the frame; it was not measured in the fast state.
  - The default frame plans the two AO passes away and runs today's main pass with the plain version.
  - **The owner accepted AO's cost as it is (2026-12-18),** on condition that it is timed on the hardware adapter
    before stage 3b. It was, below.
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
- **Pressure test:** this stage has no record of its own; the plan's "Pressure test" section (the last) covers every
  stage, this one included.

### Face ids
- **The attribute** is coredcc's role `face` (`GeometryRole::Face`, coredcc `c5b229e`): one float a vertex, a whole number
  from 0 to 16,777,215 (`kGeometryMaxFace`), or −1 for no face, which is also its fill. The number plus 1 is still exact
  as a float. Asking for it splits no vertices.
  - **This stage needs that pin.** It comes in a pull request of its own before this one.
- `RenderMesh` gains `faces`, empty or one a vertex, with the role's values. `complex_source.cc` fills it with the face's
  row, since every face already has its own vertices. A row above `kGeometryMaxFace` gives −1, with a warning.
  - That source writes a `RenderMesh` directly, not through coredcc's `GeometryBuffers`, which would refuse other values.
    So the source keeps to the range itself.
  - Nobody checks that a triangle's three vertices have the same number, `GeometryBuffers` neither. The source must get it
    right, and `extract_faces` tests it.
- A mesh without `faces` is drawn with −1 everywhere.
- **The prepass with faces** is a pass kind of its own, `PrepassFaces`, with a third vertex buffer and a fourth target,
  `face` (`r32uint`, the number plus 1, 0 for none). That is 20 of the 32 color bytes a sample.
  - It runs instead of `Prepass` when outlines are on or faces are asked for. The ordinary prepass is unchanged.
  - **Its depths must be the same bytes** (B3). It has an entry point of its own, because of the third buffer,
    and WGSL doesn't promise that two shaders with the same sums give the same last bits. If they differ, both prepasses
    use the entry point with faces, and the plain one binds a buffer of one −1 with a stride of 0. Data outputs then may
    change once in their last bits, and the PR says so.
  - A mesh's face buffer is uploaded in the first frame that needs it, and is kept.
- **From number to name:** coredcc offers no method for it, so the geometry source does:
  `GeometrySource::facePath(lib, block, number)`. For a complex it is the block's path and `.faces["<key>"]`, with the key
  from UberTopo's `.id` column through `id_key`.
  - The result looks up every face seen in the picture when it is made, because a number is good only for that version of
    the geometry. If that is too slow (B4), the result keeps the block's version with the numbers, and
    `faceAt` looks one up when asked. After an edit it then answers with an error: "The shape of 'Part' changed since this
    render. Render again."
- `settings.faces` (false), `settings.faceColorsPath`, `result.faceAt(x, y)` (the path, "" for none).

### Outlines, cavity, sharpening
- **`lines`** needs `depth`, `normal`, `id`; reads `face`; makes `factor`, `r16float`, full size. The tone map reads
  `factor` and multiplies the tone-mapped color by it, before the sRGB encode. The background stays untouched.
- **Outline:** a pixel is on a line when its right, lower or diagonal neighbour has another object or face, or is further
  away than the surface's own slope explains. The nearer surface takes the line, so lines don't double.
  - Between two faces that meet at less than `outline.smoothAngle`, the line fades, and is gone at half that angle.
- **Cavity:** the change of normal across `width` pixels, with the sign from the positions. No effect across a jump in
  depth.
- **`sharpen`** needs `display_soft` and makes `display` from it, with 5 taps, limited to the range of those taps. The tone
  map makes `display_soft` when sharpening is on, and `display` when it is off, as today.

| Setting | Default | Meaning |
|---|---|---|
| `outline.on` | false | |
| `outline.strength` | 0.85 | 1 is black |
| `outline.width` | 1 | Pixels at a height of 512, scaled with the picture |
| `outline.smoothAngle` | 0.35 | Radians, 20°. Faces that meet at less get a fainter line or none. |
| `cavity.on` | false | |
| `cavity.ridge`, `cavity.valley` | 0.5, 0.7 | 0 to 1: how much edges are lightened and darkened |
| `cavity.width` | 1 | Pixels at a height of 512 |
| `sharpen.on`, `sharpen.strength` | false, 0.5 | 0 to 1 |
| `toneMap` | "aces" | Gains "plain": exposure, a clip, sRGB |
| `lightsFrom` | "auto" | Gains "inspection" |

### Inspection lights and presets
- **Inspection lights:** an even environment of 0.5 and a light of 1.5 along the view, without shadows. They are relative
  units, so `exposure` applies and the camera's EV100 doesn't.
  - Start there, and raise the environment until the pocket of the design's 200 mm part reads clearly under AO. The final
    numbers and a picture go into the PR.
- **`settings.usePreset(name)`** sets the fields of the design's table and nothing else. An unknown name is an error that
  lists the two.
  - `inspect` turns on AO, outlines, cavity, faces and ids, the plain tone map and the inspection lights. The script still
    gives `idColorsPath`, since a preset can't guess a path.
  - `studio` turns on AO and light sharpening. It sets `accumulate` to 64 from stage 5 on.

### Tests
- `lines_outline`: on a stepped part, lines lie where rays in C++ find a change of face, object or depth, within 1 pixel,
  and nowhere else. A 0.1 mm step on a 200 mm part is found.
- `lines_smooth`: a cylinder of 64 facets has lines only at its rims and its silhouette.
- `lines_cavity`: 1 on flat areas, above 1 on a convex edge, below 1 on a concave one.
- `lines_sharpen`: no pixel leaves the range of its neighbours; a flat picture is unchanged.
- `extract_faces` (no GPU): for a box, an L-shaped solid and a solid with a face removed, the three vertices of every
  triangle have one number, it is in the role's range, and it is the row of the face that the triangle lies on.
- `scene_faces`: `faceAt` on each side of a box gives a path that resolves, and the six are different. After an edit that
  removes a face, the others keep their paths.
- `post_plain`: a red whose radiance is (0.8, 0.05, 0.05) comes back within 1 of 255.
- `scene_preset`: `inspect` sets exactly its fields; ids, depth and normals equal those without it.
- **Time:** `inspect` takes at most 50 ms at 512² on WARP, the median of 15 frames after the first, 3 cores, for the
  design's part and for 100 boxes.

### Docs
- `docs/rendering.md`: faces, outlines, cavity, sharpening and the two presets, with a picture's worth of advice on which
  to use when.
- `docs/color.md`: the plain tone map.
- `CLAUDE.md`, "Layout": `lines` and `sharpen` in `render/passes/`, and the face numbers in `render/extract/`.
- The comment at the top of `complex_source.cc`: what it writes into `faces`.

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
- **Tests** (all on WARP and the RTX 5050, the same numbers on both):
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
`forgedcc::compareRenders(before, after)` takes two results and returns a `RenderDifference`.

| Field | Meaning |
|---|---|
| `same` | No pixel of ids, faces, depth or normals changed |
| `changedPixels`, `left`, `top`, `right`, `bottom` | How many, and their bounds |
| `objects()`, `faces()` | What changed there, from either render |
| `shadedPixels` | Pixels where only the color changed, reported apart |
| `writePicture(path)` | The later picture in grey, changes in orange, color-only changes in blue |

- Ids and faces are compared by name, not by number. Depth has a relative tolerance of 1e-5, against the 3e-6 that another
  triangulation gave. Normals have 1e-3.
- Two cameras that differ are an error: "The two renders have different cameras. Set the second with useCameraOf(first)."
- Sheets are refused, as in stage 2b.
- It works on the CPU, on what the results hold, and names what is missing: "The first render has no depth. Set
  `depth = true`."
- **Tests:** one box moved among ten gives its bounds and only its name; the same document drawn twice is `same`; a face
  triangulated another way is `same`.
- **Docs:** `docs/rendering.md` gains "Comparing two renders"; `CLAUDE.md`'s line on `host/render/` gains `compare`.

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
  - **The limit it implies:** a move of less than 1/32 of a pixel isn't seen. For the design's part at 512 × 384, a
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
  - `scene_compare_tolerance`: the edge split is the same in all 9 views (three heights, 256 to 1024 wide), and
    prints the table above.
  - `scene_compare_small_move`: a move along the end face's normal of 1/8 of a footprint changes 99.9 to 100% of that
    face's pixels, and under 0.2% of the top's, which slides in its own plane. A move of 1/64 changes no pixel of the
    end face. This holds at 256 and 1024 wide in perspective and 512 wide orthographic.
  - `scene_compare_grazing`: a slab's top is seen at |cos θ| from 0.010 to 0.017 (under the 1/64 floor) and from 0.040
    to 0.066. The edge split is the same; a move of 1/8 of a footprint along its normal changes all of its pixels.
  - `scene_compare_edges`: made-up results, without a GPU.
    - An edge moved 1 pixel at the same depth is the same.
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

## Stage 4a: groups of casters
Every later shadow stands on this stage, so its rules are exact.

### Before the sun moves onto the groups
Two small experiments run first, on WARP and on hardware (B5 and B6 in "Before building"):
- **A bind group made from an equal layout is accepted.** "Equal" includes which stages see each entry, so `castLayout_`
  uses `kVertexFragment` for the objects, as the main layout does (`gpu/layouts.h`). If Dawn refuses, the cache makes a
  second bind group.
- **The sun's map drawn with `cast.slang` is byte for byte today's.** WGSL doesn't promise that for two shaders, even
  with the same sums. If it differs, the casters are drawn with today's vertex shader, `meshVertex`, through
  `castLayout_`:
  - The shader is then the same, so the positions are too. The map's matrix is the first field of `GpuView`, so the 64
    bytes go to the start of a buffer of that size, and the rest stays unused.
  - It also needs the normals' buffer bound. Everything else in this stage holds.

### What changes
- **Lists stay as they are** for the prepass and the main pass: one a material program, with today's bundles and counts.
- **The shadow pass leaves the lists.** `RenderCache` gains `castGroups()`, and only shadow passes use them.
  `PassKind::Shadow` goes.
- **A group ignores materials,** because every caster is drawn with the same depth-only program.

```cpp
enum class CastKind : int32_t { Sun, Cube };          /* two pipelines, so two bundles */
struct CastItem { uint32_t id; uint32_t slot; uint64_t mesh; };     /* id: RenderObject::id */
struct CastGroup {
  litestl::util::Vector<CastItem> items;              /* at most 16 */
  Bounds3d bounds;                                    /* world, worked out on every sync */
  uint64_t version = 0;
  uint64_t signature = 0;                             /* each item's slot, its mesh's generation and index count, and
                                                         the object buffer's generation */
  Bundle bundles[2];                                  /* by CastKind; each made when it is first drawn */
};
```

### A layout of its own
- `castLayout_`: group 0 is a 64-byte uniform, the map's matrix. Group 1 is the object buffer.
- The vertex shader is a new file, `cast.slang`. It reads positions only, so the normals' buffer isn't bound.
- Group 0 no longer holds the camera's view, the cubes or a stand-in for the sun's map, and the material values aren't
  bound. So **a new environment, a new AO texture or grown material values no longer touch a shadow bundle.** Today each
  of them encodes the shadow bundles again.
- The cache makes its object bind group with the main layout's group 2, and the shadow pass binds it as `castLayout_`'s
  group 1.

### Who is in a group
A caster is a visible object with triangles that isn't left out of shadows (stage 4b).

- **Grouping afresh:**
  1. An object whose longest side is over half the longest side of all casters' bounds gets a group of its own. Otherwise
     a floor would stretch its group over the whole scene.
  2. The others are sorted by the Morton code of their bounds' centre, 10 bits an axis over the casters' bounds, ties by
     id, and cut into runs of 16.
- **Between frames a group keeps its members, by id.** A slot can pass to another object within one frame, so it doesn't
  say who is in a group. Nothing is sorted when objects only move, and a group's items keep their order when the world's
  objects are reordered.
- **A new caster** joins the group with room whose bounds grow least in surface, if the longest side of the joined bounds
  is at most half that of all casters' bounds. Otherwise it starts a group.
  - So a floor added later gets a group of its own, and nothing joins it. An object far from the rest doesn't stretch
    their group either.
  - Simulated with boxes and a floor added one by one, in 7 scenes: fewer draws than without the limit in 6, and in 5
    than with a rule for large casters alone, which the pressure test suggested. It encoded at most 1.07 bundles an
    object. A floor added to a small group otherwise stayed there.
- **When members change,** and only then, a fresh grouping is worked out beside the current one. It takes over if the
  current one has more than twice as many groups plus one, or more than twice the summed surface of the groups' bounds.
  - A group that comes out with the same signature as an old one keeps that one's bundles.

### What each event encodes
| Event | Prepass and main bundles | Shadow bundles, for each kind in use |
|---|---|---|
| Nothing changed | 0 | 0 |
| An object moved, any distance | 0 | 0 |
| The camera turned or moved | 0 | 0 |
| A mesh edited in place, with the same number of indices | 0 | 0 |
| A mesh edited in place, with another number of indices | the lists that draw it | the groups that draw it |
| A mesh with new buffers | the lists that draw it | the groups that draw it |
| A mesh becomes empty, or stops being empty | as an object removed, or added | as an object removed, or added |
| An object given another mesh | its list | its group |
| Objects reordered, as reparenting can do | the lists whose order changed | 0 |
| The object buffer grew | all | all |
| The material values' buffer grew | all | 0 (today: all) |
| The environment, the AO texture or the cubes were made again | all | 0 (today, for the environment: all) |
| `shadowMapSize` changed | all | 0 (today: all) |
| Samples switched between 1 and 4 | main: all, the first time for each; prepass: 0 | 0 |
| An object added | its list | 1; or, if a fresh grouping takes over, every group with a new signature |
| An object removed or hidden | its list | 1, or 0 if its group is gone; or as above |
| One object removed and another added in one frame | the lists whose signature changed: none, if slot, mesh and place in the list are the same | the groups whose signature changed |
| An object left out of shadows, or put back | 0 | as removed, or as added |
| An object given another program | its old and its new list | 0 (today: both) |
| A program that was pending becomes ready | main: its list; prepass: 0 | 0 |
| A program is used again after its release | its list, because it gets a new id | 0 (today: its list) |

- "All" means the bundles that the frame draws. A list or group out of view is encoded when it is next drawn. So a moved
  object or camera can bring one into view that was never encoded.
- **A pending program doesn't change lists.** A list is keyed by the program's id, also while the fixed material stands in
  (`programs.cc`, `resolvePrograms`). Only the pipeline in its main bundle's key changes.
- **The bytes stay small:** a moved object writes 176 bytes. If the fit of the sun's map changes, the view is written too,
  since it holds the same matrix for the lookup, and the map's own 64 bytes. That is 992 + 64, against 992 + 992 today.
- `bundlesEncoded` counts shadow bundles, as today. In a scene with a shadowed sun, the first frame encodes one a group
  instead of one a list. No test checks that number now: the scene of `test_rules.cc` has no shadowed sun.
- New counts: `castGroups`, `castersDrawn` (objects times the maps that drew them), `shadowMaps`.
- **Moves make groups loose.** They stay correct, since the bounds are worked out each frame. They cull less until members
  change.

### What it does to the sun's map
- **The map holds the same bytes,** if B6 finds it so. It keeps the largest depth at each texel, which doesn't depend
  on the order of the draws. A group is left out only when its bounds are wholly outside one side of the map's box. The sun
  keeps a pipeline of its own with today's depth bias.
- **The sun's fit doesn't change,** except that objects left out of shadows no longer extend its depth.
- **It is culled more finely than now.** Today the map draws whole lists. That should help in large scenes of which the
  view shows a part. In a small scene with everything in view there are more bundles and the same draws, so it may be a
  little slower. The limit is the 3% of "Rules for every stage".

### Uniform records
Cube faces (4b) and samples (5) need many records that one bundle reads in turn.
- `UniformRecords` holds a CPU copy, a GPU buffer of all records, and the small buffer that the bundles read.
- `set(i, bytes)` writes record i only when its bytes changed. `copyTo(encoder, i)` copies it on the GPU before a pass. The
  copy is always recorded, also when nothing changed, because the small buffer holds whatever the last pass left there.
- The sun's map is its first user, with one record.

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

### Limits
- A single object is never split. A part made of one large mesh is drawn whole into every face it touches.
- Experiment 3 had its boxes in compact blocks already. Counted by the pressure test, Morton order draws 3% more with 101
  objects and 9% more with 1,025. Times weren't measured.
- **Moves loosen the groups.** 1,024 boxes moved by up to 5 units drew twice what a fresh grouping would. They regroup
  when a caster is added or removed.

### Docs
- `CLAUDE.md`, "Layout": `render/lights/cast_groups` and `render/pipeline/records`; the words on `cache.h`, which no longer
  holds the shadow's bundles in its lists.
- The comment at the top of `cache.h`, which states what makes a bundle stale: add the groups' rules.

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
  - **The view is 1,024 bytes, not 992** (`GpuView` grew in 3a). A move that changes the sun's fit writes
    176 + 1,024 + 64 = 1,264 bytes, against 176 + 2 × 1,024 before.
  - **"A program that was pending becomes ready" doesn't happen in a frame.** `render()` waits up to
    `pipelineWaitSeconds` for every pipeline before it draws, so no frame draws a program pending. `rules_cast` checks
    the row if it does happen, and otherwise prints that it didn't.
  - **"An object left out of shadows"** has no flag yet; stage 4b adds it, and the row with it.
  - **Groups are updated in place when no caster came or went:** the bounds, items and signatures change where they
    are, without the map from old signatures. The rules are the same, but the plan didn't say how to do it cheaply.
    At 1,000 boxes on the RTX 5050 this took the cache's cost for groups from 113 to 52 µs a frame.
  - **The first frame of a cache groups afresh** instead of joining the casters one by one.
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
    - Every frame is the same, byte for byte, as a new cache's, whose groups are made afresh. That covers the display,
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

### Which lights cast
- `PointLight` gains `shadowed`, false by default, so tests and worlds made by hand keep their pictures. The extractor
  sets it from `castShadows`, which is true by default.
- **So documents with point lights look different from this stage on.** The owner accepted that with the design. Saved
  files already carry `castShadows`, so a light that a user switched off stays off.
- The description of `castShadows` becomes "Whether things in its light cast shadows."
- **Leaving an object out:** an attachment `render.ObjectShadows` with `castShadows` (true), and the command
  `render.object.setCastShadows(object, castShadows)`. Both follow `slot.cc` and need only coredcc. The type is registered
  before the layouts and commands that could name it.
  - It counts for every light, the sun too. The object still receives shadows.

### The cubes
- One `depth32float` texture with 6 layers a casting light, seen as a cube array. Not pooled: it grows with the number of
  lights and doesn't shrink. Its face size is exactly `settings.pointShadowSize` (512; 128 to 2048).
- Bound in group 0 as `localShadows` (8), with a stand-in of one 1×1 cube. The comparison sampler is the sun's.
- The pass `local_shadows` draws 6 faces a light. Before each face it copies that face's 64-byte record, and then it
  executes the bundles of the groups in view. A face without groups is only cleared.
- The pipeline culls no triangles, as the sun's, and has no depth bias. B7 tests that on the GPU first. If
  surfaces shadow themselves, the pipeline gets a slope bias, and the pictures of experiment 4, made with −1.5, are the
  starting point.
- **Two documents with different `pointShadowSize` make the cubes again** on every switch between them, and encode the
  prepass's and main pass's bundles with them. Two documents with different environments do the same today.

### The fitted cube
For a light at p, and casters whose bounds have centre c and half diagonal r, with d = |c − p|:

- **If d > 1.5 r:** Z = (c − p) / d, X and Y across it, and k = 0.98 · √(d² − r²) / r, at most 1,000.
  - X = the cross product of a helper and Z, made unit, and Y = Z × X. The helper is the world's z, or its x when Z is
    within 26° of vertical, as in `shadow.cc`'s `lightFrame`. Without that, a light straight above has no X.
- **Otherwise:** X, Y, Z are the world's axes and k = 1.
- **The matrix** M has the rows k·X, k·Y, Z. The cube is drawn from M · (x − p) and looked up with the same.
  - M is linear, so points on one ray from the light stay on one ray, in the same order. The cube answers the same
    question, with its texels spent on the casters.
  - The casters' sphere fills 98% of the +Z face. A receiver outside that face is looked up in one where nothing is drawn,
    and is lit.
- **Depth** is near / m, where m is the largest component of |M · (x − p)|. There is no far plane.
  near = 1e-4 · (d + r). What is closer to the light than that casts no shadow.
- k is 1.10 at the switch, so texels change little in size there. Shadow edges can still move by a texel.

**The lookup,** for a surface point x with normal n and N texels a face:
1. m from M · (x − p), and the world's width of a texel there: w = 2 m / (N k).
2. Move the point: x' = x + 1.5 w n, and m' from M · (x' − p).
3. Compare near / m' · (1 + 1 / (N k)) with the cube in the direction M · (x' − p): 9 taps 2 m' / N apart, or 1 tap when
   accumulating.

### When the light's origin moves with each sample
Stage 6c draws a sized light's cube from another point p_s in each sample. The fit then works like this:
- **Every sample has its own fit.** X, Y, Z, k and near are worked out from p_s, with the same c and r for all samples.
  The sample's face records and its view record hold that one M, so a map is never read with another sample's matrix.
- **Fitted or not is decided for each sample.** A large light near the casters can have points on both sides of 1.5 r.
  Each sample is right by itself, so the average doesn't need them to agree.
- **The bias follows,** because w comes from the same M and N.
- **The texel grid turns from sample to sample.** That should help: errors at edges then average out instead of repeating.
- **Nothing is encoded.** The matrices are only in records. A repeated call has the same p_s, so it writes 0 bytes.
- **When the casters' bounds change,** every record of every casting light is written again: 6 × 64 bytes a light and
  sample, and the view's records. For one sized light and 64 samples that is 24 KB, and 64 views of 2,560 bytes.
- **Not tested.** Experiment 4 had a light that stood still. This is claim 6. B9 tries it, and `soft_fit` in 6c tests it.
  - If B9 fails, the light gets one fit for all samples. Z and k come from its centre and from a sphere of casters made
    larger by half the light's size. Only the origin and near then change from sample to sample.

### The GPU's records
```cpp
struct GpuLight {            /* 128 bytes, 16 of them */
  float position[4];         /* relative to the camera's origin; w: 0 point, 1 rectangle, 2 disc, 3 sphere */
  float radiance[4];         /* w: its cube, or -1 */
  float right[4];            /* half the light's width; a spot: its direction. w: the cosine of its inner cone */
  float up[4];               /* half the light's height; a sphere, also a spot's: x its radius. w: of the outer cone */
  float toShadow[3][4];      /* M's rows; w: near, 2 / (N k), 1 / (N k) */
  float shadowOrigin[4];     /* p or p_s, relative to the camera's origin */
};
```
- A light that isn't a spot has −1 and −2 as its cosines, so the cone never cuts it.
- `GpuView` becomes 2,560 bytes: 1,024 − 512 + 2,048. The struct is laid out whole now, so 6b and 6c don't change it.
- **The rules:** a moved object writes 176 bytes when the casters' bounds stay the same. Otherwise the sun's matrix, the
  view, and 6 × 64 bytes a casting light can be written too. A turned camera writes `sizeof(GpuView)`, as the test says.

### Settings and results
- `pointShadowSize`; `result.shadowedLights`.
- **Warning for coarse maps:** "The shadows of 'Lamp' are too coarse for small parts. Raise pointShadowSize to 2048, or
  move the light closer." Given when a texel is over 1/50 of the smallest drawn caster's longest side, for at most 3
  lights. *Provisional:* the limit.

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

### Docs
- `docs/rendering.md`: which lights cast, `pointShadowSize`, the warning, and that older scenes with point lights change.
- `CLAUDE.md`, "Layout": `render/lights/cube_shadow`, and `render.ObjectShadows` in the line on `kits/renderkit/`.
- `docs/tasklist.md`: the note that forgedcc draws only the sun's shadows, if it is still there.

### Outcome (2026-12-18)
Built on branch `renderer-4b`, on master 11be6c5.
- **Pressure test:** this stage has no record of its own; the plan's "Pressure test" section (the last) covers every
  stage, this one included. B7 settles claims 8 and 9 there.
- **The gate, B7** (the row of "Before building" that blocks 4b), on WARP and the RTX 5050:
  - **Without a rasterizer bias, surfaces lit at a grazing angle shadow themselves.** The normal offset and the half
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
  - **The spot's direction** has its place in `GpuLight.right`, for 6b; a point light stores −1 and −2 as its cones'
    cosines.
  - **The bias across scales:** every cube case gives the same counts in metres and in millimetres. The bias is a
    slope in depth, and depth is near / m, which has no unit.
  - **A light among the casters** gets the world's axes and k = 1. `cube_faces`, `cube_graze` and `cube_room` all
    have the light inside the casters' bounds, with no wrong point.
- **Tests,** all passing on WARP and the RTX 5050:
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
  - **WARP misses the plan's limits:** one light adds 21 ms, not at most 14, and 16 lights take 542 ms, not at most
    250. Timed apart, with the casters or the taps switched off, 16 lights at 100 boxes spend:
    - about 250 ms drawing the casters: 4,344 draws into 96 faces, 57 µs a draw. Experiment 3 drew 4,432 in 62 to
      65 ms. Neither the faces' size (128 or 512) nor the copies of the face records change it.
    - about 225 ms in the taps, against 141 to 152 ms in experiment 3 with one sample a pixel.
    - about 30 ms for 96 faces with nothing drawn.
  - The RTX 5050 stays far under the limits.
  - **The owner accepted WARP's cost as it is (2026-12-19).** Fewer draws a cube face could come later.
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

## Stage 5: accumulated frames

### The frame
- `settings.accumulate` is 1 to 4,096, by default 1. `result.samples` says how many were drawn.
- For each sample: copy the sample's view record, run the per-sample passes, then `average`. One submit a sample.
- **All records are written before the first submit.** The view's `UniformRecords` has one of 2,560 bytes a sample, so 64
  samples hold 160 KB.
- **Record 0 is always copied into the small view buffer,** also with N = 1 and unchanged bytes. After an accumulated call
  that buffer holds the last sample's view.
- `average` makes the running sum in `rgba32float`, with two textures that take turns. `average_lines` does the same for
  `factor` in `r32float`, when lines are on. The tone map then reads the sums over N.
- **How long targets live:** `TargetDesc` gains `carries`, for a target that keeps its content from sample to sample. It
  lives from the first per-sample pass to the last, or to the pass that reads it after them. A target made once before
  the samples and read in them lives to the last sample too. Data outputs are copied at the end of sample 0, so theirs
  ends with the last per-sample pass.
- With N = 1 the pass doesn't exist, and the frame is today's, byte for byte.
- **N > 1 draws the main pass with 1 sample a pixel,** whatever `samples` says. The descriptions of both settings say so.
- Data outputs are copied in sample 0 and are the same for any N. When AO or lines are on, the prepass runs in every
  sample.

### What moves
- **The picture:** the projection shifts by (R2(i) − ½) pixels, where R2 is a low-discrepancy sequence in two dimensions.
  Sample 0 doesn't move.
  - The sun's map is fitted once, to the camera without the shift. Otherwise every sample would refit it.
- **AO:** the pattern's turn follows the sample's number.
- **Lights without a size keep their maps** from sample 0.
- **`back_faces` runs in sample 0 only,** like the copies of the data outputs.
- The sequences live in `lights/samples`, depend only on the sample and the light's place in the list, and are tested
  without a GPU.

### Long calls
- The process waits for every 8th submit, so the GPU's queue stays short.
- A call that took over 10 s carries a warning that says what took the time and which setting to lower. *Provisional.*

### Tests
- `average_exact`: 7 samples, each also drawn alone with its shift, averaged in C++. The sums agree within 1e-5, relative.
- `average_one`: N = 1 is byte-identical to a render without the setting, also right after a call with N = 16.
- `average_rules`: a repeated call with N = 16 writes 0 bytes and encodes nothing. One moved object writes 176 bytes.
- `average_data`: ids, depth and normals equal those for N = 1.
- `average_edge`: a slanted black and white edge at N = 64 is within 0.03 of its true coverage.
- `average_again`: two processes give the same bytes.
- **Time:** 64 samples with one shadowed point light at 512² take at most 1.5 s on WARP. *Provisional:* a sum of the parts
  in experiment 3, which doesn't include the averaging.

### Docs
- `docs/rendering.md`: `accumulate`, what it replaces, and how long it takes.
- `CLAUDE.md`, "Layout": `average` in `render/passes/` and `render/lights/samples`.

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
- **The tests,** all passing on WARP and the RTX 5050:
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

### Members
| Member | Used by | Unit family | Default |
|---|---|---|---|
| `illuminance` | sun | Illuminance, lux | 100,000 |
| `luminousIntensity` | point; from 6b also spot, and area in candela | LuminousIntensity, cd | 1,000 |
| `luminance` | environment; from 6b also area in nits | Luminance, cd/m² | 5,000 |

- The three are separate, so changing the kind no longer turns lux into candela. The description of `kind` then says so.
- All have the range 0 to 1e12. `defaultIntensity` goes, since each member has a default of its own.

### Saved files
- `payloadVersion` becomes 2. The block goes on using `bag()`.
- **Reading version 1:** no field is named `intensity` any more, so `bag()` leaves it in `unread`. `deserialize` takes it
  from there, puts its value into the member for the light's kind, and drops the entry. The other two members keep their
  defaults.
  - This is done only when `in.version()` is below 2. An `intensity` in a newer file stays in `unread`.
- **An older forgedcc** that opens a version 2 file keeps the light as a placeholder. It doesn't draw it.
- A migrator isn't used. The block would have to move from `bag()` to `fields()` first, which changes how every light is
  stored.

### Scripts
- `lights["Sun"].intensity` keeps working, for reading and writing. It becomes a member without storage that reads and
  writes the member for the light's kind. It is `Private`, so the catalog and the window don't show it.
- Its accessor has a `save` that keeps all three stored values, so undo is exact even if the kind changed in between.
- **Watchers of one name must hear a write to the other.** A write by path tells the change bus only the member that was
  named (coredcc `api/resolve_write.cc`). So `kind`, `intensity` and the three new members get an update function that
  posts a change of the whole block. coredcc calls it after a write, an undo and a redo.
- `render.light.newObject` keeps its inputs. `RenderSettings.sunIntensity` and `environmentIntensity` are relative units
  for lights from the settings, and don't change.

### Tests
- `renderkit_light_v1`: the document saved in stage 1 loads with the right value in the right member for each of its
  lights, nothing in `unread`, and no issue in the report. Saved again and loaded, it is the same.
- `renderkit_light_alias`: read, write and undo through `intensity`, for each kind, and after a change of kind. A watcher
  on either name fires for a write to the other, and for its undo.
- `scene_lights_v1`: stage 1's document with geometry draws the same bytes as lights made by commands with the same
  values.
- The existing tests that use `intensity` by path stay as they are, as the proof for scripts. New tests use the new names.
  `test_renderkit.cc:487` reads the C++ member, which goes, so that line changes.

### Docs
- `docs/tasklist.md`: the open item that asks to split `render.Light.intensity` is done.
- `docs/rendering.md`: the units of each kind, and that `intensity` still works.
- `docs/plans/2026-12-03-c3-neutral-blocks.md`: one line at the block's description that points here.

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
  - **The three members carry units** (lux, candela, cd/m²) for a window to show. No window was looked at.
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
  - **Undo after a change of kind** is exact: above.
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

## Stage 6b: area, sphere and spot lights

### The block
| Member | Used by | Default | |
|---|---|---|---|
| `kind` | | | Gains `area` (3) and `spot` (4) |
| `brightnessIn` | area | candela | `candela` or `nits`: which of the two members counts |
| `shape` | area | rectangle | `rectangle` or `disc` |
| `width`, `height` | area | 1, 1 | Lengths. A disc uses `width` as its diameter. |
| `radius` | point, spot | 0 | A length. 0 is today's point. |
| `spotAngle`, `spotBlend` | spot | 0.8, 0.15 | The whole cone, an angle; its soft part, 0 to 1 |
| `angle` | sun | 0 | Its size in the sky, 0 to 0.17 radians (10°) |

- A version 2 file lacks these fields and gets their defaults. `payloadVersion` goes to 3, so that an older build doesn't
  draw a panel as something else.
- **Changing `brightnessIn` converts:** its setter writes the member that now counts, from the other one and the light's
  area in m². `save` keeps both stored values, so undo puts back the exact bytes.
- The area in m² needs the scene's length unit. *Provisional:* where the kit reads it from coredcc.
- A panel needs a size: "An area light needs a width above 0. Use a point light for a light without a size."

### The formula
- **The table:** `tools/fit_ltc/` is a small C++ program, built with the tests. It writes `render/data/ggx_area_64.bin`, 32
  KB, which is committed and embedded. A comment in `brdf.slang` says to run it again when the lobe changes.
- **Bound** in group 0 as `areaTable` (9), read with the existing sampler.
- **In the shader:** build the lobe's matrix from the four parameters, transform the polygon's corners, clip at the
  horizon, sum over the edges. The strength is F0 · A + B from `brdfLut`.
- **Diffuse light** is the formula's form factor times baseColor · (1 − metallic) · (1 − F), as in `directLight`. F is
  taken once, at the half vector between the view and the mean direction of the light, which is the sum over the clipped
  polygon's edges before its z is taken. Experiment 2 has its error.
- **Sides:** a rectangle has 4. A disc has 8 at roughness 0.3 and above, 16 from 0.1 to 0.3, and 24 below. Diffuse uses 8.
- **A sphere** is the disc of its outline seen from the point: centred r² / d towards the point from the sphere's centre,
  with the radius r · √(1 − r² / d²). A point inside the sphere is moved to its surface.
- **Radiance** from candela: I over the area for a panel, I / (π r²) for a sphere.
- A light without a size goes through today's code and gives today's bytes.
- **A spot** multiplies by a smooth step between two cosines. Its cube has Z along the spot, with k from the cone when that
  is tighter than the casters' fit. *Provisional.*

### Shadows in one frame
- The cube is drawn from the light's centre, and the formula's light is multiplied by the visibility.
- Where the surface faces away from the centre but the formula still gives light, no shadow is applied.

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

### Docs
- `docs/building.md`: when and how to run `tools/fit_ltc`.
- `docs/rendering.md`: area and spot lights, candela or nits.
- `CLAUDE.md`, "Layout": `render/data/`, `render/lights/area_table`, and `tools/fit_ltc` in the line on `tools/`.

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
  - **A disc has 24 sides below roughness 0.15,** not 0.1. With the switch at 0.1, a pixel on the rim of a sharp
    highlight changed by 5.9% of the highlight's brightest there; at 0.15 it changes by 1.8%. At 0.3, 1.2%.
  - **Diffuse light uses the highlight's sides,** 8, 16 or 24, because one loop over the edges does both.
  - **The polygon is cut at the surface's horizon** as well as at the lobe's own. At grazing views the fitted lobe reaches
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
  - **`area_small` judges the diffuse light.** The highlight of a 1 mm light differs from a point light's by 7 to 17% at
    roughness 0.9, since it is the fitted lobe's and not the exact one. That is within experiment 1's errors.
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

  - **16 shadowed rectangles take 243 ms on WARP; the limit is 400.** Nearly all of it is the shadows, which 16 point
    lights have too.
  - **This machine was about 2.3 times faster than on stage 4b's day,** when the same frame without lights took 46 ms and 16
    point lights 542. At that day's speed 16 rectangles would take about 550 ms, over the limit.
  - **The owner accepted WARP's time as it is (2026-12-19),** at either speed.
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

### The passes
- When N > 1 and a casting light has a size, the main pass uses another entry point, `separateFragment`, with four
  `rgba16float` targets: `radiance`, `formula`, `shadowed`, `unshadowed`. That is exactly 32 color bytes a sample.
- It has its own pipelines and its own pass kind, `MainSeparate`, so switching between one frame and an accumulated one
  doesn't throw bundles away.
- **Two passes sum them.** Four `rgba32float` sums are 64 color bytes a sample, and WebGPU allows 32. `average` also takes
  `formula`, and a new pass, `average_ratio`, takes `shadowed` and `unshadowed`. Each then writes 32. Their time is
  measured in B10.
- The tone map's input is radiance / N + formula / N · shadowed / unshadowed, for each color channel. Where `unshadowed` is
  0, the last factor is the share of visible samples, kept in `shadowed`'s fourth channel.

### What each sample adds, for a light and its point p_s
- v, from 0 to 1, is the visibility from the cube drawn at p_s, with one tap. D and S are the diffuse light and the
  highlight from p_s alone, with the whole light's power.
- Into `radiance`: the formula's diffuse light − D · (1 − v). This can be negative in one sample, so it isn't clamped
  there. The average is clamped at 0 once.
- Into `formula`: the formula's highlight. Into `shadowed`: S · v. Into `unshadowed`: S.
- **Where p_s lies:** spread evenly over the light's surface by a sequence, the same point for the whole picture. Sample 0
  uses the light's centre.
  - A rectangle: a point of its plane. A disc: the same two numbers, mapped by area.
  - A sphere: a point of its whole surface, with the area 4π r² and the cosine at that point, so a point on the far side
    adds nothing. About half the samples count at each surface. Its centre, in sample 0, counts as a disc of π r² that
    faces the surface.
- **Two limits, so that half floats hold.** D and S grow as 1 / d² close to p_s:
  - d² is at least A / N, the area of the light that one sample stands for. D is then at most N / π times the light's
    radiance. A surface closer to the light than that gets a slightly too light shadow, less so with more samples.
  - S is cut at 65,000 before it is multiplied by v, so `shadowed` is never above `unshadowed`.
  - B10 kept both.
- **All lights share the three targets.** The factor is then a ratio of sums over all lights. The pressure test's
  simulation found that good enough (experiment 2), and B10 tries it on the GPU. If it fails there, the fallback
  is the formula minus the blocked light for highlights of roughness 0.3 and above, and the ratio below. In the
  simulation that had about twice the ratio's error: 0.085 against 0.046 at 64 samples.
- **Sharp highlights stay noisy at the edge of a shadow,** with any ratio. At roughness 0.05 and 64 samples the worst error
  was 0.38 of the light.
- **The sun's angle:** each sample aims the sun's map at another point of its disc. Its shading stays that of the centre,
  which is why the angle stops at 10°.

### The cost, and a way to lower it
- The formula is the largest part. Only its average over the pixel's movement is needed, so the first 16 samples alone
  could work it out. From experiment 3, 64 samples with 16 panels at 1024² would then take about 20 s instead of 33 to 40.
- It isn't planned until this stage is measured, since it needs one more entry point.
- The result warns when lights with a size times samples is over 256, and says what to lower.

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
  - **The points are Halton's** (bases 2 and 3), not the R2 of the pixel's shift. In step with that shift, R2 gave an error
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
    It is the fitted lobe's at grazing angles, within stage 6b's tolerances. More samples don't lower it. The owner
    accepted this (2026-12-19).
  - **The worst single points are sharp reflections of a shadow's edge,** as the plan says: 0.59 of the light at roughness
    0.05, and 0.79 seen from low, against 0.38 in the simulation. From roughness 0.35 up the shadow is off by at most 0.09.
  - **The sun's penumbra** from 10% to 90% is 0.241 m wide at angle 0.17 and 0.113 to 0.116 at 0.08, against 0.234 and
    0.110 by geometry.
  - **Near a light:** without the limit on the distance, `soft_near`'s shadow is off by 0.0175 at 16 samples, and with it by
    0.006. At 16 samples 1 lit pixel of 826 beside the block is black; at 64 none is.
- **The leak of stage 6b,** on a top that faces away from the panel's centre, behind a wall that blocks all of it: one
  frame leaves the whole light there, 4 samples 22% of it on average and 53% at worst, 16 and 64 nothing.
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
- `settings.hdrPath` writes the linear radiance before exposure and tone map, as Radiance `.hdr`, with the `stb` that is
  already vendored. With scene lights, the result says which EV100 the values were exposed by.
- `settings.transparent` (false): the background is drawn with alpha 0. The main pass already writes 1 for surfaces, and
  MSAA or the average turns the alpha into coverage.
  - The PNG has straight alpha, so the color is divided by the coverage before the tone map.
  - The `.hdr` format has no alpha, so both together give a warning.
- **Tests:** a written file read back by `readHdrFile` is within the format's 1% of the radiance; a slanted edge's alpha is
  its coverage, within 1/4 with MSAA and 0.03 at N = 64; the opaque picture is unchanged.
- **Docs:** `docs/color.md` gains the `.hdr` output and straight alpha; `docs/rendering.md` the two settings; `CLAUDE.md`
  the words on `third_party/stb/`, which says "for PNG output only".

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
  - **The edge's alpha has `average_edge`'s two bounds** at 64 samples, 0.03 on average and 0.08 at worst. No sequence of
    64 points is within 0.03 in every pixel (stage 5).
  - **A warning counts the pixels cut at 65,000** in the `.hdr`. Negative values and NaN are written as 0, infinity as
    65,504.
- **Alpha on each path:**
  - **Coverage of 0:** where the 8-bit alpha would be 0, the color is 0 and nothing is divided.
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
- **The default frame's time** (100 boxes, 512², two copies of the old program and the new one in turns):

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
*Provisional as a whole. B11, below, replaced the 64 × 32 copy and the limit of 10 times the mean.*
- `settings.environmentShadows` (false; on in `studio`). It needs N > 1, and says so if N is 1.
- Each sample picks a direction with a chance in proportion to the environment's brightness, and draws a second map of the
  sun's kind along it, with `fitShadow`. The map is bound as `environmentShadow` (10).
- **Diffuse light,** as in 6c: the environment's irradiance minus the blocked light from that direction. AO then doesn't
  multiply the diffuse part, or it would count twice.
- **Highlights** keep the environment's split sum and AO's estimate.
- A few very bright texels make noise. The chance comes from a small copy of the picture, 64 × 32, and one direction's
  light is limited to 10 times the mean. The result says when that limit took away over 1% of the light.
- **Tests:** a block on a plane under an even sky against rays in C++, within 0.05 at N = 256; a sky with one bright spot
  matches a sun from there within 5%; a repeated call writes 0 bytes.
- **Docs:** `docs/rendering.md` gains `environmentShadows`. `docs/tasklist.md` marks C5's stages as done, with the cut
  view and scattering as what is left.

### B11: the experiment (2026-12-19)
A unit block on a floor, in C++ with exact rays, then the built stage on both adapters. Errors are shares of the open
floor's irradiance.
- **The method holds.** The blocked light's error, rms over the floor and the worst point at 256 samples:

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
- **The sequence is Halton (2, 3),** the light points'. Halton (5, 7) and Sobol are no better, each with or without a shift
  of its own.
  - R2 in step with the pixel's shift stalls: 0.0104 against 0.0041 at 1,024 samples under the even sky.
  - Sharing the light points' sequence can't bias the picture: the mean of the lights and the mean of the environment
    are added, never multiplied.
- **The nine harmonics' own error,** which the light has without the setting too, is up to 0.05 of the open floor's light
  under the spot and 0.017 under the gradient.
- **The map:** worst error at 256 samples without the harmonics' error, on the RTX 5050, with a floor of 8 m and of 40 m:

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
  - **Directions come from the picture itself,** not from a 64 × 32 copy. So there is no limit on one direction's light,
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
- **The default frame's time** (100 boxes, 512², two copies of the old program and the new one in turns):

  | | Rounds | Before | New against before | The old program's two copies apart |
  |---|---|---|---|---|
  | WARP | 36 | 19.83 ms | +0.20 ms (1.0%), standard error 0.12 | 0.06 ms |
  | RTX 5050 | 20 | 2.12 ms | +0.01 ms, standard error 0.02 | 0.01 ms |

  Neither is clearly more than chance. Both tables were measured before the specialization constant's id changed, which
  changes no other code.

- **The setting's time** (512², no lights with a size, the whole frame):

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

## What these stages leave ready
- **For the cut view:** `visible`, the pass list, the back faces' pass kind and named views. The clip is left to its plan.
- **For scattering:** `litAt`, which can give the diffuse light apart from the rest; the tail, which can add entry points;
  `prepass_depth`, kept when a pass uses it; and `id` for telling objects apart.
- **For passes from kits:** `PassDesc` with names, and the checks at startup. Not the registration, and not the field that
  says which of the design's three places a pass goes to. Both come together.
- **For overlays:** a call without the picture skips the main pass and the programs; `prepass_depth`; a pass can clear and
  own its target.
- **For the voxel field:** environment light stays in one function. Group 0 uses 8 sampled textures after stage 7, of the
  48 that both adapters offer.

## For forge-planner
- Nothing is needed for any stage. The role `face` is on coredcc's master (`c5b229e`), and 3b uses it once it is pinned.

## For ubertopo
- Nothing is needed. `facePath` uses `id_key` and the `.id` column, which are there at the pin.

## Claims to falsify
As they stand after the pressure test, whose section says what each verdict rests on. **Open** means that only an
experiment can tell, and names its row in "Before building".

1. Drawing the casters in other groups and another order gives the same depth map, and leaving out a group whose bounds
   are outside the map changes no texel. With `cast.slang` in place of today's shader, the bytes still stay the same (4a).
   **The last part is open:** B6.
2. Correctness never needs a fresh grouping, and an object that only moves never causes one (4a).
3. Every row of "What each event encodes" is right, also when two events fall in one frame (4a). Rewritten after the
   pressure test. `rules_cast` decides.
4. Dawn takes a bind group made with an equal layout from another pipeline layout, if both show each entry to the same
   stages (4a). **Open:** B5.
5. Groups of 16 in Morton order are nearly as good as the compact blocks of experiment 3 (4a). Counted, not timed.
6. The fitted cube works when the light's origin moves with each sample: each sample is right by itself, also across the
   limit of 1.5 r, and nothing but records is written (4b, 6c). **Held (B9, 2026-12-19):** `soft_fit`, `soft_rules`.
7. One set of three highlight targets is enough for several lights at once (6c). It held in a simulation, and **on the
   GPU (B10, 2026-12-19):** `soft_many`.
8. The fit holds up to k = 1,000 in floats: the relative positions, M, and the cube's depth. It held in a simulation, but
   for a few grazing points. **Held on the GPU (B7, 2026-12-18):** `cube_far`, at k = 1,000, has no wrong point on
   either adapter, in metres or millimetres.
9. 1.5 texels along the normal and half a texel of depth are enough, with the GPU's own rasterizer and no rasterizer bias,
   on both adapters, for cube faces, seams and grazing light. **Broke for grazing light (B7, 2026-12-18):** it is
   enough for faces and seams, but light under about 9° shadows its own surface. The cubes' pipeline has the
   fallback, a slope bias of −1.5, with which no deep point is wrong down to 0.36°.
10. A receiver outside the fitted +Z face is never wrongly lit, because no caster stands between it and the light (4b).
11. The mixed way for soft shadows is as good on the GPU, with half-float targets and the two limits, as in doubles (6c).
    **Held (B10, 2026-12-19)** for the shadows. At grazing views the formula's own error, which open lights have too, is
    larger than the shadow's.
12. Negative light in a half-float target and in its sum causes no trouble (6c). **Held (B10, 2026-12-19):** `soft_odd` finds
    no negative, infinite or undefined value in 442,368.
13. One of the first three rows in 3a's table applies. **Held (B2):** the second, a specialization constant, at +1% to
    +2.5% in the worst case.
14. Slang removes the code behind a compile-time `version`, and a module can hold several fragment entry points without
    slowing any of them (3a). **Held (B2):** the plain entry point's WGSL holds none of the full code.
15. The generated text changes only in 3a, because the entry points are in the tail that `programs.cc` appends.
16. Eight sampled textures in group 0 leave enough for C4b on both adapters.
17. `bag()` leaves a version 1 `intensity` in `unread` with its value, and dropping it there loses nothing (6a). By
    reading.
18. A `Private` member without storage can be read and written by path, is undone, and stays out of saved files (6a). Its
    update function reaches watchers of the other members. By reading.
19. An accessor's `save` makes the conversion between candela and nits undo to the same bytes (6b). **Held
    (2026-12-19):** `renderkit_light_area`. See stage 6b's outcome.
20. An older build keeps a light of a newer payload version as a placeholder and saves it unchanged (6a, 6b). By reading.
21. Looking up the paths of 10,000 faces takes at most 20 ms (3b). **Open:** B4.
22. The pool never hands out a texture that a kept bundle still draws from, nor one that still waits for its readback (1).
23. `planFrame`'s backward walk gives the right passes for every set of outputs and switches, including for a pass that
    only changes a target (1).
24. Hiding an object uploads nothing, now or when it is shown again (2b). Hidden objects stay in `world.objects`.
25. The back-face pass marks no pixel of a closed solid, also at thin wedges and T-junctions (2b). **Broken by B1 for
    T-junctions:** single pixels are marked at cracks, whatever the bias. Wedges and thin plates hold with the bias.
    No mark is *drawn* on a closed solid, by the 2×2 rule (stage 2b's outcome).
26. The prepass with faces gives the same ids, depths and normals as the one without (3b). **Open:** B3.
27. No stage slows the default frame on WARP by more than 3%. Measured in every pull request.
28. One submit a sample, with a wait every 8th, stays clear of Windows' limit on GPU jobs, also at 4096² (5). **Held
    (B8, 2026-12-19):** no error and no lost device on either adapter, with GPU jobs of up to 0.9 s, and the wait
    costs nothing measurable. See stage 5's outcome.

## Pressure test
2026-12-17, by a fresh agent, against draft 1 and the code at the pins. It compiled nothing and drew nothing: it read the
code and ran simulations in Python. I then checked each finding against the code. B1 to B10 are the
rows of "Before building".

### What survived
- **By reading or reasoning:** the pass list's walk (23), the pool and bundles (22), the cube's receivers outside the fit
  (10), reading old light blocks (17), the hidden `intensity` (18), undo of the unit conversion (19), placeholders (20),
  hiding (24), the sampled textures (16), and correctness without regrouping (2).
  - It left half of 20 open, whether an older build saves such a light unchanged. `lib/io/save.cc` writes a placeholder's
    payload and version back as they were read.
- **By simulation:** sharing the highlight targets between two lights (7), which it expected to break; floats up to
  k = 1,000 (8); and the draw counts in Morton order (5).
- **Both differences from the design:** the sums of the highlight-only ratio and of the fitted cube.

### What broke, and what changed

| | What was wrong in draft 1 | Now |
|---|---|---|
| 1 | An output could share its texture with a later target before it was copied | An output lives to the end of the frame |
| 1 | `picture = false` left group 0 without cubes, changed the lists' keys, and aged programs | "A call without the picture" |
| 1 | A pass couldn't say that it uses a target only in some frames, and two passes couldn't write `display` | `when` on each use; `display_soft` |
| 1 | 72 bytes a pixel, no limit on kept textures, one saved document for two tests that need different ones | 68, 256 MiB, two documents |
| 1 | The dump left out the host and the extractor | Two documents more |
| 2a | `useCameraOf` forgot the exposure; the id colors weren't defined, and obvious tables fail | Both fixed |
| 2b | The `lookAt` fix changed working scripts; the margin test couldn't pass; a sheet's behaviour was open; back faces had no count and went through the tone map | All four rewritten; back faces get a mask pass |
| 3a | No field for AO's used size; a specialization constant can't be a type parameter (15: 6c would have changed the generated text) | `aoSize`; two forms of `litAt`; entry points in a tail |
| 4a | Claim 3: one wrong row, seven missing ones, and too few bytes for a changed fit; groups knew slots, not objects; no rule for when a caster starts a group | Table, `CastItem` and rule rewritten |
| 4a, 3b | Byte-equal pictures rested on two shaders giving the same last bits | B3 and B6, each with a way out |
| 4b | Claim 9 cited pictures drawn with a bias that the plan doesn't have; a light straight above had no axes; the spot's direction had no place | Experiment 4's text corrected; rerun as B7; both defined |
| 5 | A single frame after an accumulated one would have used the last sample's view | Record 0 is always copied |
| 6b, 6c | No Fresnel term for diffuse light, no sampling of spheres, one averaging pass with twice the color bytes allowed | All three defined |

### Where I chose another way than the report
- **A pending program that becomes ready** encodes one main bundle, not two lists. The list is keyed by the program's id
  from the start (`programs.cc:94`).
- **New casters:** one rule, a limit on the joined bounds, in place of a flag for large casters. It also covers a small
  object far away, which the report left open, and came out better in 5 of 7 simulated scenes.
- **If `cast.slang` gives other bytes,** the casters use today's shader through the new layout. The report's ways out were
  `@invariant`, keeping the sun's old path, or a one-time change in pictures.
- **Back faces:** the report asked how they are counted and kept from the tone map. A mask after the prepass answers both,
  and needs no second pipeline for 4 samples.
- **The entry points:** the report showed that 6c would change the generated text a second time. The tail avoids that, so
  claim 15 stands after all.
- **The view's environment fields** needn't be copied from the last view when the environment is skipped.
  `EnvironmentLighting` keeps the values of its last `update()`.

### What I found while checking
- **The 5,312 draws of experiment 3 were miscounted.** The report couldn't reproduce them. The program counted 16 for a
  group of 5, and the right number is 4,432.
- **`useCameraOf` wouldn't have given the same bytes,** because the camera's matrix was worked out again from eye, target
  and up. The settings now keep the matrix.
- **Averaging lines as well** would have passed the 32 color bytes, so `factor` has a pass of its own.

### What still needs an experiment
- The ten rows of "Before building". They cover claims 1, 4, 6 to 9, 11 to 14, 21, 25, 26 and 28.
- Claim 3 is settled by `rules_cast`, and claim 27 by each pull request's times.
- **Stage 1 needs none of them.**
