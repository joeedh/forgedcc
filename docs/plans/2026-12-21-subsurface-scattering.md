# Subsurface scattering

- **State:** draft 2, 2026-12-21, after a pressure test (last section). The owner answered its questions the same day
  ("Questions for the owner"). Nothing is built.
- This document plans the implementation of item 9 of the renderer's pipeline, "Scattering". The high-level design
  ([the pipeline design](2026-12-17-renderer-pipeline.md), "Subsurface scattering") was approved by the owner on
  2026-12-17. This plan says how to build it on today's code, and what to measure first.
- You can get the essentials from the sections "What it gives", "Decisions this plan makes" and "Questions for the owner".
- **Strategy:** coredcc `docs/plans/2026-12-01-dcc-host-integration-strategy.md`, §8.
- **Read at:** forgedcc `9dafba8`, UberTopo `0c1de7d`, coredcc `868c6cf`.

## What it gives
- Materials such as skin, wax, marble, jade, milk and soap look soft: light that enters the surface comes out a little
  further on, so shadow edges turn warm and soft, and small bumps lose their hard shading.
- A script turns it on with `settings.scatter.on = true` and gives a material a share that scatters:
  `render.Material`'s `subsurface` (0 to 1), or the Principled node's Subsurface input.
- Off by default. With it off, or with no material that scatters, every picture stays byte for byte as it is now.
- It costs only for the objects that scatter: one more draw of them, and one full-size blur pass.

## What the design already decided
These come from the approved design and aren't reopened here.
- **Method:** a blur of the diffuse light over the surface on screen, by a distance for each color channel, with
  Burley's diffusion profile (Christensen and Burley, 2015).
- **Two passes.** Pass 1 draws the scattering objects again into their own targets, multisampled like the main pass,
  keeping only pixels at the main pass's depth. Pass 2 blurs, rejects taps on another object's id, and adds the result
  to the radiance.
- **The main pass leaves out** the share of diffuse light that pass 2 adds, so nothing counts twice.
- **Drawing twice** costs only the objects that scatter. Extra outputs on the main pass would need a second pipeline
  for every material in the frame.
- **Materials:** Subsurface (0 to 1), Subsurface Radius (per channel) and Subsurface Scale (a length), as in Blender.
  The fixed material reads them from the material values buffer, so an object's record stays 176 bytes.
- **The network compiler** adds an entry point, `scatterFragment`, compiled only when a material's Subsurface is linked
  or above 0. The first raise above 0 costs a compile, and later value edits don't.
- **Accumulation** rotates the taps from sample to sample. Scattering happens before averaging.
- **Not covered:** light through thin parts, such as ears or leaves, and light from behind the visible surface.
- The pressure test of the design (its claim 6) found that pass 1 gets exactly the main pass's depths, on both
  adapters.

## Decisions this plan makes

### The material
- **Three new members** on `render.Material` and three inputs on the Principled node, with Blender's defaults:

  | Member | Kind | Default | Range |
  |---|---|---|---|
  | `subsurface` | factor | 0 | 0 to 1 |
  | `subsurfaceRadius` | three numbers, one per color channel | (1.0, 0.2, 0.1) | 0 and up |
  | `subsurfaceScale` | length | 0.05 m | 0 and up |

- The scattering uses Burley's profile, `R(r) = (e^(−r/d) + e^(−r/3d)) / (8π d r)`. Its integral over the plane is 1, and its
  mean radius is 2.5 d.
- **From the members to `d`:** `subsurfaceRadius × subsurfaceScale` is `ℓ` for each channel, and **`d = ℓ / 4π`**,
  whatever the base color (B17, 2026-12-21).
  - Draft 2 had `d = ℓ / s(A)`, with `s(A) = 1.9 − A + 3.5 (A − 0.8)²` (Christensen and Burley's fit). Against Cycles'
    Christensen-Burley that blurred about 12 times too wide, and no single factor fixed it, since Cycles' width doesn't
    change with the base color. `ℓ / 4π` matches Cycles within 0.4% of the edge's light in every channel, for a
    skin color and for white. Draft 1's `d = ℓ` was about 13 times too wide.
  - With Blender's defaults, `d` is 4.0, 0.80 and 0.40 mm for red, green and blue.
- **`d` is at least 1 µm a channel,** so a radius of 0 in one channel gives no NaN. A channel whose `d` is under half a
  pixel isn't blurred.
- **Lengths are stored in metres,** as a light's radius is (`kits/renderkit/src/light.cc`), and shown in the scene's
  units. The default is 0.05 m in a document in millimetres too.
- **Saved files:** a material or network saved before this reads the new members as their defaults, so it doesn't
  scatter. A member a file lacks keeps the default (coredcc `BlockReader::bag`, `block_io.cc`), and a node input a saved
  node lacks takes the type's default (coredcc `graph/flat.cc`).
- **A trap in `material.cc`:** `setValue` and `valueOf` send every name they don't know to `emissionStrength`. The new
  members get their own branches, and the last branch names `emissionStrength` too.
- **The fixed material** gets material values only when it scatters: one `float4` row, `d` for each channel and the
  weight in w (stage 1 needed no second row). Its object's `id.z` is 1 when it is there, and `id.y` points at them. A program that fails falls back to
  the fixed material, and then `id.z` is 0, so the fixed shader never reads a network's values as its own.
  - The rows go after every program's values in the buffer, so that adding one doesn't move other objects' `id.y`.
  - A fixed material that doesn't scatter writes no row, so frames without scattering write the same bytes as now.

### The light that scatters
- **Only diffuse light scatters,** from every light: the sun, each local light, the environment, and their shadows. The
  highlight never does.
- **The share:** for a surface with weight `w`, the main pass draws `(1 − w)` of its diffuse light, and pass 1 writes
  the other `w`. The two add up to today's diffuse light, so a scattering material on an evenly lit plane looks the same
  as with `w = 0`, which is the design's first test.
- **Today's sums stay as they are** when `w = 0`. The split subtracts `w` times the diffuse term from today's
  expression, rather than rewriting `(diffuse + specular) × radiance × NoL` as two products, which would change rounding.
- **The base color, before or after the blur: both are built** (owner, 2026-12-21), as `settings.scatter.colorAfter`.
  - Before ("pre-scatter"): pass 1 writes the diffuse light with its color in it, so color bleeds between neighbouring
    pixels and fine texture softens. Two targets.
  - After: pass 1 writes the light without the color and a third target with `w` times the base color; the blur's result
    is multiplied by the centre's color. Texture stays sharp. 8 more bytes a pixel (40 with MSAA), only when chosen.
  - B16 compares them, and the owner's default is picked from its pictures.
- **Mixed surfaces:** a network that mixes Principled nodes sums each lobe's scattering light, `Σ m w D`, and its
  distances weighted by the same share, `Σ m w d`, over `Σ m w` (`m` the lobe's mix weight). A 50/50 mix of a scattering
  and a plain lobe therefore scatters half the light, over the scattering lobe's own distances.

### The two passes
- **`scatter_light`** draws the scattering objects again, with the main pass's view and depth buffer, depth compare
  Equal and no depth write. It writes two targets, multisampled when the main pass is:
  - `scatter_light`: rgb the scattering share of the diffuse light, `w D`; a the weight `w`;
  - `scatter_shape`: rgb `w d` for each channel; a unused.
  Both are resolved to one sample. At a silhouette the resolve averages in zeros from the samples the object doesn't
  cover, so after the resolve each value is also times the coverage `c`: `a = c w`.
- **The blur works on `rgb / a`** (the light and the distances per unit of weight) and multiplies its result by the
  centre's `a`. An edge pixel covered half gets half the blurred light. Without this, a normalized blur gave such a pixel
  the full light, so silhouettes came out twice as bright, and four times with a transparent background.
- **`scatter_blur`** runs at full size, after `scatter_light` and before `average`. For each pixel with `w > 0` it reads
  the prepass's depth, normal and id, and takes taps on a disc in the surface's tangent plane:
  - **Where the taps go:** the taps are split among the three channels' profiles, a third each, and every tap is
    weighted for all three by the mix of the three densities. One set drawn from the widest channel alone left blue 5%
    wrong at a shadow edge however many samples were averaged.
  - **Radii** come from a table of stratified values of each profile's inverse distribution, in the shader's source,
    since the inverse has no closed form. Angles are spread by a golden angle and turned per pixel and per sample. Each
    tap's point on the tangent plane is projected to the screen.
  - **Taps are rejected** when they land on another id, off screen, on a pixel with `a = 0`, on a back face of the cut
    view (`back_mask`), or at a depth off the tangent plane by more than half the tap's own radius. A fixed limit such
    as `2 d_max` (10 cm with the defaults) let light leak between fingers of one object.
  - **Normalizing:** the accepted taps' weights are normalized per channel to sum to 1. So a pixel is never brighter than
    its brightest tap, and an evenly lit surface stays as it was. It doesn't keep energy near an object's edges: a lit
    spot on a small object sends out about 0.7 to 1.1 of its light, depending on where it is. The plan accepts this
    loss of energy, and the guide mentions it.
  - **Tap count (owner, 2026-12-22):** 24 taps in a single frame, 12 in each sample of an accumulated frame (B13).
  - **Full size on every adapter (owner, 2026-12-22):** no half-size blur. WARP pays about 40 ms a frame at 512², and
    only when something scatters; pictures stay the same on both adapters.
  - **Output:** added to `radiance` by additive blending (`radiance` is `rgba16float`, which WebGPU blends without an
    optional feature). Only rgb is written: with a transparent background, alpha is the coverage that the tone map
    divides by.
- **Where they sit in the frame:**

  | | Pass | Uses | Rate |
  |---|---|---|---|
  | after `main` | `scatter_light` | the main depth as a read-only attachment; makes `scatter_light`, `scatter_shape` (and their multisampled copies) | every sample |
  | then | `scatter_blur` | needs `scatter_light`, `scatter_shape`, `depth`, `normal`, `id`; changes `radiance` | every sample |
  | then | `average`, `combine`, the tone map | as now | as now |

- **The prepass runs** in every sample when scattering is on, since the blur reads its depth, normal and id.
- **The main pass's depth is kept** (`depth_main` or `depth_msaa` is stored) when `scatter_light` runs. The pass and its
  bundle encoder are made with `depthReadOnly`.
- **`FrameInfo.scatter`** is true only when scattering is on and something drawn scatters. Otherwise neither pass, nor
  its targets, exists.

### Programs and pipelines
- **`litAt`'s second argument** becomes a small struct of independent parts: the version (plain, full, sized),
  whether the soft shadows' four parts are kept apart, and whether this is the scattering light. A scattering light with
  soft shadows is then one combination, not a fifth version. Every program's text changes once, so `kCompilerVersion`
  goes from 4 to 5 and programs compile again once.
- **`Surface`** gains `subsurface` and `scatterDistance`. **`Lit`** gains `scatter` (the share for pass 1) and `shape`
  (the weighted distances).
- **Whether the main pass leaves the share out** is a field of the view (`view.scatter.x`), not a specialization
  constant. So turning scattering on makes no new main pipelines. Only programs that scatter get new pipelines, for
  `scatter_light`.
- **A program scatters** when its network's Subsurface is linked, or its value is above 0. The compiler sets `scatters`
  on the `RenderShader` it returns, and the text changes when that flips, so a raise from 0 compiles once. A program
  that doesn't scatter writes `w` as the literal 0, so its main pass costs nothing more. The fixed material's program
  always has the scattering entry points, and reads its rows only when `id.z` is 1.
- **Two entry points:** `scatterFragment`, and `scatterSeparateFragment` for frames with soft shadows. Each uses the
  same vertex shader as the program's main pass (`uvVertex` for a program with UV sets), so the depths match exactly.
- **`ProgramKey`** gains the pass the pipeline is for (main or scatter). A scatter pipeline has two color targets, depth
  Equal, no depth write and `depthReadOnly`.
- **New pass kinds** for the bundles, `Scatter` and `ScatterMsaa`, with `kPassKinds` raised. `lists.cc` binds the UV
  buffers for them as it does for the main kinds.
- **Draw lists:** the cache keeps a second list for each program, of its objects that scatter. An object joins or
  leaves it when its weight crosses 0, which encodes that list's bundle again.
- **When a program fails** or isn't ready, its objects draw with the fixed material (`mainPipelineFor`). Their scatter
  draw is skipped, since the fixed material drew all their light.

### Accumulation and soft shadows
- Each sample runs both passes. The tap rotation uses the sample's number, as AO's does, so the noise of 16 taps
  averages out over the samples.
- **With soft shadows** (stage 6c), the main pass's diffuse light from a soft light in one sample is the formula less
  what the sample finds blocked (`softLights`, `soft.slang`). Pass 1 writes `w` times exactly those terms, the negative
  one included, and the main pass leaves the same out. So where nothing is in the way the scattered light has no noise,
  as the main pass's has none. Draft 1 wrote the light from the sample's point times its visibility instead, which added
  noise where there was none, and a bias where that light's mean differs from the formula.
- **With shadows from the environment** (stage 7), pass 1 subtracts `w` times the blocked environment, as the main pass
  does for the rest.

### Settings and results
- `settings.scatter.on`, false by default, and `settings.scatter.colorAfter` (see "The light that scatters").
- **Counts:** `result.scatterObjects`, the objects drawn by `scatter_light`. A script that turned scattering on and sees
  0 knows that no material scatters.
- **A warning** when scattering is on and a scattering material's largest distance is under half a pixel at its
  depth, since the blur then shows nothing there.
- **Presets:** `studio` turns it on (owner, 2026-12-21); `inspect` doesn't.
- **Data outputs** (ids, depth, normals, faces, positions) don't change. `radiance` and `radianceMean` include the
  scattered light.

### What it doesn't do
- As the design says, it doesn't handle thin parts or light from behind.
- **Light across a cut.** In the cut view, a cut face is filled with its own color and doesn't scatter. A scattering
  object's cut surface lies on the cut plane, so its blur stops there.
- **Objects hidden behind others,** and parts off screen: their light can't reach the visible surface, as with AO.
- **Taps on another object are rejected,** so two touching objects with the same material don't share their light.

## Stages
Each stage is its own PR, with its tests and an outcome in this plan.

0. **Before stage 1:** save a material and a network from today's build as test files, and extend the dump's before
   and after hashes to AO, lights with a size, soft shadows, shadows from the environment and transparency. Stage 1
   rewrites exactly those paths, which the dump doesn't cover today.
   - **Done (2026-12-21, branch `scatter-stage0`).** `forgedcc_render_dump save-materials` wrote
     `tests/data/scene_materials_v1.coredcc` (`tests/render/materials_v1.h`): a material with every member set,
     emission included, and one whose network mixes two Principled nodes by a Value node, one fed by an RGB node.
     `scene_materials_v1` draws it against the same scene made by commands, with the default settings and with
     "studio", on both adapters.
   - The dump writes 104 files, 62 before: each effect with the fixed material and with the program, and the
     materials document with both settings. `tests/data/render_dump/<adapter>/sha256_before_scattering.txt` holds
     their hashes. Two runs on each adapter gave the same bytes, and the 58 files of `sha256.txt` still match (on
     hardware all but `scene_display.png`, as since stage 6a).
   - Stage 1 compares against those 104 files, not 62.
1. **Materials, nodes and the split, without the passes.** The members and inputs, saved files, `Surface` and `Lit`,
   `Shading`, the compiler's version, the fixed material's rows, and the main pass leaving out the share when
   `view.scatter.x` is 1 (never yet). All 62 dump files byte for byte the same, and the script suites' pictures too.
   Programs compile again once.
   - **Done (2026-12-22, branch `scatter-stage1`).** The three members on `render.Material` and the Principled node,
     `scatterDistanceOf` (`d = ℓ / 4π`, at least 1 µm) in C++ and Slang, `Shading` (the version and `separate`; the
     scattering part comes with stage 2's pass), `Surface.subsurface`, `scatterDistance` and `diffuseColor`, `Lit.scatter`
     and `shape`, the fixed material's row, `RenderShader::scatters`, and compiler version 5.
   - To split the light, the shader multiplies the diffuse color by `1 − w · view.scatter.x`. That factor is exactly 1
     when nothing scatters, so no sum's rounding changes.
   - **A Subsurface of 0 is the literal 0** in a network's text, and a refill whose Subsurface crosses 0 compiles
     again (`viewScatters`), since the structure hash alone doesn't see it.
   - **Checks:** all 104 dump files match `sha256_before_scattering.txt` on WARP and on the RTX 5050; the affected
     tests (127, about 2 minutes) and the script suites pass. `forgedcc_scatter_tests` (`scatter_members`,
     `scatter_compile`, `scatter_unchanged` on both adapters) covers the members, saved files, the compile rule, and
     pictures at Subsurface 0.5 the same as at 0.
   - **B18:** 100 boxes at 512² on WARP with every effect off, master's build and stage 1's in turns, five rounds of
     15 frames: medians 45.9 and 46.1 ms, 0.4% slower, under the 3% limit. The fixed material keeps its branch; no
     specialization constant.
2. **The passes.** `scatter_light`, `scatter_blur`, the settings, the counts, the warning, the extra lists. The tests in
   "Testing" on both adapters.
   - **Built (2026-12-22, branch `scatter-stage2`).** `render/passes/scatter.cc` and `shaders/scatter.slang`:
     - The pass `scatter_light` draws the scattering objects again from bundles of their own (`PassKind::Scatter` and
       `ScatterMsaa`), with depth read only and compared Equal.
     - It writes `scatter_light` (the light times `w`, and `w`) and `scatter_shape` (each channel's `d` in pixels,
       times `w`). With the base color after the blur it also writes `scatter_tint`.
     - `scatter_blur` adds the blur to `radiance`, rgb only. Each program that scatters gains four entry points
       (`scatterFragment` and its separate and tint versions).
     - `Surface.specularShare` is 0 in that pass, so highlights aren't counted twice.
     - Host side: `settings.scatter.on` and `colorAfter`, "studio" turning it on, `result.scatterObjects`, and the
       warning when a material's widest `d` is under half a pixel.
   - **Per-pixel radius offsets when accumulating.** With one offset for the whole picture in each sample, 16 samples
     integrated the profile's tail with 16 points. That left a smooth error of up to 8% near a shadow's edge, which no
     sample count shows as noise. Each pixel now shifts the sample's offset by a hash of its own, and the edge's worst
     error fell from 2.6% to 1.0% of the lit side. A single frame keeps the strata's midpoints.
   - **A program whose scatter pipeline isn't ready** draws with the fixed material, all its light in the main pass,
     rather than losing its scattered share (`mainPipelineFor`).
   - **Tests:** `test_scatter.cc` (`render_scatter_*`, ten cases on both adapters) and `drawn` in `test_scatter_split.cc`.
     Figures are on WARP; the RTX 5050's agree to 0.0002:

     | Case | Result |
     |---|---|
     | Off, or on with nothing that scatters | the same bytes; neither pass runs; all 104 dump files match `sha256_before_scattering.txt` on both adapters |
     | Evenly lit plane: `w` 1 and 0.5, color after, one sample, 16 samples, soft shadows, environment shadows | within 0.07% of unscattered |
     | Shadow edge against Burley's profile integrated in C++: `w` 1 and 0.5, one sample, 16 samples, soft shadows | worst column 1.5%, 0.7%, 1.5%, 1.0% and 0.8% of the lit side (limit 3%) |
     | Radii (d, 1 µm, 1 µm) | no NaN; green and blue unchanged to 0.07% |
     | Touching objects; one object folded, its slabs 5 `d` apart | no light crosses (0.07% and 0) |
     | Slanted edge, transparent, MSAA and 16 samples | partly covered pixels no brighter; alpha the same |
     | Data outputs | the same bytes |
     | Unchanged frame | no bundle encoded, nothing uploaded, the same picture |
     | A network against the fixed material with the same values | the same bytes, on both adapters |

   - No test covers a program that fails to compile. Its objects draw through the fixed material's pipeline, with
     `id.z` 0, as before this plan.
   - The stage 1 test `scatter_unchanged` now turns scattering off itself, since "studio" turns it on.
   - **B16** (`tests/render/experiment_b16.cc`, run by hand): a checkered sphere and a painted ellipsoid head, off,
     then the color blurred with the light, then the color after the blur. Red's `d` is 10 pixels.
     - With the color blurred, the blue squares turn purple, the pupils orange, and the texture shows the blur's noise.
     - With the color after the blur, the texture stays sharp and only the light softens.
     - Pictures: `scatter-b16-checker` and `scatter-b16-face` in the artifact viewer.
     - **`colorAfter` is on by default** (owner, 2026-12-22, from these pictures), as Blender's Texture Blur of 0 is.
3. **The guide, a picture and the outcome.** `docs/rendering.md` ("Scattering"), a script test, and a before and after
   picture of a scattering material, pushed to the artifact viewer.
   - **Built (2026-12-22, branch `scatter-stage3`).**
   - **The guide:** `docs/rendering.md` has a "Scattering" section, with rows in the settings, result and preset tables.
   - **The script test:** `tests/node/scatter.test.ts` is run by `forgedcc_smoke`. A block of wax sits half in a
     block's shadow.
     - With `scatter.on`, the light 2 to 6 pixels into the shadow rises from 165 to 229 (the lit side is 547), and
       both passes run.
     - With Subsurface 0 the passes don't run and `scatterObjects` is 0.
     - A tiny Subsurface Scale gives the warning, and "studio" turns scattering on.
   - **The picture:** `scatter-before-after` in the artifact viewer, from a third sheet of
     `experiment_b16.cc`. A painted head is lit hard from the side, 64 samples, off and then on.
   - **Cost:** `forgedcc_render_times --scatter` gives 100 boxes a scattering material. Unchanged frames, medians of
     15:
     - RTX 5050 at 1024²: 18–23 ms off and 21–22 ms on, within the runs' noise.
     - WARP at 512²: 46 ms off and 154 ms on. B12 estimated 72–78 ms for the blur alone, plus the second draw.
   - **The plan is done.**

## Before building
Experiments, each with what it decides. B1 to B11 were the pipeline's.

| # | Experiment | Decides |
|---|---|---|
| B12 | The cost at 512² and 1024², a full screen of scattering surface, 8, 16 and 32 taps, WARP and the RTX 5050 | the default tap count. Limits: 20 ms more on WARP at 512², 2 ms more on the RTX 5050 at 1024². The pressure test estimated about 20 ms on WARP from AO's cost. Fallback if over: the blur at half size, upsampled by depth as AO is |
| B13 | A plane lit on one side of a sharp shadow edge: the blur against the profile integrated across the edge in C++, for 8 to 64 taps, single frames and 64 samples | the tap count with B12. Targets: under 2% with 64 samples; the single frame's error reported, not limited |
| B17 | A sphere and a slab with Blender's default subsurface, rendered by Cycles (Christensen-Burley) and by this renderer | the mapping from radius to `d` |
| B18 | The fixed material's main pass with the new branch and read, every effect off, on WARP | that the fixed material stays within 3% of today's time; else the branch moves into a specialization constant |
| B14 | A plane seen at 15°, 45° and 80° from its normal, evenly lit: the tangent-plane disc against a screen-space disc | that the tangent plane is needed, and that normalizing keeps the plane's light within 1% |
| B15 | Additive blending into `radiance` (`rgba16float`) on WARP | the output path. Fallback: `scatter_blur` writes a new target that the next pass reads in place of `radiance` |
| B16 | Both color modes on a checker texture and a textured face-like shape, pushed to the artifact viewer | the default of `colorAfter`, picked from the pictures |

### Outcomes (2026-12-21)
- **The owner's choices (2026-12-22):** the recommendations below. 24 taps in one frame and 12 a sample when
  accumulating, and the blur at full size on every adapter, WARP over its limit included.
- **B18 ran with stage 1,** since the branch and read it times are stage 1's code: 0.4% slower, under 3% (stage 1's
  outcome).
B12 to B15 ran on a prototype of the blur, `tests/render/experiment_scatter.cc` (`forgedcc_experiment_scatter`, run by
hand), on planes made on the CPU, without the renderer. B17 ran in Blender 5.3. B18 ran with stage 1 and B16 with stage 2.
- **B17, the mapping:** `d = ℓ / 4π`, with no base color term (above).
  - Setup: a slab with a shadow edge from a sun of angle 0, Cycles on the CPU, 1024 samples, Christensen-Burley,
    Blender's defaults, base colors (0.8, 0.5, 0.4) and (0.9, 0.9, 0.9).
  - Fitted `d / ℓ` is 0.0789 ± 0.0002 in all six cases; 1/4π is 0.0796. The edge's largest error is 0.4% of the lit
    level with `ℓ / 4π`, and 23 to 30% with draft 2's mapping.
  - Pictures: `b17-edge-profiles` and `b17-render-*` in the artifact viewer. Scripts are not kept in the repository.
  - **The defaults stay Blender's** (the owner's third answer): with this mapping they look like Blender's.
- **B13, taps and accuracy:** the edge on a plane facing the camera, red `d` 30 pixels (a close-up), against the step's
  exact response. Profile error is the rows' mean against the reference; noise is the pixels' RMS error.

  | Taps | One frame: profile error, % (r, g, b) | One frame: noise, % | 64 samples: profile error, % | 64 samples: noise, % |
  |---|---|---|---|---|
  | 12 | 3.2, 1.8, 3.1 | 15, 8, 8 | 0.5, 0.4, 0.8 | 0.8, 0.7, 0.9 |
  | 24 | 1.6, 0.8, 0.9 | 9, 6, 4 | 0.2, 0.2, 0.4 | 0.5, 0.4, 0.4 |
  | 36 | 1.3, 0.5, 0.4 | 6, 3, 4 | 0.1, 0.1, 0.2 | 0.3, 0.2, 0.3 |
  | 63 | 0.6, 0.2, 0.4 | 3, 2, 2 | 0.1, 0.1, 0.1 | 0.2, 0.1, 0.2 |

  - The target (under 2% with 64 samples) holds from 12 taps.
  - An image 256 pixels wide showed red 2.3% off at any tap count: red's taps fell off its sides, which normalizing
    turns into a bias. The same happens near the picture's edges in the renderer, and is accepted.
- **B14, the tangent plane:** needed. With 36 taps and 64 samples, the edge's error on the tangent plane is at most
  0.25% at 15°, 45° and 80°. With a disc on the screen it is 0.6%, 4.9% and 23%. An evenly lit plane changes by 0.05%.
- **B15, blending:** additive blending into `rgba16float`, with alpha masked out, gave the base plus the blur exactly,
  with alpha unchanged, on WARP and on the RTX 5050. No fallback is needed.
- **B12, the blur's cost:** a full screen of scattering surface. "Close-up" is red `d` 30 pixels, "head" is 8 pixels
  (0.5 mm a pixel). Times are the best of 5 rounds of 10 passes, on a quiet machine.

  | | 12 taps | 24 taps | 36 taps | 63 taps | Nothing scatters |
  |---|---|---|---|---|---|
  | RTX 5050, 1024², close-up | 0.97 ms | 1.84 ms | 2.78 ms | 4.82 ms | 0.04 ms |
  | RTX 5050, 1024², head | 0.53 ms | 1.30 ms | 1.97 ms | 2.75 ms | |
  | WARP, 512², close-up | 40 ms | 78 ms | 113 ms | 192 ms | 1.4 ms |
  | WARP, 512², head | 38 ms | 72 ms | 107 ms | 183 ms | |
  | WARP, 256² (the half-size fallback), close-up | 14 ms | 26 ms | | | 0.8 ms |

  - The cost grows with the taps, about 3 ms a tap on WARP at 512², and hardly with the width.
  - On the RTX 5050, 12 to 24 taps fit the 2 ms limit before pass 1, which is not yet measured.
  - On WARP even 12 taps take twice the 20 ms limit. The half-size blur (14 ms) fits before pass 1 and the upsampling.
  - **`discard` is slow on WARP:** a pass whose pixels all discarded at once took 38 ms, as if each ran on through the
    loop. Returning 0 instead (the blend adds nothing) took 1.4 ms. `scatter_blur` returns rather than discards.

## Testing
On WARP and the hardware adapter, as every render test.

| Case | Expected |
|---|---|
| Scattering off, or on with no material that scatters | all 62 dump files byte for byte the same; the script suites' pictures the same |
| An evenly lit plane, `w = 1` | within 1% of `w = 0`, away from the plane's edges |
| A plane with a sharp shadow edge | the light across the edge follows the profile integrated in C++, per channel, within B13's tolerance |
| A scattering sphere's silhouette, 4× MSAA and transparent | the rim is no brighter than with `w = 0` |
| Subsurface Radius (1, 0, 0) | no NaN; green and blue unblurred |
| A program that fails | its objects draw as the fixed material, unscattered, with no light added twice |
| One object folded over itself (two slabs of one object 2 cm apart) | no light passes from one slab to the other |
| Two touching boxes, one scattering and lit, one dark | the dark box gains no light |
| A material at `w = 0.5` | halfway: the main pass's share plus the blurred share equals the diffuse light on a flat lit region |
| Accumulation, N = 16 | the average equals the mean of each sample's radiance, as stage 5's test checks |
| Soft shadows and environment shadows on | no light counted twice: an evenly lit scattering plane matches the non-scattering one, within the accumulation's noise |
| A saved material and a saved network from before | read with `subsurface` 0; draw as before |
| A network with Subsurface linked | its program has `scatterFragment`; a value edit compiles nothing |
| A raise of Subsurface from 0 | one compile; the next raise none |
| Data outputs with scattering on | byte for byte the same as off |
| An unchanged frame with scattering on | writes 0 bytes and encodes no bundle |

## Cost
- **Pass 1:** one more draw of the scattering objects, depth Equal, so each pixel shades once more where they show.
- **Pass 2:** 16 taps a pixel where `w > 0`, each reading three textures. B12 measures it.
- **Memory:** two `rgba16float` targets, 16 bytes a pixel, and 80 with their multisampled copies under 4× MSAA, only
  while scattering.
- Nothing when scattering is off: no pass runs, no target exists, no program gains a pipeline.

## For forge-planner
- Nothing is needed. Length units exist for `subsurfaceScale` (`props/units.h`).

## For ubertopo
- Nothing is needed.

## Questions for the owner
Answered by the owner, 2026-12-21:
1. **The base color before or after the blur?** "Do both and compare, then pick one for the default." Both are built
   (`settings.scatter.colorAfter`), and B16's pictures decide the default.
2. **Should `studio` turn scattering on?** Yes. It costs nothing when no material scatters (`FrameInfo.scatter`), so
   `studio` pictures of today's documents don't change.
3. **Defaults:** Blender's radius (1.0, 0.2, 0.1) and scale 5 cm, if B17 shows they look reasonably like Blender's with
   the chosen mapping. If they don't, B17 proposes others.

## Claims to falsify
Draft 1's, as the pressure test took them (its results are in the last section).
1. Adding the members and inputs leaves every saved document readable, and they draw as before.
2. With scattering off, nothing in a frame changes: no pass, no target, no pipeline, the same bytes.
3. The main pass's share plus the blurred share equals today's diffuse light on an evenly lit plane.
4. Pass 1 gets exactly the main pass's depths with depth Equal, at 1 and 4 samples (the design's claim 6).
5. Normalizing the accepted taps' weights never adds light, and keeps an evenly lit plane's light.
6. One set of taps drawn from the largest `d` serves all three channels well enough.
7. The tangent-plane disc projected to the screen behaves at grazing angles.
8. Rejecting taps by id and depth stops light leaking between objects and across depth jumps on one object.
9. Additive blending into `radiance` works on both adapters without optional features.
10. Keeping whether the main pass leaves the share out in the view, not in a constant, costs little on WARP.
11. With soft shadows, pass 1's per-sample light averages to the right value, with nothing counted twice.
12. 16 taps, rotated per sample, are enough for one frame and smooth with accumulation.
13. A Mix Shader of a scattering and a plain lobe scatters with the mixed weight and distances.
14. The cost stays within B12's limit.
15. Data outputs and the rules (0 bytes for an unchanged frame, 176 bytes for a move) still hold.

## Pressure test
By a fresh agent (Opus), 2026-12-21, on draft 1 (`a325ac6`). It read the code and ran numerical experiments on the CPU
(scripts in the session's scratchpad); nothing ran on the GPU. Results for draft 1's claims:

| # | Claim | Result |
|---|---|---|
| 1 | Saved documents stay readable | survived; found the `material.cc` trap, and that no saved material or network exists as a test file |
| 2 | Scattering off changes nothing | survived in principle; the dump doesn't cover the paths stage 1 rewrites |
| 3 | The two shares add up to today's diffuse light | survived for one frame away from silhouettes; **broke** at MSAA edges and with soft shadows |
| 4 | Pass 1 gets the main pass's depths | survived, given the same vertex shader, `depthReadOnly`, and no scatter draw for a program that fell back |
| 5 | Normalizing never adds light | half **broke:** no pixel brighter than its taps, but a lit spot near an edge sends out 0.64 to 1.14 of its light |
| 6 | One set of taps serves all three channels | **broke:** blue 16.6% off in one frame at 16 taps, and 4.8% after 192 samples |
| 7 | The tangent-plane disc at grazing angles | survived for flat surfaces; B14 should include a sphere |
| 8 | Rejection by id and depth stops leaks | **broke** for one object folded over itself, with a limit of `2 d_max` |
| 9 | Additive blending into `radiance` | survived; alpha must not be written |
| 10 | The flag in the view costs little on WARP | not tested; likely for networks, to measure for the fixed material |
| 11 | Soft shadows average right | **broke:** pass 1 added back another quantity than the main pass left out |
| 12 | 16 taps are enough | **broke,** as 6 |
| 13 | A Mix Shader scatters with the mixed weight and distances | ambiguous; **broke** under one reading |
| 14 | The cost within B12's limit | likely **broke** (estimated about 20 ms on WARP at 512², not measured) |
| 15 | Data outputs and the rules hold | survived; the fixed rows must follow every program's values |
| — | Burley's normalization | survived: the integral is 1, the mean radius 2.5 d |
| — | Radius × scale as `d` looks like Blender | **broke:** too wide by 1.1 to 3× against Christensen and Burley's own rule, and about 12.6× against the tester's reading of Cycles' source |
| — | Draft 1's memory figures | **broke:** 16 and 80 bytes a pixel, not 8 and 40 |
| — | A radius of 0 in one channel | **broke:** NaN |

**What changed in draft 2:** coverage and weight carried through the resolve and the blur; soft shadows scatter the main
pass's own terms; independent parts in place of one `part`; `d` from the mean free path and B17 to check it against
Cycles; taps split among the channels from a stratified table; rejection by the tap's own radius and the back faces; the
fixed material's flag in `id.z`, and the fallback rules; the scatter entry points, pass kinds and lists spelled out;
`FrameInfo.scatter`; realistic limits in B12 with a half-size fallback, and B18 for the fixed material's cost; stage 0
for test files and wider hashes; the memory and the `material.cc` trap. Scenario F, a document in millimetres, doesn't
apply: lengths are stored in metres.

**Still unproven:** every cost (B12, B18), the mapping (B17), and the claims about sampling, which were computed on the
CPU, not drawn.
