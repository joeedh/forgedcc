# Subsurface scattering

- **State:** draft 1, 2026-12-21. Not pressure-tested yet. Nothing is built.
- **What it is:** the implementation plan for item 9 of the renderer's pipeline, "Scattering". The high-level design
  ([the pipeline design](2026-12-17-renderer-pipeline.md), "Subsurface scattering") was approved by the owner on
  2026-12-17. This plan says how to build it on today's code, and what to measure first.
- **Short on time?** Read "What it gives", "Decisions this plan makes" and "Questions for the owner".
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

- **The distance for each channel is `subsurfaceRadius × subsurfaceScale`.** It is Burley's `d` for that channel: the
  profile is `R(r) = (e^(−r/d) + e^(−r/3d)) / (8π d r)`, whose integral over the plane is 1. So a radius of 1 and a
  scale of 5 cm make red light spread over a few centimetres. Blender's own mapping from radius to `d` may differ by a
  factor. This plan doesn't promise Blender's look, only the profile's.
- **Saved files:** a material or network saved before this reads the new members as their defaults, so it doesn't
  scatter. `render.Material` keeps entries it doesn't know (`unread`), and a node input a saved node lacks takes the
  type's default (coredcc `graph/flat.cc`, as the design found).
- **The fixed material** gets material values only when it scatters: two `float4` rows (weight, radius × scale, and one
  spare). Its object's `id.y` then points at them. A fixed material that doesn't scatter writes no row, so frames
  without scattering write the same bytes as now.

### The light that scatters
- **Only diffuse light scatters,** from every light: the sun, each local light, the environment, and their shadows. The
  highlight never does.
- **The share:** for a surface with weight `w`, the main pass draws `(1 − w)` of its diffuse light, and pass 1 writes
  the other `w`. The two add up to today's diffuse light, so a scattering material on an evenly lit plane looks the same
  as with `w = 0`, which is the design's first test.
- **The base color is applied before the blur** ("pre-scatter"). Pass 1 writes the diffuse light with its color in it,
  so color from one pixel bleeds into its neighbours. This is what the design's two targets allow. Applying the color
  after the blur keeps texture detail sharp but needs a third target with the base color (see "Questions for the
  owner").
- **Mixed surfaces:** a network that mixes Principled nodes sums each lobe's scattering light and its distances by the
  lobes' weights. A mix of a scattering and a plain lobe therefore scatters with the mixed weight.

### The two passes
- **`scatter_light`** draws the scattering objects again, with the main pass's view and depth buffer, depth compare
  Equal and no depth write. It writes two targets, multisampled when the main pass is:
  - `scatter_light`: rgb the scattering share of the diffuse light, a the weight `w`;
  - `scatter_shape`: rgb the distance `d` for each channel, a unused.
  Both are resolved to one sample. At an object's silhouette the resolve averages in zeros from the samples it doesn't
  cover, which is the right share for an edge pixel.
- **`scatter_blur`** runs at full size, after `scatter_light` and before `average`. For each pixel with `w > 0` it reads
  the prepass's depth, normal and id, and takes taps on a disc in the surface's tangent plane:
  - **Where the taps go:** radii drawn from the profile of the channel with the largest `d`, angles spread by a golden
    angle and turned by a per-pixel and per-sample rotation. Each tap's point on the tangent plane is projected to the
    screen.
  - **What a tap is worth:** for each channel, `R_c(r)` divided by the sampling density, so the three channels share one
    set of taps.
  - **Taps are rejected** when they land on another id, off screen, on a pixel with `w = 0`, or on a depth more than
    `2 d_max` from the tangent plane's. The accepted taps' weights are normalized per channel to sum to 1. So light is
    never created, and an evenly lit surface stays as it was wherever all taps land on it.
  - **Tap count:** 16 by default, a fixed setting of the pass until "Before building" says otherwise.
  - **Output:** added to `radiance` by additive blending (`radiance` is `rgba16float`, which WebGPU blends without an
    optional feature).
- **Where they sit in the frame:**

  | | Pass | Uses | Rate |
  |---|---|---|---|
  | after `main` | `scatter_light` | the main depth as a read-only attachment; makes `scatter_light`, `scatter_shape` (and their multisampled copies) | every sample |
  | then | `scatter_blur` | needs `scatter_light`, `scatter_shape`, `depth`, `normal`, `id`; changes `radiance` | every sample |
  | then | `average`, `combine`, the tone map | as now | as now |

- **The prepass runs** in every sample when scattering is on, since the blur reads its depth, normal and id.
- **The main pass's depth is kept** (`depth_main` or `depth_msaa` is stored) when `scatter_light` runs.

### Programs and pipelines
- **`litAt`'s second argument** becomes a small struct, `Shading { version, part }`, where `part` is the whole light,
  the four parts of soft shadows (today's `kSeparate`), or the scattering light. Every program's text changes once, so
  `kCompilerVersion` goes from 4 to 5 and programs compile again once.
- **`Surface`** gains `subsurface` and `scatterDistance`. **`Lit`** gains `scatter` (the share for pass 1) and `shape`
  (the weighted distances).
- **Whether the main pass leaves the share out** is a field of the view (`view.scatter.x`), not a specialization
  constant. So turning scattering on makes no new main pipelines. Only programs that scatter get new pipelines, for
  `scatter_light`.
- **A program scatters** when its network's Subsurface is linked, or its value is above 0. The network compiler says so
  in the shader it returns, and the text changes when that flips, so a raise from 0 compiles once. The fixed material's
  program always has `scatterFragment`.
- **`ProgramKey`** gains the pass the pipeline is for (main or scatter). A scatter pipeline has two color targets, depth
  Equal and no depth write.
- **Draw lists:** the cache keeps a second list for each program, of its objects that scatter. An object joins or
  leaves it when its weight crosses 0, which encodes that list's bundle again.

### Accumulation and soft shadows
- Each sample runs both passes. The tap rotation uses the sample's number, as AO's does, so the noise of 16 taps
  averages out over the samples.
- **With soft shadows** (stage 6c), the main pass splits a light with a size into its four parts. For a scattering
  surface, pass 1 writes `w` times that light's diffuse share as the sample sees it: lit from the sample's point, times
  the sample's visibility. Its mean over the samples is the light the formula's ratio would give, with some noise that
  the samples average. The main pass leaves the same share out of all four parts.
- **With shadows from the environment** (stage 7), pass 1 subtracts `w` times the blocked environment, as the main pass
  does for the rest.

### Settings and results
- `settings.scatter.on`, false by default. Nothing else at first.
- **Counts:** `result.scatterObjects`, the objects drawn by `scatter_light`. A script that turned scattering on and sees
  0 knows that no material scatters.
- **A warning** when scattering is on and a scattering material's largest distance is under half a pixel at its
  depth, since the blur then shows nothing there.
- **Presets:** neither `studio` nor `inspect` turns it on in this plan (see "Questions for the owner").
- **Data outputs** (ids, depth, normals, faces, positions) don't change. `radiance` and `radianceMean` include the
  scattered light.

### What it doesn't do
- **Thin parts and light from behind,** as the design says.
- **Light across a cut.** In the cut view, a cut face is filled with its own color and doesn't scatter. A scattering
  object's cut surface lies on the cut plane, so its blur stops there.
- **Objects hidden behind others,** and parts off screen: their light can't reach the visible surface, as with AO.
- **Taps on another object are rejected,** so two touching objects with the same material don't share their light.

## Stages
Each stage is its own PR, with its tests and an outcome in this plan.

1. **Materials, nodes and the split, without the passes.** The members and inputs, saved files, `Surface` and `Lit`,
   `Shading`, the compiler's version, the fixed material's rows, and the main pass leaving out the share when
   `view.scatter.x` is 1 (never yet). All 62 dump files byte for byte the same, and the script suites' pictures too.
   Programs compile again once.
2. **The passes.** `scatter_light`, `scatter_blur`, the settings, the counts, the warning, the extra lists. The tests in
   "Testing" on both adapters.
3. **The guide, a picture and the outcome.** `docs/rendering.md` ("Scattering"), a script test, and a before and after
   picture of a scattering material, pushed to the artifact viewer.

## Before building
Experiments, each with what it decides. B1 to B11 were the pipeline's.

| # | Experiment | Decides |
|---|---|---|
| B12 | The blur's cost at 512² and 1024², a full screen of scattering surface, 8, 16 and 32 taps, WARP and the RTX 5050 | the default tap count. Limit: a single frame at 512² on WARP at most 25% slower than with scattering off |
| B13 | A plane lit on one side of a sharp shadow edge: the blur against the profile integrated across the edge in C++, for 8 to 64 taps | how many taps keep the error under 2% of the lit side's value |
| B14 | A plane seen at 15°, 45° and 80° from its normal, evenly lit: the tangent-plane disc against a screen-space disc | that the tangent plane is needed, and that normalizing keeps the plane's light within 1% |
| B15 | Additive blending into `radiance` (`rgba16float`) on WARP | the output path. Fallback: `scatter_blur` writes a new target that the next pass reads in place of `radiance` |
| B16 | The pre-scatter color on a checker texture, against applying the color after the blur | the owner's answer to the first question, with pictures |

## Testing
On WARP and the hardware adapter, as every render test.

| Case | Expected |
|---|---|
| Scattering off, or on with no material that scatters | all 62 dump files byte for byte the same; the script suites' pictures the same |
| An evenly lit plane, `w = 1` | within 1% of `w = 0`, away from the plane's edges |
| A plane with a sharp shadow edge | the light across the edge follows the profile integrated in C++, per channel, within B13's tolerance |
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
- **Memory:** two `rgba16float` targets, and their multisampled copies with 4× MSAA: 8 bytes a pixel, 40 with MSAA.
- Nothing when scattering is off: no pass runs, no target exists, no program gains a pipeline.

## For forge-planner
- Nothing is needed. Length units exist for `subsurfaceScale` (`props/units.h`).

## For ubertopo
- Nothing is needed.

## Questions for the owner
1. **The base color before or after the blur?** Before (this plan) bleeds color between neighbouring pixels, so fine
   texture such as pores softens. After keeps texture sharp and costs one more target, about 8 bytes a pixel, only
   while scattering. B16 will show both. **Recommendation:** before, as the design planned, unless B16's pictures show
   the smearing clearly.
2. **Should `studio` turn scattering on?** It costs nothing when no material scatters, so `studio` pictures of today's
   documents wouldn't change. **Recommendation:** yes.
3. **Defaults:** Blender's radius (1.0, 0.2, 0.1) and scale 5 cm suit skin. **Recommendation:** keep them, so a material
   copied from Blender looks alike.

## Claims to falsify
For the pressure test.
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
