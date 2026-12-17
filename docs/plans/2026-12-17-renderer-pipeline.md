# The renderer's pipeline: effects, lights and accumulated frames

- **State:** draft 1, 2026-12-17. A high-level design for the owner to review. The pressure test is pending (last
  section). After the owner approves it, a separate implementation plan is written and pressure-tested. Nothing here
  is built.
- **Short on time?** Read "The recommendation", the CAD section's table and proposals, and "Open questions". The rest
  is the reasoning behind them.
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
a CAD agent needs to judge its own modelling. Anything below marked **Proposal** is not something the owner asked for.
The renderer's six are numbered under "What a CAD agent asks of a render", and open question 4 asks which to take.

## The recommendation
- **An ordered list of passes, not a render graph.** Each pass declares what it reads and writes by name. The order is
  written by hand, and a pass runs only when something asks for what it makes.
- **Ambient occlusion feeds the main pass.** It runs at half resolution after the prepass. Each shaded fragment
  upsamples it using its own depth, which also solves the mismatch between a 1-sample prepass and a 4-sample main
  pass.
- **Area lights are shaded with a formula, not with random samples.** Only their shadows need accumulation, so one
  frame is already a complete picture with hard shadows.
- **Accumulation happens inside one render call.** A script asks for N samples and gets the mean of N frames of linear
  radiance. Sample 0 is exactly the ordinary single frame, and ids, depth and normals always come from it.
- **Everything is off by default.** Today's pictures stay the same byte for byte, except scenes whose point lights now
  cast shadows. Two presets switch on useful combinations.

### The resulting frame

| | Pass | Runs when | Size | Writes |
|---|---|---|---|---|
| 1 | Sun shadow (exists) | the sun casts | 2048² | depth map |
| 2 | Point and area shadows | such a light casts | 6 × 512² a light | cube depth maps |
| 3 | Prepass (exists) | an output or a later pass needs it | full, 1 sample | depth, normals, ids |
| 4 | Ambient occlusion, then denoise | AO is on | half | AO with its depth |
| 5 | Cavity | cavity is on | full | one factor a pixel |
| 6 | Main pass and background (exists) | always | full, 1 or 4 samples | radiance, resolved |
| 7 | Scattering: light, then blur | a visible material scatters | full | added to the radiance |
| 8 | Average | N > 1 | full | running sum |
| 9 | Tone map, with cavity (exists, without cavity) | always | full | tone-mapped floats, display |
| 10 | Sharpen | sharpening is on | full | display |

- Passes 1 to 8 repeat for each sample. Passes 9 and 10 run once, after the last.
- A shadow map is drawn again only if its light has a size. A light without one is drawn in sample 0 and kept.

## What exists, and the limits it sets
- **The frame** is the sun's shadow map, the prepass, the main pass with the background, then post
  (`render/renderer.cc:594-602`). Post is one pass that reads the resolved radiance.
- **Every target is allocated whatever is asked for** (`renderer.cc:477-514`): 92 bytes a pixel with 4 samples. That
  is 92 MiB at 1024² and 1.4 GiB at 4096². The 1-sample depth target is made even when MSAA leaves it unused.
- **The device asks for one raised limit,** the 2D texture size (`gpu/device.cc:220-223`). The others are WebGPU's
  defaults. I read them back from this Dawn build, on WARP and on the RTX 5050, with the same answers:

  | Limit | Device | Used today | With this plan |
  |---|---|---|---|
  | Sampled textures a stage | 16 | 4 | 7 |
  | Samplers a stage | 16 | 2 | 2 |
  | Bind groups | 4 | 3 | 3 |
  | Texture array layers | 256 | 1 | 96 |
  | Uniform binding | 65,536 bytes | 992 | under 4 KB |
  | Color bytes a sample | 32 | 16 (prepass) | 20, with face ids (**Proposal 2**) |

  The 9 textures left over are what C4b's material images have to share.
- **What Slang and Dawn accept,** checked the same way on both adapters: `DepthTextureCubeArray` and
  `DepthTexture2DArray` with comparison samplers, `DepthTexture2DMS`, and `rgba32float` as a 1-sample render target.
  `r32uint` and `rgba32float` can't be multisampled. Slang refuses `SV_PrimitiveID` for WGSL.
- **Geometry is flat-shaded.** The complex's source gives each face its own vertices and one normal
  (`render/extract/complex_source.cc`). It doesn't follow curved surfaces, so round shapes look faceted until
  UberTopo's render tessellation (B3). The plan must work on faceted models first.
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

**Recommended: the list.** Every effect asked for has only one sensible place, so there is no order to compute. The
declarations are the same ones a graph would need, so moving to a graph later keeps every pass.

### What a pass is
- **A name,** such as `ao`, and its place in the list.
- **The named targets it reads and writes,** with each one's format and scale (full or half).
- **Once or per sample.**
- **Its settings,** a small uniform block that is written only when its bytes change.
- **Its code:** a Slang entry point for a full-screen or compute pass, or a function that draws the cache's lists.

Rules:
- A pass runs if an output that was asked for, or a later pass that runs, reads something it writes.
- **Depth, normal and id have one writer, the prepass.** A second writer is refused when the list is made. That is
  what keeps the data outputs exact, whatever effects are on.
- The frame's result lists the passes that ran.

### Targets
- Targets come from a pool, found by format, size and sample count. Two targets whose uses don't overlap share one
  texture. Textures stay between frames and go after 8 renders without use, as material programs do
  (`render/programs.cc`).
- Only what the frame needs is allocated. A picture with no data outputs saves 20 of the 92 bytes a pixel.
- **Textures that the main pass samples are not pooled.** Render bundles hold group 0, so replacing one of these
  textures re-encodes every bundle. They are the shadow cubes and the AO result. They grow and don't shrink, so an
  agent that alternates between a picture and a thumbnail re-encodes nothing.

### Who can add a pass
- The built-in passes use the same description as any other.
- A kit's forgedcc part registers a pass into the document's Runtime, inside its kit's scope, as strict mode requires
  (`host/host.cc:146`). It registers only a description, because kits load before the GPU device exists. The renderer
  makes pipelines on first use.
- A kit's pass goes at one of three points: after the prepass (surface data), after the main pass (linear radiance,
  before averaging), or after the tone map (the picture).
- Registration from kits opens last, when a first outside pass needs it. A script can't supply a pass.

### How a script configures it
- `forgedcc::RenderSettings` gains a small group for each effect: `ao`, `cavity`, `sharpen`, `scatter`. Each has `on`
  and a few numbers. `accumulate` is the sample count, 1 by default. The existing `samples` stays MSAA.
- `settings.usePreset(name)` fills in fields that the script can then read and change. A preset hides nothing.
- Settings belong to the call, as today. Saving them in a document is open question 5.

| | Default | `studio` (product shot) | `inspect` (CAD) |
|---|---|---|---|
| Ambient occlusion | off | on | on |
| Cavity | off | off | on |
| Sharpening | off | light | medium |
| Samples accumulated | 1 | 64 | 1 |
| MSAA | 4 | 1 | 4 |
| Tone map | ACES | ACES | plain (**Proposal**) |
| Lights | scene, else settings | scene, else settings | fixed to the camera (**Proposal**) |
| Outlines, readable ids (**Proposals**) | off | off | on |

## The renderer's rules

| Rule | With this plan |
|---|---|
| An unchanged frame writes 0 bytes and encodes no bundle | Holds, including a repeated call with N samples ("Accumulation"). The frame is still drawn and read back, as it is now. |
| One moved object writes 176 bytes | Holds. If it casts a shadow, the fitted range of a light's map can change too, which writes that light's matrices. The sun's fit already does this (2,096 bytes in C2's one-box case). |
| A bundle per list and pass | Holds, with two new pass kinds: cube shadows and scattering. The six faces of a cube share one bundle. |
| One WGSL source through Slang and Dawn | Holds. No optional WebGPU feature is needed. |
| WARP as well as hardware | Same code and same settings. The cost on WARP isn't known yet ("Cost"). |
| Compared with `reference.cc` | Each effect has a case that can be computed in C++ ("Testing"). |

**How one bundle serves six faces, and one view serves N samples.** A bundle fixes the uniform buffer it reads. All
the views a call needs (each cube face, each sample) go into one buffer, written before the first pass and only where
its bytes changed. Before each pass the encoder copies that pass's record into the buffer the bundles read. The copy
happens on the GPU and uploads nothing.

## The prepass
- **When:** for a data output, as now, and for AO, cavity, scattering or outlines. It runs before the main pass.
- **Samples:** one, always. `r32uint` can't be multisampled, and a mean of ids or depths means nothing.
- **Meeting a 4-sample main pass:**
  - The main fragment shader runs once a pixel for each surface in it, and it knows its own depth. It takes the four
    nearest AO texels and weights each by how well the depth stored there matches its own. At a silhouette, the near
    and the far surface therefore each get their own occlusion before MSAA blends them.
  - If no texel matches, it uses the one nearest in depth.
  - Scattering has its own multisampled targets ("Subsurface scattering"). Cavity works on the 1-sample data, so its
    lines are slightly jagged in a single frame, and smooth when accumulated.

## Effects

| Effect | Works on | Place | Must not touch |
|---|---|---|---|
| Ambient occlusion | environment light only | inside the main pass | sun, point and area light; emission |
| Scattering | diffuse light of scattering materials | after resolve, before averaging | specular; other objects |
| Cavity | tone-mapped color | after the tone map, before the sRGB encode | the background |
| Sharpening | the encoded picture | last | the tone-mapped floats |

None of them can change the id, depth or normal outputs.

### Ambient occlusion
- **Method:** horizon-based occlusion, weighted by the cosine (GTAO, Jimenez and others, 2016). Its result is the
  fraction of the sky a point sees, which is what environment light should be multiplied by. It can be checked against
  a corner whose answer is known. Older SSAO darkens flat walls.
- **Half resolution:** 16 depth reads a texel, in a pattern of directions that repeats every 4×4 texels. A 4×4
  depth-aware blur then removes the pattern.
- **No separate upsampling pass.** The main pass does it, as described above. The half-size texture holds the AO and
  its depth (`rg32float`).
- **What it multiplies:** the diffuse part of `environmentLight` (`shaders/lighting.slang`) directly, and its specular
  part through the usual estimate from AO, roughness and view angle. A scene with no environment light shows no AO.
- **Radius:** a world length. Zero means automatic, a fixed fraction of the scene's size, and the result reports the
  value used. An agent comparing two renders should fix it, because adding an object changes the automatic one.
- **Limit:** it sees only what is on screen, so something just outside the picture occludes nothing.

### Cavity
- Darkens concave edges and lightens convex ones, from the change in the prepass normals across a few pixels. The sign
  comes from the positions. A jump in depth between two surfaces isn't treated as an edge.
- **After the tone map,** because its job is legibility: it then has the same strength in bright and dark pictures.
  Before it, ACES would flatten the effect in highlights.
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

### One change to every material program
Shadows and AO should be worked out once a fragment, not once for each Principled node. Today only the sun is
(`sunAt`, `shaders/mesh_interface.slang`). The interface becomes one struct, "the light reaching this point": the sun,
each light, and AO. The network compiler passes it to every lobe. This changes the generated text once, so
`kCompilerVersion` goes up.

## Lights

### Shadows from point lights
- **Layout: one cube array** (`texture_depth_cube_array`), one cube for each light that casts.
  - The GPU picks the face and filters across the seams. A 2D atlas would need our own code for both. Its advantage, a
    different resolution for each light, isn't needed yet.
  - It takes one binding, and 96 of the 256 layers for 16 lights.
- **Size:** 512² a face, adjustable from 128 to 2048. `depth32float` costs 6 MiB a light at 512², so 16 lights cost 96
  MiB (384 MiB at 1024²). Only as many cubes are made as lights cast.
- **Bias:** along the surface normal, by the width of a map texel at that distance, plus a small slope bias. The sun's
  fixed numbers don't carry over, since a cube's texels grow with distance.
- **Filter:** nine taps, as the sun has.
- `castShadows` starts to mean something for point lights. It is true by default and has been ignored
  (`kits/renderkit/src/light.cc:64`), so **existing scenes with point lights will look different.**

### Area lights
- **Shapes:** rectangle and disc, shining from one side along the object's −z, as the sun does. A point light gains a
  radius, which makes it a sphere. The limit stays 16 for points and areas together.
- **Shading in one frame:** linearly transformed cosines (Heitz and others, 2016). The formula gives the exact diffuse
  light of a polygon and a close fit for GGX highlights, with no noise.
  - Discs and spheres are drawn as polygons with many sides. How many is for the implementation plan, since it shows
    in mirror-like reflections.
  - It needs a small lookup table. A tool in this repository makes it for our own BRDF and checks it by numerical
    integration. It is one texture, stored in the source.
  - A light with no size keeps today's cheaper formula and gives today's result.
- **Shadows in one frame:** hard, from the light's centre.
- **With accumulation:** each sample draws the cube from another point of the light, so the mean is a soft shadow of
  the right width. The formula for the light doesn't change between samples, so fully lit surfaces and highlights stay
  free of noise. Multiplying the two is an approximation. EEVEE does the same, as far as I know; I couldn't check that
  here.

### The light block and its units
The task list already asks for `intensity`, one number with three meanings, to be split. The design does that:

| Kind | Brightness | Size |
|---|---|---|
| Sun | illuminance, lux | angle across the sky, 0 by default |
| Point | luminous intensity, candela | radius, a length, 0 by default |
| Area (new) | luminous intensity, candela, straight ahead | shape, width and height, lengths |
| Environment | luminance, cd/m² | none |

- **Why candela for an area light:** making the light bigger then softens its shadows without changing how brightly it
  lights the scene from a distance. It also keeps three brightness members, each with a unit coredcc has. The
  alternative is nits (open question 2).
- The sun's angle goes slightly beyond the request. It costs one number, and it gives outdoor scenes soft shadows
  through the same accumulation.
- **Saved files:** an old `intensity` is read into the member for its kind.

## Accumulation
- **What a script does:** `settings.accumulate = 64`. One call draws 64 samples and returns one picture.
- **What is averaged:** linear radiance, after resolve and scattering, before the tone map. Averaging after it would
  darken bright edges and change soft shadows. The cavity factor is averaged with it, in the unused fourth channel.
- **How:** a running sum in `rgba32float`, read from one texture and written to another, since blending into that
  format is an optional feature. The sum is divided by N in the tone map. A half-float sum would lose small steps
  after a few hundred samples. The two textures cost 32 bytes a pixel.
- **What each sample changes:**
  - the picture's position, by less than a pixel, which anti-aliases everything including cavity lines;
  - the shadow origin of each light with a size;
  - the directions AO looks in, and the rotation of the scattering taps.
- **Sample 0 changes nothing:** it uses the pixel's centre and the light's centre. So `accumulate = 1` is the ordinary
  frame, with no averaging pass. Ids, depth and normals are read from sample 0 and are identical for any N.
- **Determinism:** the offsets come from fixed low-discrepancy sequences, indexed by the sample's number and the
  light's place in the list. There is no clock and no stored random state. The same document and settings give the
  same bytes on the same machine and adapter, which the rules tests already check for single frames. Two adapters
  differ slightly, as now.
- **When the count resets:** it never has to within one call, because the document can't change during it.
  - A window that refines a still view needs the average kept between frames. The reset test already exists: if a
    frame would write any bytes or encode any bundle beyond its sample's own data, or change the environment or the
    size, start again. That average would belong to the document, not to the shared renderer. It isn't built until the
    window is.
- **With MSAA:** the two are independent. From about 16 samples the movement alone anti-aliases better than 4× MSAA,
  so `studio` uses one MSAA sample.
- **Submission:** one submit a sample, so that a long accumulation isn't one long GPU job, which Windows can stop.
- **No early stopping at first.** Stopping on a time limit would break determinism. Stopping on measured noise needs
  readbacks, and would be worth adding only if measurements show much waste.

## Cost
Today's frame, with the prepass, MSAA and one shadowed sun, read back with the picture and the ids. These are one run
each of the existing `forgedcc_render_times`, 100 boxes, an unchanged frame, 2026-12-17 (`renderMs`). C2's record has
whole calls at 1024² of 31 ms on WARP and 7.7 ms on the GPU, so this run was slower.

| | WARP, 512² | WARP, 1024² | RTX 5050, 1024² |
|---|---|---|---|
| One frame | 16 ms | 37 ms | 18 ms |
| 64 samples, estimated at 64 frames | under 1.1 s | under 2.4 s | under 1.2 s |

- The 64-sample row is an estimate. It overstates, because only the last sample is read back, and it leaves out the
  new passes.
- **AO, estimated:** about 12 texture reads a full-size pixel, counting its blur and the upsampling. The sun's filter
  already does 9 filtered comparisons a shaded pixel within the times above, so AO should cost about the same.
- **Cube shadows, estimated:** a light at 512² fills 1.6 million texels, against 4.2 million for the sun's map.
  Sixteen lights are six times the sun's map and up to 96 passes a sample. This is the likeliest cost to hurt on WARP,
  most of all with accumulation.
- **The implementation plan measures AO and one cube on WARP first,** before anything is built on them. If `inspect`
  at 512² takes more than about 50 ms on WARP after the first frame, its settings come down.

## What a CAD agent asks of a render
An agent has no window. It looks at PNGs of perhaps 512 to 1024 pixels and reads numbers from the result.

| Question | Answered by | State |
|---|---|---|
| Is this edge filleted or sharp? | cavity: a sharp edge is one thin line, a fillet a soft band or several faint lines | this plan |
| Where do parts meet, and is there a step? | AO, cavity and outlines | this plan; outlines a **Proposal** |
| Which part is this? | `idAt` and `objectOf` | exists |
| The same, from a picture | an id image in distinct colors, with a legend in the result | **Proposal 1** |
| Which face is this? | a face id output, naming the face by its datapath | **Proposal 2** |
| How deep is this pocket? | an orthographic view down the axis: the difference of two `depthAt` reads | exists |
| Did my edit change only what I meant? | a comparison of two results | **Proposal 3** |
| Do parts overlap or leave a gap? | a cut view shows it; UberTopo should answer it exactly | **Proposal 4** |
| Does the color I set look like that color? | the plain tone map | **Proposal 5** |

**Proposals:**
1. **Readable data pictures.** The id PNG stores ids as raw RGB, so ids 1, 2 and 3 are all almost black.
   `render-box-ids-warp_…` in `c:/dev/artifacts` looks entirely black. Give each id a distinct color from a fixed
   palette, with the legend in the result. Add a grey depth PNG with its range. Let scripts read normals as they read
   depth.
2. **Face ids and outlines.** A fourth prepass output, from a face number stored with each vertex, which works because
   each face has its own vertices. Outlines are then one full-screen pass that draws a line where the face, the object
   or the depth changes. They show tangent edges, which cavity can't.
3. **Comparing two renders.** A function that takes two results and returns the changed pixels, their bounds, the
   objects they belong to, and a picture of the difference. It compares ids, depth and normals, which are exact.
   Shaded pixels can change far from an edit, because the sun's map is refitted. The camera must be fixed, not framed.
4. **A cut view.** The camera's near plane cuts the model, and one pass fills the cut solids in their id colors.
   Counting how many solids contain each cut point shows where two overlap. No material program changes.
5. **The plain tone map and camera-fixed lights.** ACES shifts colors, so a chosen red doesn't come back as that red.
   Plain means exposure, a clip and sRGB. Lights that follow the camera make every view readable without lighting the
   scene.
6. **Spot lights,** for goal 1 rather than CAD. They reuse a point light's cube and add two angles.

**For basic PBR work,** this plan covers lighting, contact, soft shadows and skin-like materials. The largest gaps
left are image textures with UVs and normal maps (C4b), and glass. Neither is a framebuffer effect, and for most
product shots C4b matters more than scattering does.

## Later: the voxel radiance field
Not designed here. What must stay possible:
- **Environment light comes from one function,** so a field can replace its source without touching materials or
  networks.
- **Passes may be compute,** and may own resources that last between frames and belong to a document. The renderer is
  shared by every document in the process, so these can't live in it.
- **Bindings:** at least two sampled textures stay free after C4b.
- **AO's radius can shrink,** so that occlusion isn't counted twice.

## Testing
Every effect runs on WARP and on hardware, against a case that C++ can compute:

| Part | Case |
|---|---|
| Pipeline | every existing test unchanged; pictures byte for byte the same with all effects off |
| AO | a right-angled corner against rays cast in C++; an open plane gives 1; direct light unchanged |
| Point shadows | the sun's test: points deep in light and deep in shadow, across every cube face |
| Area lights | numerical integration over the light, for several roughnesses |
| Accumulation | N samples equal the mean in C++ of those N frames drawn one at a time; sample 0 equals the single frame |
| Scattering | an evenly lit plane stays as it was; a lit edge falls off as the profile says |
| Cavity, sharpening | no change on flat areas; the right sign on a convex and a concave edge; no overshoot |
| Data outputs | ids, depth and normals byte for byte the same with everything on |

## Rough order
1. **The pass list and the pool.** Today's passes move onto them, with the same pictures. Everything else depends on
   this, except 2.
2. **Readable data pictures** (Proposal 1). Independent and small.
3. **AO, cavity and sharpening,** with the new lighting struct, so programs change once. Outlines, the plain tone map
   and the camera lights go here if approved.
4. **Point light shadows.** After 3, which makes the lighting struct.
5. **Accumulation,** first with sub-pixel movement and AO. Needs 1.
6. **The light block, area lights and their soft shadows.** Needs 4 and 5.
7. **Scattering.** Needs 1 and 3. It is last because it touches the most: materials, nodes, the compiler and two
   passes.
8. **Passes from kits,** when a kit needs one.

## For forge-planner
- **Nothing is needed for lights.** At the pin, `props/units.h` already has Length, Angle, Illuminance,
  LuminousIntensity and Luminance, which cover every member above.
- **If face ids are approved:** a standard attribute name for "the face a vertex belongs to" in the render-geometry
  capability. One float per vertex holds a face number exactly up to 2^24. Until then forgedcc's own complex source
  supplies it.
- **For the strategy's §8:**
  - "encodes nothing" means no render bundle is encoded; an unchanged frame is still drawn and read back;
  - point lights already have `castShadows`, on by default and ignored.

## For ubertopo
- **If face ids are approved:** B3's render tessellation supplies the same attribute, and a way from that number to
  the face's persistent id.
- **Proposal:** a query for the clearance or overlap between two solids. A picture can suggest a gap. Only the kernel
  can say how big it is.

## Open questions for the owner
1. **Should the default picture stay as it is,** with effects only through settings and presets? Recommended: yes.
   Scripts and tests keep their pictures, and an agent asks for `inspect` by name.
2. **An area light's brightness: candela or nits?** Recommended: candela, so changing a light's size doesn't change
   how much it lights the scene. In nits, a bigger panel is a brighter lamp, as with a real screen.
3. **Should scattering wait until after C4b's image textures?** Recommended: yes. Skin, wax and marble need color maps
   to look right, and C4b helps every material. The other effects don't wait.
4. **Which proposals go in?** Recommended: 1, 2, 3 and 5 with the CAD effects, 6 with area lights, and 4 afterwards as
   a small plan of its own.
5. **Should render settings be saved in the document?** Recommended: not yet. They stay with the call until the window
   needs them.

## Claims to falsify
Marked **checked** where I tested it, **read** where I read it in the code, and **unchecked** where it rests on
general knowledge of graphics or WebGPU.
1. Copying a record into a uniform buffer between passes lets one bundle draw six cube faces, with each pass seeing
   its own record, on WARP and hardware. (unchecked)
2. A repeated call with N samples writes 0 bytes, since all its views were written before. (unchecked)
3. One bind group layout with 7 sampled textures serves every program, and leaves C4b enough. (limits checked; C4b's
   need unchecked)
4. The main fragment shader can upsample AO with its own depth well enough that silhouettes show no halo, with 4
   samples and with 1. (unchecked)
5. `SV_Position` in the fragment shader is the pixel's centre under MSAA, so it finds the right AO texel. (unchecked)
6. The scattering pass, drawing with the main pass's vertex shader, gets exactly equal depths. Slang 2026.23 writes no
   `@invariant`, even for a `precise` position. (the second part checked)
7. An area light's formula times the mean shadow from random origins looks right, including for a light that is partly
   hidden. (unchecked)
8. Linearly transformed cosines can be fitted to this renderer's GGX closely enough to test, and a polygon stands in
   for a disc or sphere. (unchecked)
9. 512² a cube face is enough for a room-sized scene, and a normal bias avoids both acne and detached shadows.
   (unchecked)
10. AO costs about what the sun's filter does on WARP, and `inspect` stays under 50 ms at 512². (estimate)
11. 64 samples at 1024² take a few seconds at most on WARP with one area light. (estimate)
12. Drawing with all effects off is byte for byte today's picture, even though every material program's text changes.
    (unchecked; the likeliest to break)
13. WARP gives the same bytes on every run on one machine. (the rules tests check it for single frames)
14. Cavity on 1-sample normals can be read by a vision model at 512 pixels, and tells a fillet from a sharp edge on
    faceted geometry. (unchecked; UberTopo has no fillet operator to try it with yet)
15. Adding inputs to the Principled node leaves saved networks valid without coredcc's upgrade hook. (read)
16. The near plane can serve as a section plane, and back faces give a correct cap on closed solids. (unchecked)
17. The ordered list is enough: no effect here, nor the voxel field, needs a pass at two places or a computed order.
    (unchecked)

## Pressure test
Pending.
