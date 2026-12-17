# Building the renderer's pipeline

- **State:** draft 1, 2026-12-17, not pressure-tested. Nothing here is built.
- **Builds:** the approved design, [The renderer's pipeline](2026-12-17-renderer-pipeline.md) ("the design"), stages 1
  to 7 of its "Rough order". The cut view (8) and scattering (9) get plans of their own.
- **Read at:** forgedcc `3da3559`, coredcc `a1b0e39`, Dawn `0f88ff9`, Slang 2026.23.
- **Short on time?** Read "Differences from the approved design", "The stages at a glance" and "Claims to falsify".

## Differences from the approved design
The first two change how something is built. The coordinator is asking the owner about them. The plan is written as if
both are accepted.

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
- **If refused:** the matrix is the identity, and nothing else changes. The result then warns when a texel is larger
  than 1/100 of the drawn casters' size, and names the face size that would fix it, up to 2048.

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
- **Not tested:** several lights summed into the same three targets.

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
  - Draws fell from 9,696 to 5,312 with groups of 16, and to 2,187 with each object alone.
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
- **RTX 5050:** each of these passes took under 10 ms.

### 4. Shadow bias, the near plane and small parts
- **Method:** a cube map simulated on the CPU, with each texel stored as a float, against rays cast at the same
  points. 9,000 points a case. A point counts as deep when every ray within 3 texels agrees. Then pictures on WARP and
  the RTX 5050.
- **Cases:** a 20 mm part with a 0.3 mm rib and a 0.5 mm step, lit from 50 mm, 0.3 m and 2 m; the same part in
  millimetres; a 6 m room in metres and in millimetres; that room with the light 2 cm under the ceiling; the part on a
  table in that room.
- **One rule served all of them:** move the point along its normal by 1.5 texels, and compare with half a texel of
  relative depth bias. No deep point was wrong, with 1 or 9 taps, at 512². Without the normal offset up to 24% of them
  were.
- **Metres and millimetres gave the same numbers,** because every term is a share of the distance to the light.
- **A fixed relative bias is wrong.** 0.0005 was harmless in a room, and let light through a part that was 2 m away.
- **The near plane** was 1e-4 of the farthest caster's distance.
- **Small parts run out of texels,** see difference 2. Picture, plain on the left and fitted on the right, with the light
  at 60 mm, 0.3 m and 2 m:
  `c:/dev/artifacts/small-part-shadow-map-plain-and-fitted_forgedcc_forgedcc-1_2026-12-17.png`.

### 5. The cost of programs with everything off: open
- **The question:** every material program gets code for AO, local shadows and area lights. The design measured 11 to 27%
  slower frames on WARP at 512² with all of it switched off. Which way of making a plain version avoids that?
- **What is known:** nothing beyond the design's number.
- **What to measure,** when the owner allows building again. Stage 3a's table decides from it.
  - The four texts, with the same scene and the same picture: today's, one version with run-time switches, one with a
    specialization constant (`[vk::constant_id]`, which should become a WGSL `override`), and one where the switch is
    known at compile time.
  - The design's 8 cases at 512², 3 cores, the best and the median of 25 frames, with the four programs run in turns, at
    least 4 rounds. The pictures must be byte-identical.
