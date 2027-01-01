# The renderer's pipeline: effects, lights and accumulated frames

- **State:** approved by the owner, 2026-12-17, after a pressure test (last section). This is the high-level design. A
  separate implementation plan comes next, with a pressure test of its own, and then the building. Nothing here is
  built yet.
- **Short on time?** Read "The recommendation", "What a CAD agent asks of a render" and "Questions for the owner". The
  rest is the reasoning behind them.
- **Strategy:** coredcc `docs/plans/2026-12-01-dcc-host-integration-strategy.md`, §8 ("Framebuffer effects", "Shadows
  and accumulated frames"), §10 (agents), §11 (kits).
- **Builds on:** [C2](2026-12-01-c2-offscreen-pbr.md), [C3](2026-12-03-c3-neutral-blocks.md),
  [C4](2026-12-13-c4-shading-networks.md), [color](../color.md).
- **Read at:** forgedcc `dd35c42`, coredcc `a1b0e39`, Dawn `0f88ff9`, Slang 2026.23.

## What was asked for
The owner, 2026-12-17:
- a configurable pipeline, with ambient occlusion (its low-resolution pass, upsampling and denoising), the passes
  subsurface scattering needs, and for CAD a cavity pass and a sharpening filter;
- shadow maps for point lights, area lights, and an optional accumulated picture in the manner of EEVEE, which for
  example moves the shadow map's origin at random over an area light;
- later, a voxel radiance field.

The design is judged by two goals: basic PBR work (lighting and shading a product, a prop or a room), and the renders
a CAD agent needs to judge its own modelling. I added the items marked **Proposal**; the owner did not ask for them. The ten
proposals are numbered in one list, and the owner took all of them on 2026-12-17.

## The recommendation
- **An ordered list of passes, not a render graph.** Each pass declares what it reads and writes by name. The order is
  written by hand. A pass runs when it is switched on and something needs what it makes.
- **Ambient occlusion feeds the main pass.** It runs at half resolution after the prepass. Each shaded fragment
  upsamples it using its own depth, which also solves the mismatch between a 1-sample prepass and a 4-sample main
  pass.
- The renderer computes **area lights** from a formula instead of random samples. One frame gives a complete picture with hard shadows.
- **Accumulation makes the shadows soft.** A script asks for N samples in one call and gets their average, in linear
  radiance. Ids, depth and normals always come from the first sample, which is an ordinary frame.
- **For CAD, outlines carry the most.** Cavity alone shows nothing of a pocket or a step seen straight on, which the
  pressure test measured. Outlines need a face id (**Proposal 2**).
- New effects are **off by default**. Except for scenes whose point lights now cast shadows, pictures stay the same
  byte for byte. Two presets switch on useful combinations.

### The resulting frame

| | Pass | Runs when | Size | Writes |
|---|---|---|---|---|
| 1 | Sun shadow (exists) | the sun casts, and the picture is asked for | 2048² | depth map |
| 2 | Point and area shadows | such a light casts, and the picture is asked for | 6 × 512² a light | cube depth maps |
| 3 | Prepass (exists) | a data output or a later pass needs it | full, 1 sample | depth, normals, ids |
| 4 | Ambient occlusion, then denoise | AO is on | half | AO with its depth |
| 5 | Cavity and outlines | either is on | full | one factor a pixel |
| 6 | Main pass and background (exists) | the picture is asked for | full, 1 or 4 samples | radiance, resolved |
| 7 | Scattering: light, then blur | scattering is on and a visible material scatters | full | changes the radiance |
| 8 | Average | N > 1 | full | running sums |
| 9 | Tone map, with pass 5's factor (exists, without it) | the picture is asked for | full | tone-mapped floats, display |
| 10 | Sharpen | sharpening is on | full | changes the display |

- Passes 1 to 8 repeat for each sample. Passes 9 and 10 run once, after the last.
- A shadow map is drawn again only if its light has a size. A light without one is drawn in sample 0 and kept.

## What exists, and the limits it sets
- **The frame** is the sun's shadow map, the prepass, the main pass with the background, then post
  (`render/renderer.cc:594-602`). Post is one pass that reads the resolved radiance.
- **Every target is allocated whatever is asked for** (`renderer.cc:477-514`): 92 bytes a pixel with 4 samples. The
  targets therefore need 92 MiB at 1024² and 1.4 GiB at 4096².
- **The picture can't be left out.** `checkSettings` (`host/render_api.cc:268`) always asks for the display image.
- **The device asks for one raised limit,** the 2D texture size (`gpu/device.cc:220-223`). The others are WebGPU's
  defaults, read back from this Dawn build on WARP and on the RTX 5050:

  | Limit | Device | Used today | With this plan |
  |---|---|---|---|
  | Sampled textures a stage | 16 (both adapters offer 48) | 4 | 7 |
  | Samplers a stage | 16 | 2 | 2 |
  | Bind groups | 4 | 3 | 3 |
  | Texture array layers | 256 | 1 | 96 |
  | Uniform binding | 65,536 bytes | 992 | under 4 KB |
  | Color bytes a sample | 32 | 16 (prepass) | 32, when accumulating lights with a size |

  - **The renderer should ask for more sampled textures.** C4b's image textures share what is left. A network that
    mixes two materials of five maps each needs ten, and only nine of the 16 would remain.
- **What Slang and Dawn accept,** checked on both adapters: `DepthTextureCubeArray` and `DepthTexture2DArray` with
  comparison samplers, `DepthTexture2DMS`, and `rgba32float` as a 1-sample render target. `r32uint` and `rgba32float`
  can't be multisampled. Slang refuses `SV_PrimitiveID` for WGSL.
- **Geometry is flat-shaded.** The complex's source gives each face its own vertices and one normal
  (`render/extract/complex_source.cc`). Round shapes look faceted until UberTopo's render tessellation (B3). The plan
  must work on faceted models first.
- **There are no texture coordinates or image textures** (C4b), and no transparency.

## The pipeline

### Two shapes compared

| | Full render graph | Ordered list with declared inputs and outputs |
|---|---|---|
| Order | worked out from reads and writes | written by hand, checked at startup |
| Skipping unused passes | yes | yes, by one backward walk over the list |
| Reusing targets | yes, by lifetime | yes, by first and last use in the list |
| What it adds | a compiler, its tests, and caching of its result | a table and a pool |
| Pays off with | dozens of passes, async compute, many views | about a dozen passes in one natural order |

We recommend **the list**, because each requested effect has only one sensible place and the renderer need not compute
an order. The
declarations are the same ones a graph would need, so moving to a graph later keeps every pass.

### What a pass is
- **A name,** such as `ao`, and its place in the list.
- **Whether it is on,** decided from the settings and the scene.
- **The named targets it uses,** with each one's format and scale. Each use is one of four kinds: it needs the target,
  it reads it if it is there, it makes it, or it changes it.
- **Once or per sample.**
- **Its settings,** a small uniform block that is written only when its bytes change.
- **Its code:** a Slang entry point for a full-screen or compute pass, or a function that draws the cache's lists.

Rules:
- The renderer runs a pass **if the pass is on** and if a requested output or a later running pass reads what the pass makes or changes.
  - The main pass reads AO and the shadow cubes if they are there. When they aren't, a 1×1 stand-in is bound, so an
    effect that is off costs no pass.
  - The picture is an output like any other. A call that asks only for ids runs only the prepass.
- **Work before the passes follows the same rule.** Today every material program is compiled and the environment is
  prepared before any pass. A call without the picture skips both.
- **Depth, normal and id have one writer, the prepass.** A second writer is refused when the list is made. That keeps
  the data outputs exact, whatever effects are on.
- The frame's result lists the passes that ran.

### Targets
- Targets come from a pool, found by format, size and sample count. Two targets whose uses don't overlap share one
  texture. Textures stay between frames and go after 8 renders without use, as material programs do
  (`render/programs.cc`).
- Only what the frame needs is allocated. A picture with no data outputs saves 20 of the 92 bytes a pixel.
- **With everything on,** by adding up the formats: about 181 bytes a pixel in one frame with 4 samples, and about 225
  when accumulating. That is about 3.5 GiB at 4096², so the largest pictures can't use everything at once on an 8 GB
  card that is also doing other work. A call that asks for too much fails with a message, as today.
- **Textures that the main pass samples are not pooled.** Render bundles hold group 0, so replacing one re-encodes
  every bundle. They are the shadow cubes and the AO result.
  - The AO texture and the number of cubes grow and don't shrink.
  - A cube's face size always matches the request exactly. A larger face would give different pixels than a fresh
    process does. Changing the size therefore re-encodes the bundles.

### Who can add a pass
- The built-in passes use the same description as any other.
- A kit's forgedcc part registers a pass into the document's Runtime, inside its kit's scope, as strict mode requires
  (`host/host.cc:146`). It registers only a description, because kits load before the GPU device exists. The renderer
  makes pipelines on first use.
- A kit's pass goes at one of three points: after the prepass (surface data), after the main pass (linear radiance,
  before averaging), or over the finished picture, after cavity and sharpening.
- Registration from kits opens last, when a first outside pass needs it. A script can't supply a pass.

### How a script configures it
- `forgedcc::RenderSettings` gains a small group for each effect: `ao`, `cavity`, `sharpen`, `scatter`. Each has `on`
  and a few numbers. `accumulate` is the sample count, 1 by default. The existing `samples` stays MSAA.
- A pass that a kit registers is chosen by its name in a list, because the settings can't have a group for it.
- `settings.usePreset(name)` fills in fields that the script can then read and change. A preset hides nothing.
- Settings belong to the call, as today. They aren't saved in the document until the window needs that.

| | Default | `studio` (product shot) | `inspect` (CAD) |
|---|---|---|---|
| Ambient occlusion | off | on | on |
| Outlines (**Proposal 2**) | off | off | on |
| Cavity | off | off | on |
| Sharpening | off | light | off |
| Samples accumulated | 1 | 64 | 1 |
| Tone map | ACES | ACES | plain (**Proposal 5**) |
| Lights | scene, else settings | scene, else settings | inspection lights (**Proposal 5**) |
| Readable ids (**Proposal 1**) | off | off | on |

- **Outlines and cavity** show different things. An outline marks where an edge is. Cavity says which way it turns:
  light for an outside edge, dark for an inside one.
- **Sharpening stays out of `inspect`,** since outlines already draw every edge. A script can turn it on.

## The renderer's rules

| Rule | With this plan |
|---|---|
| An unchanged frame writes 0 bytes and encodes no bundle | Holds, including a repeated call with N samples. The frame is still drawn and read back, as it is now. |
| One moved object writes 176 bytes | Holds. If it casts a shadow, the fitted range of a light's map can change too, which writes that light's matrices. The sun's fit already does this. |
| A bundle per list and pass | Holds, with two new pass kinds: cube shadows and scattering. The six faces of a cube share one bundle. |
| One WGSL source through Slang and Dawn | Holds. No optional WebGPU feature is needed. |
| WARP as well as hardware | Same code and same settings. Many shadowed lights are slow on WARP ("Cost"). |
| Compared with `reference.cc` | Each effect has a case that can be computed in C++ ("Testing"). |

The six faces of a cube map share one bundle, and N samples share one view. A bundle fixes the uniform buffer it reads. All
the views a call needs (each cube face, each sample) go into one buffer, written before the first pass and only where
its bytes changed. Before each pass the encoder copies that pass's record into the buffer the bundles read. The GPU
makes the copy without an upload. The pressure test ran this on both adapters, with exact results.

## The prepass
- **When:** for a data output, as now, and for AO, cavity, outlines or scattering. It runs before the main pass.
- **Samples:** one, always. `r32uint` can't be multisampled, and a mean of ids or depths means nothing.
- **Meeting a 4-sample main pass:**
  - The main fragment shader runs once a pixel for each surface in it, and it knows its own depth. It takes the four
    nearest AO texels and weights each by how well the depth stored there matches its own surface. At a silhouette,
    the near and the far surface each get their own occlusion before MSAA blends them.
  - If no texel matches, it uses the one nearest in depth.
  - **Limit:** things 1 to 5 pixels wide, such as a thin rod, can show a dashed line of wrong AO, because a half-size
    texture misses them in places. Solid shapes showed no halo.
  - Scattering has its own multisampled targets ("Subsurface scattering"). Cavity and outlines work on the 1-sample
    data, so their lines are slightly jagged in a single frame, and smooth when accumulated.

## Effects

| Effect | Works on | Place | Must not touch |
|---|---|---|---|
| Ambient occlusion | environment light only | inside the main pass | sun, point and area light; emission |
| Scattering | diffuse light of scattering materials | after resolve, before averaging | specular; other objects |
| Cavity, outlines | tone-mapped color | after the tone map, before the sRGB encode | the background |
| Sharpening | the encoded picture | after everything but a kit's overlay | the tone-mapped floats |

None of them can change the id, depth or normal outputs.

### Ambient occlusion
- **Method:** horizon-based occlusion, weighted by the cosine (GTAO, Jimenez and others, 2016). The pass computes the
  fraction of the sky that a point sees. The shader should multiply environment light by that fraction. It can be checked against
  a corner whose answer is known. Older SSAO darkens flat walls.
- **Half resolution:** 16 depth reads a texel, in a pattern of directions that repeats every 4×4 texels. A 4×4
  depth-aware blur then removes the pattern.
- **No separate upsampling pass.** The main pass does it, as described above. The half-size texture holds the AO and
  its depth (`rg32float`).
- **What it multiplies:** the diffuse part of `environmentLight` (`shaders/lighting.slang`) directly, and its specular
  part through the usual estimate from AO, roughness and view angle.
- **It is nearly invisible with today's default lights.** The default environment is 0.05 against a sun of 3.0, and AO
  then changed no pixel by more than 4 of 255. `studio` and `inspect` need real environment light. If AO is on and the
  environment is too weak to show it, the result carries a warning.
- **Radius:** a world length. Zero means automatic, a fixed fraction of the scene's size, and the result reports the
  value used. An agent comparing two renders should fix it, because adding an object changes the automatic one.
- **Limit:** it sees only what is on screen, so something just outside the picture occludes nothing.

### Cavity
- Darkens concave edges and lightens convex ones, from the change in the prepass normals across a few pixels. The sign
  comes from the positions. A jump in depth between two surfaces isn't treated as an edge.
- Cavity runs **after the tone map**, so it looks equally strong in bright and dark pictures.
  Before it, ACES would flatten the effect in highlights.
- **Limit:** it sees only a change of normal. Seen from straight above, cavity shows nothing at a pocket, because the floor
  and the surrounding surface have the same normal. Outlines and AO do.
- Settings: separate strengths for ridges and valleys, and a width in pixels that scales with the picture's height.

### Sharpening
- A 5-tap filter on the encoded picture, limited to the range of the neighbouring pixels so that it makes no bright
  halos (the idea of AMD's CAS).
- On encoded values, because equal steps there look about equal. It runs once, after averaging.
- When it is off, the existing tone-map pass writes the display image, as today.

### Subsurface scattering
- **Method:** a blur of the diffuse light over the surface on screen, by a distance for each color channel, with
  Burley's diffusion profile (Christensen and Burley, 2015).
- **Pass 1, light.** The scattering objects are drawn again into two targets, multisampled like the main pass's: their
  diffuse light, and their scattering distances. Only pixels at the depth the main pass left are kept, so the main
  pass stores its depth in these frames. Both targets are resolved.
- **Pass 2, blur.** A disc of taps around each pixel, sized by the distance and the depth. Taps on another object's id
  are rejected, so light doesn't leak between parts. The result is added to the radiance.
- **The main pass leaves that light out.** When scattering is on, the main pass omits the share of diffuse light that
  pass 2 will add. Otherwise it would count twice. When scattering is off, it keeps that share.
- **Why draw twice** instead of giving the main pass more outputs: every pipeline in a pass must have the same
  targets, so extra outputs would need a second pipeline and bundle for every material in the frame. Drawing twice
  costs only the objects that scatter.
- **Materials:** `render.Material` and the Principled node gain Subsurface (0 to 1), Subsurface Radius (per channel)
  and Subsurface Scale (a length), following Blender, as C4 did.
  - The fixed material reads them from the material values buffer, so an object stays at 176 bytes.
  - Saved networks need no upgrade: an input a saved node lacks takes the type's default (coredcc
    `graph/flat.cc:651`).
- **The network compiler:** a program gains a second entry point, `scatterFragment`. It is compiled only when a
  material's Subsurface is linked or above 0. The first raise above 0 therefore costs a compile. Later value edits
  don't.
- **Not covered:** light through thin parts such as ears or leaves, and light from behind the visible surface.
- **It waits until C4b's image textures are done** (owner, 2026-12-17). Of all the items in this plan,
  subsurface scattering needs the most work and helps the two goals least.

### One change to every material program
Shadows and AO should be worked out once a fragment, not once for each Principled node. Today only the sun is
(`sunAt`, `shaders/mesh_interface.slang`). The interface becomes one struct, "the light reaching this point": the sun,
each light, and AO. The network compiler passes it to every lobe. This changes the generated text once, so
`kCompilerVersion` goes up.
- **Pictures don't change.** The pressure test made this change in a copy of the renderer, with every effect off. All
  five outputs were byte-identical in 8 cases on both adapters.
- **Frames got slower on WARP:** 11 to 27% at 512², with everything off. So programs are compiled in two versions: a
  plain one for frames with no AO, no local shadows and no sized lights, and a full one. Both are cached, so
  switching costs one compile.

## Lights

### Shadows from point lights
- **Layout: one cube array** (`texture_depth_cube_array`), one cube for each light that casts.
  - The GPU picks the face and filters across the seams. A 2D atlas would need our own code for both. Its advantage, a
    different resolution for each light, isn't needed yet.
  - It takes one binding, and 96 of the 256 layers for 16 lights.
- **Size:** 512² a face, adjustable from 128 to 2048. `depth32float` costs 6 MiB a light at 512², so 16 lights cost 96
  MiB (384 MiB at 1024²). Only as many cubes are made as lights cast.
- **Bias:** along the surface normal, by one to two map texels at that distance, plus a small slope bias. In a 6 m room
  this left no visible acne, and thin table legs kept their shadows. Millimetre parts are untested, so the near plane
  and the bias must scale with the scene.
- **Filter:** nine taps, as the sun has, in a single frame. One tap a sample when accumulating, since the samples do
  the smoothing.
- **Each cube face draws only the lists it can see.** Drawing costs more than filling the maps ("Cost").
- `castShadows` starts to mean something for point lights. It is true by default and has been ignored
  (`kits/renderkit/src/light.cc:64`), so **existing scenes with point lights will look different.**
- **An object can be left out of shadows.** Otherwise a light inside a lampshade or a bulb goes dark. Nothing says so
  today. It belongs in an attachment of the `render` kit, as the material slot does.

### Area lights
- **Shapes:** rectangle and disc, shining from one side along the object's −z, as the sun does. A point light gains a
  radius, which makes it a sphere. The limit stays 16 for points and areas together.
- **Shading:** linearly transformed cosines (Heitz and others, 2016). The formula gives the exact diffuse light of a
  polygon and a close fit for GGX highlights, with no noise.
  - Discs and spheres are drawn as polygons of the same area. How many sides is for the implementation plan, since it
    shows in mirror-like reflections.
  - It needs a small lookup table. A tool in this repository makes it for our own BRDF and checks it by numerical
    integration. It is one texture, stored in the source.
  - A light with no size keeps today's cheaper formula and gives today's result.
- **Shadows in one frame:** hard, from the light's centre. Where the surface faces away from the centre but still sees
  part of the light, the formula's light is kept without a shadow. Draft 1 made all four sides of a cube under a panel
  black. With this rule they match the true value, unless something else blocks the light.
- **Shadows with accumulation:** each sample draws the cube from another point of the light. The formula's light can't
  simply be multiplied by the share of points that are visible. That counts the hidden part of the light twice, and
  made the sides of a cube under a panel 75% too dark.
  - The method computes **a ratio** (Heitz, Hill and McGuire, 2018, as I recall it). Beside the formula's light, each sample
    adds up the light from its own random point twice: once with the shadow and once without. The picture uses the
    formula's light times shadowed over unshadowed. Surfaces that see the whole light stay free of noise.
  - I measured the candidates on a glossy floor with a post in front of a softbox, at 64 samples. The table is the
    error where the reflection is blocked; the fully lit highlight is 0.10.

    | Roughness | Formula × visible share (draft 1) | Formula − blocked light | Ratio |
    |---|---|---|---|
    | 0.10 | 0.059 | 0.072 | 0.0005 |
    | 0.15 | 0.058 | 0.044 | 0.0005 |
    | 0.30 | 0.046 | 0.006 | 0.0005 |
    | 0.50 | 0.015 | 0.002 | 0.0008 |

    At the edge of a sharp reflection the ratio still has visible noise (0.02 at roughness 0.10).
  - **It costs three more targets in the main pass and their sums,** only when accumulating a scene whose lights have
    a size. Those frames use their own pipelines. Subtracting the blocked light needs no target and is as good for
    diffuse light, so it is the fallback if the cost is too high, and what the scattering pass can use.

### The light block and its units
The task list already asks for `intensity`, one number with three meanings, to be split. The design does that:

| Kind | Brightness | Size |
|---|---|---|
| Sun | illuminance, lux | angle across the sky, 0 by default |
| Point | luminous intensity, candela | radius, a length, 0 by default |
| Area (new) | luminous intensity, candela, straight ahead; or luminance, cd/m² | shape, width and height, lengths |
| Environment | luminance, cd/m² | none |

- **An area light's brightness is in candela or in nits, as the user chooses** (owner, 2026-12-17). Candela is the
  default.
  - In candela, making the light bigger softens its shadows without changing how brightly it lights the scene from a
    distance. In nits, a bigger panel is a brighter lamp, as with a real screen.
  - The light gets a setting that says which of two members is used: the candela one that point lights have, or the
    cd/m² one that the environment has. So there are still three brightness members, each with one fixed unit, as the
    task list asks. Candela are nits times the light's area in m².
  - Changing the setting converts the value, so the picture stays the same.
- The sun's angle goes slightly beyond the request. It costs one number, and it gives outdoor scenes soft shadows
  through the same accumulation.
- **Saved files:** an old `intensity` is read into the member for its kind.

## Accumulation
- **What a script does:** `settings.accumulate = 64`. One call draws 64 samples and returns one picture.
- **What is averaged:** linear radiance, after scattering and before the tone map. Averaging after it would darken
  bright edges and change soft shadows. The factor from cavity and outlines is averaged with it, in the unused fourth
  channel.
- **How:** running sums in `rgba32float`, read from one texture and written to another, since blending into that
  format is an optional feature. A half-float sum would lose small steps after a few hundred samples. The radiance
  costs 32 bytes a pixel, and lights with a size add 96.
- **What each sample changes:**
  - the picture's position, by less than a pixel, which anti-aliases everything including lines;
  - the shadow origin of each light with a size;
  - the directions AO looks in, and the rotation of the scattering taps.
- **It replaces MSAA.** With N > 1 the main pass takes one sample a pixel, whatever `samples` says. Above a few
  samples the movement alone anti-aliases better than 4× MSAA, and the extra targets stay small.
- **Sample 0 changes nothing:** it uses the pixel's centre and the light's centre. So `accumulate = 1` is the ordinary
  frame, with no averaging pass. Ids, depth and normals are copied out in sample 0, before the next sample overwrites
  them, and are identical for any N.
- **Determinism:** the offsets come from fixed low-discrepancy sequences, indexed by the sample's number and the
  light's place in the list. There is no clock and no stored random state. The same document and settings give the
  same bytes on the same machine and adapter, checked across three processes for single frames. Two adapters differ
  slightly, as now.
- **The average lives inside one call at first.** The strategy's §8 describes an average kept between frames, with a
  count that resets on a change. Within a call nothing can change, so no reset is needed.
  - The window will need the average kept between frames. The reset test already exists: if a frame would write any
    bytes or encode any bundle beyond its sample's own data, or change the environment or the size, start again. That
    average would belong to the document, not to the shared renderer. The owner agreed that it waits for the window.
- **Submission:** one submit a sample, so that a long accumulation isn't one long GPU job, which Windows can stop.
- The first version takes all N samples and **never stops early**, because stopping on a time limit would break determinism. Stopping on measured noise needs
  readbacks, and would be worth adding only if measurements show much waste.

## Cost
A frame with the prepass, MSAA and one shadowed sun, including reading back the picture and the ids, takes **today**
16 ms on WARP at 512², 37 ms at 1024², and 18 ms on the RTX 5050 at 1024². These are one run each of `forgedcc_render_times` with 100
boxes. C2's record is faster (31 ms and 7.7 ms at 1024²), and under load the 512² frame took 20 to 38 ms.

**Measured on WARP by the pressure test,** on 3 cores, with prototypes of the new passes:
- AO with its blur and upsampling adds 6.6 ms at 512² and 23 ms at 1024².
- A frame like `inspect` with one shadow cube took 35 ms at 512².
- Shadowed point lights, 101 boxes, 1 sample a pixel, no culling for each face, nine taps:

  | Picture | Lights | One frame | Of that, drawing the maps | The main pass |
  |---|---|---|---|---|
  | 512² | 1 | 21 ms | 6 ms | 11 ms |
  | 512² | 16 | 372 ms | 191 ms | 133 ms |
  | 1024² | 1 | 50 ms | 7 ms | 36 ms |
  | 1024² | 16 | 618 ms | 127 ms | 478 ms |

**Corrected on 2026-12-17** by the implementation plan, [experiment 3](../research/renderer-pipeline/experiments.md),
on the same scene and 3 cores. All of these were measured while other sessions loaded the machine:
- Groups of 16 nearby casters bring the maps of 16 lights from about 250 ms to about 63 ms.
- One frame with 16 point lights then takes about 0.2 s at 512² and 0.6 s at 1024², by adding up its passes.
- 64 samples with 16 sized lights take about 12 to 19 s at 512² and 33 to 40 s at 1024², by the same sum.
- The area light formula costs more than the maps or the taps.

What follows from it:
- **One light costs little**, while sixteen lights cost a lot. 64 samples with one shadowed light take about 3 s at 1024². The
  corrected figures above say what 16 lights take. The RTX 5050 takes about 4 ms a sample in that case.
- **Draws cost more than map size.** 1024² faces cost about the same as 512² ones. So culling for each face comes
  first.
- **The nine taps for each light cost most at 1024².** Hence one tap when accumulating.
- **A light without a size keeps its map** between samples, so in most scenes only a few maps are drawn again.
- When the number of sized lights times the number of samples is large, the result carries **a warning** that says what to lower. It doesn't change the
  settings by itself.
- **The target for `inspect`:** at most 50 ms at 512² on WARP after the first frame. The implementation plan fixes how
  that is measured (cores, load, median of several runs), since one run varies by a factor of two.

## What a CAD agent asks of a render
An agent has no window. It looks at PNGs of perhaps 512 to 1024 pixels and reads numbers from the result. The pressure
test drew a 200 mm part at 512 pixels with prototypes of AO, cavity and outlines. The last column says what it showed.

| Question | Answered by | State |
|---|---|---|
| Where are the edges, steps and pockets? | outlines, from any angle; AO adds depth | outlines drew every step and pocket, down to 0.1 mm; cavity alone missed all of them from above. **Proposal 2** |
| Does this edge turn out or in? | cavity | this plan |
| Is this edge filleted or sharp? | a view close to the edge, then cavity | a 5 mm fillet shows as several soft lines on the whole part. A 1 mm fillet is 2 to 3 pixels and doesn't. **Proposal 4** gives the close view |
| Which part is this? | `idAt` and `objectOf` | exists |
| The same, from a picture | an id image in distinct colors, with a legend in the result | **Proposal 1** |
| Which face is this? | a face id output, naming the face by its datapath | **Proposal 2** |
| Where in the model is this pixel? | a position for a pixel | **Proposal 1** |
| How deep is this pocket? | the difference of two depths, looking down the axis | works only if the script also sets `up`: `lookFrom` straight down makes the camera invalid. **Proposal 4** fixes it |
| What does it look like from the front, top and right? | named views | **Proposal 4** |
| What is behind this? | hiding or isolating objects for one render | **Proposal 4** |
| Is a face missing or inside out? | back faces in a warning color | **Proposal 6**; today both look like a hole |
| Did my edit change only what I meant? | a comparison of two results | **Proposal 3** |
| Do parts overlap or leave a gap? | a cut view shows it; UberTopo should answer it exactly | **Proposal 7** |
| Does the color I set look like that color? | the plain tone map | **Proposal 5** |

Pictures, in `c:/dev/artifacts`, each ending in `_forgedcc_forgedcc-1_2026-12-17.png`: `cad-plain-ao-cavity-outline-all`,
`cad-sharp-and-1mm-fillet-zoom`, `cad-top-view-cavity-and-outline`. They were judged by eye, not by a vision model test.

### Proposals
The owner took all ten on 2026-12-17.

1. **Readable data.** Object ids are stored as raw RGB in the PNG, so ids 1, 2 and 3 are all almost black. Give each id
   a distinct color from a fixed palette, with the legend in the result. Add a grey depth PNG with its range. Let
   scripts read normals, and the position in the model, at a pixel. Report the camera that was used, since a script
   can't know what automatic framing chose.
2. **Face ids and outlines.** A fourth prepass output, from a face number stored with each vertex, which works because
   each face has its own vertices. Outlines then draw a line where the face, the object or the depth changes.
   - On a curved surface made of flat facets, every facet would get a line, and a small fillet becomes a dark bar.
     Lines between faces that meet at a shallow angle are therefore drawn faintly or left out, by a setting. CAD
     drawings treat tangent edges the same way.
3. **Comparing two renders.** A function that takes two results and returns the changed pixels, their bounds, the
   objects they belong to, and a picture of the difference. The camera must be fixed, not framed.
   - Ids are compared exactly. Depth and normals need a tolerance: a face that is only triangulated another way
     changed the depth in 83 to 88% of its pixels, by up to 3 parts in a million.
   - Shaded pixels can change far from an edit, because the sun's map is refitted. So they are reported apart.
4. **Views.** Front, top, right and the rest by name, with the right `up`. Framing on a chosen object. Several views on
   one sheet from one call. Hiding or isolating objects for one render, without editing the document.
5. **The plain tone map and inspection lights.** ACES shifts colors, so a chosen red doesn't come back as that red.
   Plain means exposure, a clip and sRGB. The inspection lights replace the document's for that call: an even
   environment, and a directional light that follows the camera and casts no shadow.
   - The environment has to be strong, or AO doesn't show. Environment 0.5 with a light of 1.5 let AO change a pixel by
     up to 24 of 255. The implementation plan starts there and raises it until a pocket reads clearly.
6. **Back faces in a warning color.** They are culled today, so a missing face and an inside-out one look the same.
7. **A cut view,** with a small plan of its own, because its method is still open. It must count how many solids contain
   each cut point and fill where the count isn't zero. The count also shows where two overlap. The simpler way, filling
   where a back face is nearest, left a lid resting on a box with no fill at all.
   - The near plane cuts only straight across the view. A free cut plane, for the usual three-quarter section, needs
     either a test in every material program or a projection whose near plane is tilted. That plan decides.
8. **Spot lights,** for basic PBR work. They reuse a point light's cube and add two angles.
9. **Shadows from the environment,** through accumulation: each sample aims the sun's shadow map at another part of the
   sky. A product lit by an HDR picture otherwise has only AO to ground it.
10. **An HDR picture file and a transparent background.** C2 planned the HDR file and it was never written.

## What this gives basic PBR work
- **Covered:** contact, shadows from every kind of light including the environment, soft shadows, spot lights, and
  skin-like materials.
- **Still missing after this plan,** most important first:
  - image textures with UVs and normal maps (C4b);
  - smooth curved surfaces, which wait for UberTopo's render tessellation (B3);
  - light that bounces between surfaces, which is the largest gap for a room, and what the voxel field is for;
  - glass.
- For most product shots C4b and B3 matter more than scattering does.

## Later work this must leave room for

### The voxel radiance field
- **Environment light comes from one function,** so a field can replace its source without touching materials or
  networks.
- **Passes may be compute,** and may own resources that last between frames and belong to a document. The renderer is
  shared by every document in the process, so these can't live in it.
- **Bindings:** at least two sampled textures stay free after C4b.
- **AO's radius can shrink,** so that occlusion isn't counted twice.

### Custom overlays
The owner wants an API for overlays later, such as strain maps or the state of a finite element analysis (strategy §8,
"Custom overlays"). Its plan comes later. An overlay may be drawn over the picture or shade the object itself, and a
script can combine overlays with a render or draw one alone.
- **One alone:** the main pass, its programs and the tone map run only when the picture is asked for, so they can be
  skipped. An overlay's pass must also be able to start from a cleared target.
- **Over a picture:** an overlay goes last, after cavity and sharpening, which would change its colors. It skips the
  tone map, so that its colors match their legend. With accumulation it runs once, using sample 0's depth.
- **Hidden by the model:** it needs the prepass's depth buffer, which is thrown away today (`render/passes.cc:148`). The
  list keeps it as a named target.
- **Shading the object itself** needs a program in place of the object's own, and a value for each vertex. Neither is
  reserved now. Adding them later recompiles programs once and changes no saved file.

## Testing
Every effect runs on WARP and on hardware, against a case that C++ can compute:

| Part | Case |
|---|---|
| Pipeline | every existing test unchanged; pictures byte for byte the same with all effects off; only the passes needed run |
| AO | a right-angled corner against rays cast in C++; an open plane gives 1; direct light unchanged; thin rods |
| Point shadows | the sun's test: points deep in light and deep in shadow, across every cube face; a part in millimetres |
| Area lights | numerical integration over the light, for several roughnesses, with and without something in the way |
| Accumulation | the average equals the one computed in C++ from each sample's targets; sample 0 equals the single frame |
| Scattering | an evenly lit plane stays as it was; a lit edge falls off as the profile says |
| Cavity, outlines, sharpening | no change on flat areas; the right sign on a convex and a concave edge; no overshoot |
| Data outputs | ids, depth and normals byte for byte the same with everything on |

## Rough order
1. **The pass list and the pool.** Today's passes move onto them, with the same pictures. Everything else depends on
   this, except 2.
2. Next, build **readable data and views** (Proposals 1, 4 and 6). Independent and small, and they help an agent the most for
   their cost.
3. **AO, cavity and sharpening,** with the new lighting struct, so programs change once. With them: face ids and
   outlines (2), the plain tone map and inspection lights (5), and comparing two renders (3).
4. **Point light shadows.** After 3, which makes the lighting struct.
5. Then add **accumulation**, starting with sub-pixel movement and AO. Needs 1.
6. **The light block, area lights and their soft shadows.** Needs 4 and 5. With them: spot lights (8), and the HDR file
   and transparent background (10).
7. **Shadows from the environment** (9). Needs 5.
8. Then build **the cut view** (7), which needs its own plan first. Needs 2.
9. **Scattering.** Needs 1 and 3, and C4b's image textures, which are a plan of their own. It touches the most:
   materials, nodes, the compiler and two passes.
10. **Passes from kits,** when a kit needs one.

## For forge-planner
- forgedcc needs **no change in coredcc for lights**. At the pin, `props/units.h` already has Length, Angle, Illuminance,
  LuminousIntensity and Luminance, which cover every member above.
- **Face ids (the owner took Proposal 2):** a standard attribute name in the render-geometry capability for "the face a
  vertex belongs to".
  - **forge-planner's proposal,** 2026-12-17, which coredcc's session reports the owner confirmed: a role named
    `face`, one float per vertex, the same on a triangle's three vertices, whole numbers from 0, exact up to 2^24,
    and −1 for "no face". Asking for it splits no vertices. The prepass writes the number plus 1, so 0 is the
    background or no face.
  - A block answers it only if its faces don't share vertices. Otherwise there are no face ids for it, and outlines use
    only the object and the depth.
  - The number is good only for the geometry version it came with. So the render result must look up each face's
    datapath when it is made, and comparing two renders goes by those names, not by the numbers.
  - Until the role exists, forgedcc asks for `face` as a name of the block's own, with the same shape (one component, fill −1).
- **For the strategy's §8:**
  - "encodes nothing" means no render bundle is encoded; an unchanged frame is still drawn and read back;
  - point lights already have `castShadows`, on by default and ignored;
  - the average is kept only within a call until the window (owner, 2026-12-17).

## For ubertopo
- **Face ids (the owner took Proposal 2):** B3's render tessellation supplies the same attribute, with no vertex shared
  between two faces, and a way from that number to the face's persistent id.
- **Proposal:** a query for the clearance or overlap between two solids, and for wall thickness. A picture can suggest
  a gap. Only the kernel can say how big it is.

## Questions for the owner
All answered on 2026-12-17:

1. Does **the default picture** stay unchanged, so that effects come only from settings and presets? Yes. Scripts and tests
   keep their pictures, and an agent asks for `inspect` by name.
2. The owner was asked whether an **area light's brightness** is in candela or nits. The user chooses, and candela is the default.
3. **Should scattering wait until after C4b's image textures?** Yes.
4. **Which proposals go in?** All ten.
5. **Is it enough that accumulation lives inside one call until there is a window?** Yes.

## Pressure test
By a fresh agent (Opus), 2026-12-17, on draft 1 (`346430d`), against the two goals. It wrote prototypes against Dawn, on
WARP and the RTX 5050, and a copy of the real renderer with changed shaders. Its effects are its own reading of the plan,
so costs and pictures show what is likely, not what the final code will do.

### The claims

| # | Claim | Result |
|---|---|---|
| 1 | A copied uniform record lets one bundle draw six cube faces | survived: 12 passes, exact on both adapters |
| 2 | A repeated call with N samples writes 0 bytes | not tested; follows from 1 and how uniforms are written |
| 3 | One layout with 7 sampled textures serves every program | survived; but 16 is tight for C4b, so ask for more |
| 4 | The main pass can upsample AO without halos | survived for solid shapes; **broke** for things 1 to 5 pixels wide |
| 5 | The fragment's position is the pixel's centre under MSAA | survived: 203,000 pixels |
| 6 | The scattering pass gets exactly equal depths | survived: no sample missed, both adapters |
| 7 | The formula's light times the mean shadow looks right | **broke:** up to 75% too dark, and wrong highlights |
| 8 | The formula can be fitted to our GGX closely enough | **not tested** |
| 9 | 512² a face is enough for a room, with a normal bias | survived for a 6 m room; millimetre parts not tested |
| 10 | AO is affordable, and `inspect` stays under 50 ms at 512² on WARP | survived, narrowly (35 ms with one cube) |
| 11 | 64 samples at 1024² take a few seconds on WARP | survived for one light; **broke** for many |
| 12 | Pictures stay byte-identical with all effects off | survived; but WARP frames got 11 to 27% slower |
| 13 | WARP gives the same bytes on every run | survived, across three processes |
| 14 | Cavity tells a fillet from a sharp edge at 512 pixels | **half broke:** 5 mm yes, 1 mm no |
| 15 | New Principled inputs leave saved networks valid | survived, by reading |
| 16 | The near plane and back faces give a correct cut | **broke** for parts that touch |
| 17 | The ordered list is enough | the order survived; the rule for when a pass runs **broke** |

### What changed in the plan
- **Area light shadows** use a ratio instead of a product (7). I compared three ways on highlights myself, because the
  tester had a fix for diffuse light only, and that fix turned out to be wrong for glossy surfaces.
- **The rule for running a pass** has an on/off test, optional inputs, and passes that change a target. As drafted, AO
  would always have run (17).
- **`inspect`** defines its lights, since AO was invisible with the defaults. Outlines became its main cue, and
  sharpening left it.
- **The cost section** has measured times for many lights. Draft 1 counted only the maps' texels, and left out the
  draws and the taps.
- The CAD table now records what the test saw, and has five more questions and new Proposals 4 and 6.
- The cut view counts solids, and the plan now says what the cut view can't do.
- **Also fixed:** scattering counted light twice; comparing renders needs tolerances; cube face sizes can't be reused;
  programs have a plain version; accumulation replaces MSAA; the gaps for basic PBR work are listed in full.

### Still unproven, for the implementation plan to test first
- The formula's fit to our GGX (8), and how many sides a disc needs.
- The ratio with the real formula. My test used the exact integral in its place, for highlights alone.
- Whether one tap a sample and culling for each face bring 16 lights to an acceptable time on WARP.
- Shadow bias on millimetre parts, and AO on thin ones.
- Whether a vision model reads `inspect` pictures as a person does.
