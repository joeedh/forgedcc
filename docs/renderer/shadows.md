# Shadows

## Which things cast
- A point light casts when the block's `castShadows` is on. A `PointLight` made by hand is unshadowed by default.
- The attachment `render.ObjectShadows` leaves an object out of every light's shadows. It still receives them.

## Groups of casters
Shadow maps draw groups of up to 16 objects, ignoring materials. The grouping rules are at the top of
`lights/cast_groups.h`, and what makes a group's bundle stale at the top of `cache.h`.
- The casters have a layout of their own (`cast.slang`: the map's matrix and the object buffer), so a new environment,
  AO texture, material values or map size touches no shadow bundle.
- A moved object or a turned camera encodes nothing. Moves loosen the groups until a caster is added or removed.
- A cube face that sees only some of a group's members draws those alone
  ([plan](../plans/2026-12-22-cube-shadow-speed.md)).
- A single object is never split.

## What each event encodes
`test_rules_cast.cc` checks every row, with a shadowed sun, 40 objects and two programs. A count that is too low fails
too.

| Event | Prepass and main bundles | Shadow bundles, for each kind in use |
|---|---|---|
| Nothing changed | 0 | 0 |
| An object moved, any distance | 0 | 0 |
| The camera turned or moved | 0 | 0 |
| A mesh edited in place, with the same number of indices | 0 | 0 |
| A mesh edited in place, with another number of indices | the lists that draw it | the groups that draw it |
| A mesh that moved to another range or page | the lists that draw it | the groups that draw it |
| A mesh becomes empty, or stops being empty | as an object removed, or added | as an object removed, or added |
| An object given another mesh | its list | its group |
| Objects reordered, as reparenting can do | the lists whose order changed | 0 |
| The object buffer grew | all | all |
| The material values' buffer grew | all | 0 |
| The environment, the AO texture or the cubes were made again | all | 0 |
| `shadowMapSize` changed | all | 0 |
| Samples switched between 1 and 4 | main: all, the first time for each; prepass: 0 | 0 |
| An object added | its list | 1; or, if a fresh grouping takes over, every group with a new signature |
| An object removed or hidden | its list | 1, or 0 if its group is gone; or as above |
| One object removed and another added in one frame | the lists whose signature changed: none, if slot, mesh and place in the list are the same | the groups whose signature changed |
| An object left out of shadows, or put back | 0 | as removed, or as added |
| An object given another program | its old and its new list | 0 |
| A part given another program | its old and its new list | 0 |
| A part given other values of its material | 0 | 0 |
| The border between two parts moves | the lists that draw those parts | 0 |
| A part loses its last triangle, or gets its first | its list, and that of the part it traded them with | 0 |
| An object given a material for each part, or one for all of it again | the lists it leaves and the ones it joins | 0 |
| A program that was pending becomes ready | main: its list; prepass: 0 | 0 |
| A program is used again after its release | its list, because it gets a new id | 0 |

- "All" means the bundles that the frame draws. A list or group out of view is encoded when it is next drawn. So a moved
  object or camera can bring one into view that was never encoded.
- **A pending program doesn't change lists.** A list is keyed by the program's id, also while the fixed material stands in
  (`programs.cc`, `resolvePrograms`). Only the pipeline in its main bundle's key changes.
- A pending program doesn't change lists: a list is keyed by the program's id, also while the fixed material stands in.
- A moved object writes 176 bytes, and one in several materials as much for each part. A changed fit of the sun's map also writes the view and the map's matrix.
- `bundlesEncoded` counts shadow bundles too. `castGroups`, `castersDrawn` and `shadowMaps` count the casters' work.

## The sun
One `depth32float` map, reversed, with a depth bias, fitted by `shadow.h`.

## Point light cubes
One cube of `pointShadowSize` faces a casting light, in one cube array.

### The fitted cube
A plain 512² cube gives a 20 mm part lit from 0.3 m blurred shadows, and from 2 m none
([experiment 4](../research/renderer-pipeline/experiments.md)). So the cube's space is turned and stretched so that
the casters fill one face. For a light at p, casters with bounds of centre c and half diagonal r, and d = |c − p|:
- **d > 1.5 r:** Z points at c, and k = 0.98 · √(d² − r²) / r, at most 1,000. X is a helper × Z (the world's z, or x
  when Z is near vertical), and Y = Z × X.
- **Otherwise:** the world's axes and k = 1.
- M has the rows k·X, k·Y, Z. M is linear, so points on one ray from the light stay on one ray in the same order.
- Depth is near / m, with m the largest component of |M·(x − p)|, and near = 1e-4 · (d + r). There is no far plane.
- A receiver outside the fitted face is lit: no caster stands between it and the light.
- A spot's cube has Z along the spot, with k from its cone when that is tighter.
- A large floor or room among the casters takes the gain away.

### Lookup and bias
For a surface point x with normal n, N texels a face:
1. m from M·(x − p); the world width of a texel there is w = 2m / (N k).
2. x' = x + 1.5 w n, and m' from M·(x' − p).
3. Compare near / m' · (1 + 1 / (N k)) in the direction M·(x' − p): 9 taps 2m' / N apart, or 1 when accumulating.

- Every term is a share of the distance, so scenes in metres and millimetres behave alike.
- The cubes' pipeline also has a slope bias of −1.5. Without it, light under about 9° shadows its own surface
  ([B7](../research/renderer-pipeline/results-stage-4.md)).

## Soft shadows (accumulated frames)
A light with a size, or a sun with an `angle`, casts each sample from another point of itself.
- **Only the highlight uses a ratio.** Diffuse light is the formula minus the blocked light. The highlight is the
  formula times shadowed over unshadowed. One ratio for both is wrong by up to +0.36 on glossy plastic, and two ratios
  need 56 color bytes a sample where WebGPU allows 32 ([experiment 2](../research/renderer-pipeline/experiments.md)).
- **What one sample adds,** with v the visibility from p_s, and D and S the diffuse light and highlight from p_s alone:
  - `radiance`: the formula's diffuse − D·(1 − v). It can be negative; only the mean is clamped, in `combine`.
  - `formula`: the formula's highlight. `shadowed`: S·v. `unshadowed`: S.
- **Limits so half floats hold:** d² is at least A / N (the area one sample stands for); D and S are cut at 65,000
  before v; `shadowed` and `unshadowed` shrink together if their sum would pass it.
- All lights share the three highlight targets.
- A sphere's points cover its whole surface; sample 0 counts it as a disc of πr².
- The points are Halton (2, 3), not R2, which in step with the pixel's shift gave three times the error.
- Each sample has its own cube fit. The matrices are only in records, so nothing is encoded.
- Sharp highlights stay noisy at a shadow's edge. At grazing views the fitted lobe's own error is larger than the
  shadow's.
- The sun's shading stays that of its centre, which is why `angle` stops at 10°.

## Shadows from the environment (accumulated frames)
- Each sample picks a direction in proportion to the environment's brightness (`lights/environment_points.h`) and
  draws a map of 2,048 texels a side along it. 1,024 leaks under walls on a 40 m floor.
- Diffuse light is the irradiance minus the blocked light, so AO doesn't multiply it. Highlights keep the split sum and
  AO.
- Directions come from the picture itself, halved to at most 1,024 columns. A 64 × 32 copy with a limit on one
  direction took up to 59% of the light ([B11](../research/renderer-pipeline/experiments.md)).
