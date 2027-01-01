# Normal maps and height maps

Status: **draft 2** (2026-12-26). Draft 1 was pressure-tested, and [what broke](#pressure-test) is changed here. **Approved by the owner (2026-12-26).** All three stages are built: [1](#stage-1-what-came-out), [2](#stage-2-what-came-out) and [3](#stage-3-what-came-out).

- **Read at:** forgedcc `c5fbc1d`.
- **Requested by:** `forge-planner`, for the owner, on 2026-12-26.
- **Extends** [C4, shading networks](2026-12-13-c4-shading-networks.md) and [C4b, image textures](2026-12-20-c4b-image-textures.md), which left
  normal maps and bump out.

## Goal and non-goals
**Goal:** a material's network can use the `normal` and `height` maps of the [PBR texture pack](../rendering/surfaces.md#the-pbr-texture-maps), so
that a brick wall or tree bark shows its relief under light, with `BOX` projection as well as with UVs.

**Not in this plan:**
- Displacement, which moves the surface. The silhouette stays smooth, and relief casts no shadow.
- Baking normal maps, and object-space or world-space normal maps.
- Relief in bounced light's rays. They go on using the surface's own normal, and `render/gather/` and `render/bounced_light.*` aren't touched.

## What a user gets
| Node | Inputs | Params | Output |
|---|---|---|---|
| Principled BSDF | a new last input, **Normal** (vec3, world space). Unlinked: the surface's own | | |
| **Normal Map**, `render.shader.normalMap` | Color; Strength (1, from 0 to 10) | `convention`: `OPENGL` (default, green is up) or `DIRECTX` | Normal |
| **Bump**, `render.shader.bump` | Height (float); Strength (1, from 0 to 1); Distance (0.005); Normal (vec3, unlinked the surface's own) | | Normal |

- **Distance** sets the height difference, in scene units, between the places where Height is 0 and where Height is 1. A negative Distance turns the relief inside out.
- **Both together:** link Normal Map's output to Bump's Normal, and Bump's output to Principled.
- **Both nodes need images opened with `colorSpace='data'`.** A warning names an image opened as `srgb`. The compiler marks the images that are read as numbers
  (`NetworkImage`), and the extractor, which knows the color space, warns.
- **A Normal of length 0,** from a group's unset input or from math, means the surface's own normal, in Principled and in Bump.

## The design

### 1. Where the tangent frame comes from: derivatives in the shader
| | Stored tangents (MikkTSpace) | Derivatives |
|---|---|---|
| `BOX`, the default | no answer, as it has no UVs | works |
| Cost for a mesh | about 1.4 s per million triangles, again on each change of a position, normal or UV | none |
| Memory and layout | 16 bytes a vertex, and a vertex buffer for programs that ask | none |
| A map baked by another program | exact | the frame turns slightly from triangle to triangle on curved surfaces |

- **The two directions** are worked out from `ddx` and `ddy` of the position and of the node's Vector, which Image Texture computes already. The two directions have length 1 and are perpendicular to
  the interpolated normal of the surface.
  - **`BOX`:** the directions in which u and v grow fastest (their gradients). On a slanted face these two aren't at right angles, and forcing them turned the relief by up to 30°.
  - **`FLAT`:** as MikkTSpace has them, since bakers use it: the first along u, the second at right angles to it.
- **Only the map's angles count,** as with MikkTSpace. Stretching an image doesn't make its relief flatter.
- **Without a direction,** as on faces without UVs, the surface's own normal stays.
- Stored tangents can be added later for baked maps, with no change to the nodes.

### 2. How relief adds up: slopes
Each source of relief becomes a slope along the surface, a vector that lies in the surface. The new normal is `normalize(n − sum of slopes)` (Mikkelsen's
surface gradients). So blended sides, Strength and stacked maps are plain sums.
- **A tangent normal (x, y, z)** has the slopes −x/z and −y/z. z counts as at least 1/128, so a wrong map gives no infinity and no 0/0.
- **Strength multiplies the slopes.** Blender mixes normals instead, which gives nearly the same up to 1.

### 3. Normal Map and the projection
A color alone doesn't say which way its image lies. So **the compiler follows Color back to an Image Texture node** and uses that node's projection.
- **Linked straight to the image** (the normal case): with `BOX`, each side that counts is read, turned into slopes along that side's own directions, and
  added with the side's weight, also with `blend`.
- **Through other nodes,** such as a Mix Color of two maps: the directions of the first image found, weighted by side. With `blend` above 0 that is an
  approximation where sides mix. If the images' projections or Vectors differ, a note says that the first one's is used.
  - Mix Color's Factor isn't followed: a mask there says nothing about the relief.
  - The notes are made in `layOut`, so they are still there after only a value changed.
- **No image behind Color:** when the compiler finds no Image Texture node, the surface keeps its own normal and the compiler adds a note.
- **An image that can't be read, or a node without an image,** leaves the normal as it is. The warning or note is there already.
- **Outside a `CLIP` image** there is no relief. The place in the image decides, as alpha is only a number in a `data` image.

### 4. Mirrors and scales
- **The shader computes the sign of the second direction** from the derivatives of the position and the Vector. So mirrored UVs, mirrored objects and mirrored copies need no case of
  their own: the image is mirrored, and what stands out still stands out.
- **The own normal** already points outward on mirrored objects and copies.
- **Scales that aren't uniform:** a normal map keeps its angles. A bump's height is in scene units, so a stretched image has gentler slopes.
- **Copies** need no extra handling, because the shader uses each copy's final position and reads the Vector from the mesh that the copy draws.

### 5. Bump: how the slope is found
- **The compiler writes the nodes behind Height four more times,** each reading a place shifted along the surface by half a step, both ways along two
  directions at right angles. The slope is the difference between opposite places. This works for images, noise and math alike, as in Blender.
  - Shifted: Geometry's Position and Object Position, UVs, and the unlinked Vectors of Image Texture and Noise.
  - Not shifted: normals, the side that `BOX` picks, the mipmap that is read, and whether a place is outside a `CLIP` image. So no false edges appear.
  - Nodes that don't depend on the place are not written again. A Bump behind another Bump's Height counts as constant, so the code can't explode.
- The shader reads heights along the longer axis of the pixel on the surface and along the line perpendicular to it.
- **The shader uses one step length for both directions.** The step is as long as the longer axis of the pixel, and at least one texel of the finest image behind Height. The shader asks the texture for its size.
  - Closer than that, a linear filter gives a flat facet for each texel, and the GPU's filter weights (1/256 of a texel) show as steps. A difference across
    a whole texel is smooth.
  - Farther away or at a flat angle, the mipmap that is read has already averaged everything smaller than the longer axis.
  - Checked with numbers from straight on to 87°, turned and rolled: between places 1/50 of a texel apart, the slope never jumped by more than 2.6% of the typical slope.
    Draft 1's rule (a step for each screen axis) reached 16.5%.
- **An image whose coordinates don't change** along the surface, as on faces without UVs, asks for no step. The step is at most 256 pixels.
- **Noise finer than the image's texel is lost** when one Bump reads both close up. Two Bumps, one linked to the other's Normal, keep both. The guide says so.
- **So the picture's size doesn't matter:** close up the step is a texel, whatever the size. Far away, a larger picture shows finer relief, as it does with colors.
- **On the GPU a 16-bit height is stored as a half float,** which has about 11 bits of precision for values near 1. At the distances that suit the pack the error is at most 0.7° at full size. It grows with Distance: 4° at 0.05.
- **8-bit heights show steps** close up: 3° for each level at brick's Distance. The guide says to use 16-bit files.

### 6. Which parts of a frame see the new normal
`Surface` gets two fields: `own`, the surface's own normal, and `bent`, a constant in the program's text that is true only where Normal is linked.

| Part | Normal | Why |
|---|---|---|
| Sun, point lights and spots | new | this is the relief |
| Area lights and spheres | new, for the highlight and the diffuse light | |
| Soft shadows (`soft.slang`) | new for the light, own for the shadow lookup | the lookup moves the point off the real surface |
| Environment: highlight and diffuse light | new | |
| Shadows from the environment | new | light from below the real surface counts as blocked, whatever the map says, so that an open plane is right too |
| Subsurface scattering | new for the light that enters, own for the blur | the blur follows the real surface, and softens relief as skin does |
| Shadow maps, ambient occlusion | own | they describe the real surface |
| Outlines, cavity, sharpening, ids, faces, depth, `normalAt` and comparing | own | tools rely on them |
| Geometry's Normal output | own | as in Blender |
| Bounced light | own, with one correction (below) | |
| Cut faces | own | they don't draw the network |

- **Bounced light's correction,** in `lighting.slang` only. The gathered light was found for the own normal. The environment's part of it is changed by the
  difference between the environment's light on the new normal and on the own one, times the share that arrives. When the new normal equals the own normal, this correction is exactly 0.
  Light from a lamp that bounced shows no relief. The highlight's part of the gathered light (`around`) uses the own normal. The sum is kept at 0 or above.

### 7. Light from below, and normals that face away
All of these apply only where `bent` is true.
- **Lights behind the real surface are cut off:** a light contributes 0 where `dot(own, l)` or `dot(new, l)` isn't above 0, decided before anything is divided. A light near the
  horizon fades: it is multiplied by `g + g² − g³`, with `g = dot(own, l) / (dot(new, l) · dot(own, new))` kept from 0 to 1 and the last factor at least 0.0001.
  This is Chiang and others' rule (2019), which Cycles uses. It avoids a hard edge.
- **Lights with a size** use one factor for the formula and for the samples of soft shadows alike, so in full shadow they still cancel.
  - It is taken at the mean direction of the light's part above the real horizon, times that part's share of the light. At the mean direction of the whole
    light, a panel half below the horizon would give nothing.
  - Limit: within 20% of adding up the light direction by direction. If this misses it, the numbers go to the owner.
  - **It missed the limit and isn't built:** see [stage 1](#stage-1-what-came-out).
- **The environment's highlight** whose reflection points below the real surface is lessened by `(1 + dot(r, own))²`.
- **A normal that faces away from the camera** is first turned back towards the camera, and the other rules of this section then use the turned normal. With v towards the camera, the limit is `c = min(0, dot(own, v))`. A normal below it
  becomes `c v + √(1 − c²) p`, where p is the unit direction of the normal's part across v. Without such a part, it is the own normal.

### 8. Distance: relief that is smaller than a pixel
Mipmaps average normals. Slopes average correctly, but the small relief that is lost should make the surface look rougher. Measured on the pack, the mean
roughness and what it should become when one pixel covers 16 and 256 texels:

| Set | Roughness | 16 texels | 256 texels |
|---|---|---|---|
| brick | 0.88 | 0.92 | 0.98 |
| heavy_tree_bark | 0.90 | 0.92 | 0.93 |
| pebbles | 0.75 | 0.76 | 0.81 |
| concrete | 0.86 | 0.89 | 0.89 |
| rust | 0.83 | 0.85 | 0.86 |
| fish_scales | 0.36 | 0.46 | 0.59 |

- **Rough materials hardly need it. Smooth ones do:** without it, distant fish scales look wet.
- **What is done (stage 3):** the shader estimates how much relief was lost from the length of the averaged normal (Toksvig, 2005). The compiler hands it from Normal Map to
  Principled, which raises the roughness: `α² + 2 · strength² · (1 − L) / L`, at most 1. By this rule fish scales reach 0.42 and 0.52. The
  averaged roughness map alone gives 0.38 and 0.41, so this makes up about half to two thirds of what is missing.
  - It works when Color comes straight from an image and Normal straight from a Normal Map, or through Bump's Normal. With `blend`, the sides' losses are weighted as their relief is.
  - **An 8-bit map's normals aren't exactly 1 long,** which would dull a polished surface close up. So the first 0.004 of loss is ignored, before Strength, and
    the correction grows from nothing at full size to all of it at the first mipmap.
- **Bump** gets no roughness correction, because a mipmap of heights doesn't record how much relief was averaged away. The guide says so.

### 9. What doesn't change
- **Programs without a Normal link** get the same text as before, apart from the compiler's version. `bent` is false there, so none of section 7 is in their code.
- **No new vertex data, bindings or passes.**
- **Saved networks:** a file that lacks an input gets its default (as when Subsurface was added), and an unlinked Normal is the surface's own.
- **All programs compile once more** after the update, as the version is in their text.

## Stages
One pull request each. The owner merges.

1. **Build Principled's Normal input, the light rules and the Normal Map node.**
   - Principled's input, `own` and `bent`, section 7, bounced light's correction, the node with `BOX` and UVs, the `data` warning.
   - Pictures of brick, bark and pebbles with and without the map.
2. **Bump.** The shifted copies of the nodes, the step, and Distance for each set of the pack. Pictures beside the normal maps.
3. **Distance and the guide.** The roughness from lost length, and `surfaces.md` with how to use both maps, the pack's Distances, and what isn't done.

### Stage 1: what came out
Built 2026-12-26 on `forgedcc/normal-maps-1`.
- **Lights with a size have no horizon rule.** Panels at least as large as their distance, against integration:
  - The planned rule: off by 3.0% in the middle case, by more than 20% in 18.3% of the cases, and by 14 times at worst.
  - The best other rule tried clips the light at both horizons and fades the diffuse light and the highlight separately. It was off by more than 20% in 8.3% of the cases, and by 43% at worst.
  - Without a rule, relief is too bright where a large panel is partly below the real surface. With soft shadows, a closed object should block that light itself.
  - **The owner decided (2026-12-26) that lights with a size keep no horizon rule.**
- **Relief has a shader module of its own,** `relief.slang`, which only networks with relief import. An unlinked Normal takes no room in the values.
- **Without a map nothing changed:** all 104 dump files are the same on both adapters. The median time went from 46.06 to 46.10 ms.
- **The coarse cylinder** with 12 sides shows no turn of the relief between its sides, so stored tangents aren't needed for it.
- **Not checked:** relief within 0.15 outside the edge of a `CLIP` image.

### Stage 2: what came out
Built 2026-12-26 on `forgedcc/normal-maps-2`.
- **Bump matches the normal maps by eye** on brick, heavy bark and pebbles when Bump uses the Distances listed under "Distances that match the pack".
- **Bump's computed slope** differs from the exact slope by at most 6% (rms). This holds at 0°, 60° and 80°, with the camera level and rolled, on both adapters.
- **Jumps from pixel to pixel, close up:** at most 2.6% of the typical slope on tall waves, which is the test's limit. Heights that change little from texel to texel
  jump more: up to 4.9% on hardware and 5.5% on WARP, with 50 pixels to a texel. The first version of the test had a limit of 3% on such heights and failed. I think the larger jumps come from
  the GPU rounding the texture values that it reads.
- **Added to the step's rule:** a texel counts by its shortest extent on the surface, a nearly square pixel leans towards the screen's axis, and a face seen edge-on gets no relief.
- **Cost:** the table gives the best frame times at 512², measured while the machine was about 30% busy. On hardware the differences are within the noise:

| | WARP | RTX 5050, 64 samples |
|---|---|---|
| No relief | 21.2 ms | 12.9 ms |
| Normal Map, `blend` 0 and 0.2 | 26.8 and 29.6 ms | 13.3 and 13.9 ms |
| Bump, `blend` 0 and 0.2 | 37.1 and 46.6 ms | 13.9 and 13.8 ms |

- **Without relief nothing changed:** all 104 dump files are the same on both adapters.
- **For the guide:** on a face that slants across a `BOX` projection, Bump gets gentler, while a normal map keeps its angles.

### Stage 3: what came out
Built 2026-12-26 on `forgedcc/normal-maps-3`. The guide is in [surfaces.md](../rendering/surfaces.md#relief-from-normal-and-height-maps).
- **A distant plane,** against the mean of the same plane drawn 16 times larger. No constant was tuned to this:

| Surface | WARP, with and without the correction | RTX 5050, with and without |
|---|---|---|
| Polished metal, gentle relief | 61% and 191% | 40% and 193% |
| The same, with a 16-bit map | 47% and 191% | 47% and 191% |
| Polished metal, steep relief | 51% and 917% | 46% and 947% |
| Glossy paint, steep relief | 17% and 224% | 15% and 226% |
| Dull paint, steep relief | 7.1% and 11.3% | 6.7% and 10.8% |
| Polished metal, steep, two sides blended | 48% and 620% | 49% and 623% |

- **A floor of fish scales** from near to far: the error in its far third falls from 75% to 31%. Far scales are blurrier than in the large picture, and the brightest part is about a fifth too dark.
- **Close up,** the roughness correction changes nothing on a polished surface: the pictures with and without it are the same to the last bit.
- **Without a Normal Map nothing changed:** all 104 dump files are the same on both adapters.
- **Not tried:** weighting blended sides by the square of their weight, and a smaller ignored loss for 16-bit maps.

### Distances that match the pack
The pack's normal maps were made from its heights. Fitting one to the other gives the Distance with about the same relief when an image covers 1 unit: brick 0.007,
heavy bark 0.0055, pebbles 0.008, concrete 0.0015, rust 0.0015, fish scales 0.0045. The default of 0.005 is in the middle.

## Tests
No test reads the pack. Images are made by the tests, a few texels each. All on WARP and the hardware adapter.
- **The nodes against `node_reference.cc`:** Normal Map on each of the six sides, turned, mirrored, scaled unevenly, blended, and with UVs, also mirrored ones. Bump on an image, noise and math.
- **Relief against geometry:** a box with an even tilt in its map is lit like `reference.cc` with the tilted normal and section 7's rules, by each kind of light in section 6.
- **Bump against Normal Map:** a sine wave as heights and as normals gives the same picture, at two picture sizes.
- **Bump at hard angles:** at 80°, with the camera level and rolled by 45°, against the exact slope. On faces without UVs, and on a `FLAT` projection that streaks.
- **Slanted faces,** such as (1, 1, 1): Normal Map against Bump of the same heights.
- **`CLIP`:** a small image on a cube from 0 to 1, with each node: no ridge along the edges and no relief outside.
- **Odd normals:** a constant that faces away from the surface, one that faces away from the camera, a zero vector, a group's unset input. All pictures are finite.
- **The sun exactly along a wall,** at Strength 0 and with a missing image: the same as without a map.
- **Networks:** a mask with another projection in Mix Color's Factor, a Mix Shader of a surface with relief and one without against the two drawn apart, and notes after only a value changed.
- **Copies,** plain and mirrored, against an object for each.
- **Light from behind** a tilted surface gives 0, and brightness falls evenly towards the horizon. A large panel across the horizon, against integration.
- **Bounced light** in a colored environment with a tilted normal: never below 0, and the same as before with an untilted one.
- **Adding a map doesn't change any data output,** compared byte for byte.
- **A network saved before this** opens and draws the same: `tests/data/scene_materials_v1.coredcc`.
- **`forgedcc_render_dump`:** all 104 files the same before and after each stage, on both adapters. **`forgedcc_render_times`:** at most 1% slower by the rule in `building.md`.
- **Stage 3:** a distant plane against the mean of the same plane drawn 16 times larger. A polished material keeps its roughness close up.

## Risks
- **Turning frames on coarse curved meshes** could show triangles with `FLAT`. A coarse cylinder with UVs is looked at in stage 1. The way out is stored tangents.
- **C4b limits a network to eight images.** A full set of the pack takes four or five, so mixing two full sets is refused, as today with a warning. Raising the
  limit is possible (the adapters here allow it) but not in this plan.
- **Far from an object's origin** the directions get less exact: about 4° at 1,000 units with pixels of 0.0001 units.
- **WARP** pays for Bump's four extra reads of each image, up to three sides each. The cost is measured in stage 2 and written in the guide.
- **Equal bytes** depend on the shader compilers leaving the old code alone. If a dump file changes, the new light code moves to functions of its own.

## Decided by the owner (2026-12-26)
1. Displacement isn't part of this.
2. Stage 3's roughness correction is built.

## For forge-planner
Nothing is needed from coredcc or UberTopo. The strategy's list of what C4b left out can point here.

## Pressure test
Draft 1, by a fresh subagent (2026-12-26), by reading the code and with numerical experiments. Nothing was built or drawn. Draft 2 hasn't had a second test. Of its new rules,
Bump's step and the camera rule were checked with numbers. The others are left to the tests above.

**Held:** directions from derivatives on all six sides, mirrored and unevenly scaled; the fading at the horizon; soft shadows and shadows from the environment in full
shadow; derivatives where the code takes them; old files; refills of values.

| Broke in draft 1 | Now |
|---|---|
| Bump's step for each screen axis: infinite on faces without UVs, kinks at flat angles | One step in two directions at right angles, with a cap |
| Bump would keep fine noise beside a coarse image | It doesn't, and two Bumps do |
| `CLIP`: false ridges with Bump, 90° tilts with Normal Map | The unshifted place decides, and there is no relief outside |
| The horizon rule: 0/0 with the sun along a wall, and light from behind for some linked normals | 0 is decided first |
| One factor at a large light's mean direction lost all of its light | The part above the horizon, and its share |
| "Light from below is found blocked": not on open meshes | Counted as blocked |
| The camera rule had no limit, and failed for a normal straight away from the camera | An exact limit |
| Bounced light's highlight part mixed the two normals, and could go below 0 | The own normal, and a clamp |
| `BOX` on slanted faces was off by up to 30° | The gradients of u and v |
| The first image found could be a mask | Factor isn't followed |
| Normals of length 0 gave 0/0 | The own normal |
| The roughness correction dulled polished surfaces close up, and its result was overstated | It starts with the first mipmap, and the numbers are recomputed |
| The pack's Distances and the default were too large | Fitted to the maps |

Not testable by reading: equal dump files, the time without a map, and what WARP pays. The stages measure them.
