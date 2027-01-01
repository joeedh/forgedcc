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
| The sun's map is split in four, or whole again | 0 | 0 |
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
- A moved object writes 176 bytes, and one in several materials as much for each part. A changed fit of the sun's map also writes the view, and the matrix of
  each map that changed: one, or up to four when it is split.
- `bundlesEncoded` counts shadow bundles too. `castGroups`, `castersDrawn` and `shadowMaps` count the casters' work.

## The sun
One `depth32float` map of `shadowMapSize` texels a side, 2,048 by default, reversed and with a depth bias. It holds one of two things:
- **One map over everything in view** (`fitShadow` in `shadow.h`): the single map covers the whole box of every receiver that is partly in view. On a
  terrain 2 km wide a texel is then 1.4 m, however close the camera is.
- **Four maps in its quarters** (`lights/sun_maps.h`), each for a part of the view between two distances. The texture stays the same, so
  nothing is made again when one follows the other.

### When it is split
`FrameSettings::sunShadowSplit` is `Auto`, `Always` or `Never`.
- **`Auto` asks how long a texel of the one map is on level ground:** its width divided by the sine of the sun's height, which counts as at
  least 0.02. If that is more than 6 pixels at the nearest surface in view, the map is split. The pixels are those of a picture 1,024 pixels
  high, so the size of a picture doesn't change its shadows.
- **The nearest surface is found cheaply.** The nearest box is asked first, and a small scene ends there. Then come the meshes, nearest
  first, by groups of 64 triangles, and only a group nearer than what was found has its triangles looked at. A clump of copies counts with its box.
- **The cache keeps the groups of each mesh** (`lights/triangle_groups.h`). A group holds consecutive triangles in the order that the mesh lists them. When an edit in
  place says which vertices and indices changed, only their groups get new boxes. **An edit in a document doesn't say it yet,** so it makes
  all groups of that mesh again: 6 ms for 340,000 triangles.
- **Never split:** a map of 16 texels or fewer, and a frame that draws no picture.

### The four maps
- **Where they end:** each ends at the same multiple of the distance where it starts, from the nearest surface in view to the farthest. Both
  are rounded outwards to half powers of two, so the ends seldom move with the camera.
- **What a map covers:** the receivers' boxes, cut to its slice of the view and seen from the sun. Its two sides are fitted apart. A slice
  without a receiver has no map.
- **Texels are steady.** Their size comes from a list, each a fourth root of two larger than the one before, and their edges lie at whole
  texels from the world's origin. Otherwise shadows' edges would crawl while the camera moves.
- **Depth** runs to the nearest caster over the map, so casters outside the view keep their shadows.
- The shader shifts each point by `ShadowView::rounding` towards the sun and then looks it up in the map. It does so with one map as well as with four, and
  the shadows of [the environment](../debugging/rendering.md#specks-of-shadow-on-a-floor-with-nothing-over-it-lit-from-straight-above) do the same. Without it, a floor
  under a sun straight above has dark specks.
- **Each texel is compared with the surface's own plane there** (`planeTaps` in `lighting.slang`), with one map too. The filter is that of 3×3 bilinear
  taps, made of their 4×4 texels. The plane's slope comes from the position's derivatives, and the depth only moves towards the sun.
  With one depth for all, a floor's edge shades the wall that it meets
  ([why](../debugging/rendering.md#a-faint-dark-line-on-a-sunlit-wall-where-a-floor-meets-it-from-inside)).
  - **It costs a little contact shadow** where one map is coarse: under a ledge 0.2 m deep on 60 m of ground, up to 1.5% more of the pixels are lit by
    mistake. The four maps don't show it.
- **The shader function `quartersVisibility` in `lighting.slang`** uses the first map whose area and depth range both contain the point. Without the check
  in depth, everything below a near map's depths would count as shaded, such as the ground seen from a tower's roof. A point that no map holds is lit.
- **The boxes of everything drawn are collected once a frame** (`lights/fit_boxes.h`). The one map, the four maps and every sample of a wide sun or of
  the environment are fitted to that list. It is a local of `Renderer::render`, so no edit can leave it out of date.
  - Its `inView` is for the one map only. The slices are a little wider than the picture and ask for themselves (`ViewSlice::place`).
- **With an accumulated frame** the slices are found once, a little wider for the samples' shifts. A sun with an `angle` fits its maps to them
  for each sample.

### What it doesn't do
- **Maps aren't blended where two meet.** Farther texels are larger, so the soft edge of a shadow gets wider there in one step. It shows where the sun
  only grazes the ground, such as beside a road's edge with the sun at 5°.
- **Shadows of the environment** keep one map for each sample.
- **Each map draws every caster group that touches it,** and with thousands of objects the fit goes over their boxes for each map: 5 ms for 10,000, against 1 ms
  with one map.

## Point light cubes
One cube of `pointShadowSize` faces a casting light, in one cube array.

### The fitted cube
A plain 512² cube gives a 20 mm part lit from 0.3 m blurred shadows, and from 2 m none
([experiment 4](../research/renderer-pipeline/experiments.md)). So the cube's space is turned and stretched so that
the casters fill one face. For a light at p, casters with bounds of centre c and half diagonal r, and d = |c − p|:
- **When d > 1.5 r,** the Z axis points at c, and k = 0.98 · √(d² − r²) / r, capped at 1,000. X is a helper × Z (the world's z, or x
  when Z is near vertical), and Y = Z × X.
- **When d ≤ 1.5 r,** the cube keeps the world's axes, and k = 1.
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
- The directions are Halton (3, 2): the lights' points with their axes swapped. With (2, 3), each quarter of the sky had
  its own strip of the pixel, and upright corners got a bright line
  ([why](../debugging/rendering.md#a-thin-bright-line-in-the-corner-between-two-walls-with-shadows-from-the-environment)).
- The point that is looked up is moved towards the light by 16 float steps of the farthest receiver's distance
  (`ShadowView::rounding`), 0.02 mm at 10 m. A surface square to the light has no slope for the bias, and would shadow itself
  ([why](../debugging/rendering.md#specks-of-shadow-on-a-floor-with-nothing-over-it-lit-from-straight-above)).
- Diffuse light is the irradiance minus the blocked light, so AO doesn't multiply it. Highlights keep the split sum and
  AO.
- Directions come from the picture itself, halved to at most 1,024 columns. A 64 × 32 copy with a limit on one
  direction took up to 59% of the light ([B11](../research/renderer-pipeline/experiments.md)).
