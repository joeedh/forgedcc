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

## The stages at a glance
Each row is one pull request. It leaves every test passing and is useful alone. Sizes are guesses in changed lines,
tests included.

| | Stage | Gives | Needs | Size |
|---|---|---|---|---|
| 1 | Pass list and target pool | less memory; a call without the picture; the base for the rest | — | 1,500 |
| 2a | Readable data | id colors and legend, depth PNG, normals and positions by pixel, the camera used | 1 | 1,100 |
| 2b | Views | named views, framing on an object, hiding, a sheet of views, back faces marked | 2a | 1,300 |
| 3a | One lighting struct, program versions, AO | ambient occlusion | 1, experiment 5 | 1,500 |
| 3b | Face ids, outlines, cavity, sharpening, plain tone map, presets | `inspect` | 2b, 3a | 1,700 |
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
  - The check: a program like the pressure test's `dump12` draws 8 cases and writes their five outputs. It runs before
    and after on one machine, and the files are compared. It becomes `forgedcc_render_dump` in stage 1.
- **Counts:** an unchanged frame writes 0 bytes and encodes no bundle. `tests/render/test_rules.cc` keeps every number
  it checks today.
- **Times:** `forgedcc_render_times` gains `--cores 3 --repeat 15` and prints the best and the median. A change is
  measured against the commit before it, in turns, at least 4 rounds. The machine's load is written beside the numbers.
  - No stage may slow the default frame on WARP at 512² by more than 3% at the median.
- **Settings** are checked in one place. An error says what is wrong and what to do: "The AO radius is -1. Use 0 for an
  automatic radius, or a length in scene units."
- **Scripts:** existing fields keep their names, meaning and defaults. New ones are plain members, so a script that
  doesn't know them sees today's behaviour.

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
struct PassUse { const char *target; UseKind kind; };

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

- `planFrame` touches no GPU, so it is tested without one. It walks the list backwards:
  - A pass runs if it is on and it makes or changes a target that an output or a later running pass uses.
  - A running pass that needs a target which nothing makes is an error that names both.
  - `Reads` of a target that nobody makes binds the target's 1×1 stand-in.
- `checkPasses` runs at startup. It refuses two makers of one target, a use before the target is made, and any change
  to `depth`, `normal`, `id` or (stage 3b) `face` after the prepass.
- `FrameContext` gives an `encode` the renderer, the cache, the view, the pool's views by target name, and the output
  counts.
- **This description is also the one that kits will fill in** (the design's item 10). Names are strings for that reason.
  Registration itself is not built.

### The passes in this stage
| Pass | Uses |
|---|---|
| `sun_shadow` | makes `sun_map` (not pooled) |
| `prepass` | makes `prepass_depth`, `depth`, `normal`, `id` |
| `main` | reads `sun_map`; makes `radiance` |
| `tone_map` | needs `radiance`; makes `tone_mapped`, `display` |

- The main pass's multisampled color and depth are its own targets, with a life of one pass.
- `prepass_depth` is stored only when a later pass uses it. Nothing does yet.

### The pool
- A texture is found by format, size, sample count and usage. Two targets share one when their lives don't overlap.
- A texture not used in 8 renders is destroyed, as material programs are.
- Bind groups made from pooled textures are kept with them and go with them.
- A change of size no longer destroys the old size's textures at once, so two documents with different sizes don't make
  textures on every call.
- **Memory:** the default frame drops from 92 to 72 bytes a pixel, because the prepass's targets aren't made.

### Settings and results
| Field | Where | Default | Meaning |
|---|---|---|---|
| `picture` | `RenderSettings` | true | Draw the picture. False skips the main pass, the programs and the environment. |
| `passes()` | `RenderResult` | | The names of the passes that ran, in order |

- `picture = false` with a `displayPath` is an error: "A picture file was asked for, but `picture` is false."
- `colorAt` returns −1 without a picture, as it does outside the image.
- `checkExposure` is skipped without a picture.

### Also in this stage
- The device asks for the adapter's `maxSampledTexturesPerShaderStage`, at most 48.
- **A saved document with lights, written by today's build,** goes into `tests/data/`, with its values in a text beside
  it, for stage 6a. It has to be made before the block changes: a sun of 50,000 lux, a point of 140 cd, an environment of
  3,000 nits, one light that doesn't cast, and one with an image path.

### Tests
- `pipeline_plan` (no GPU): each output alone and all together run the expected passes; an unused pass is skipped; a
  missing maker, a second maker and a late writer of `id` are refused with their names in the text.
- `pipeline_lives` (no GPU): targets share a texture only when their lives don't overlap.
- `render_picture_off`: ids equal the ones drawn with the picture, and no program is compiled.
- `render_pool`: alternating two sizes 20 times makes each texture once; a size not used for 8 renders is gone.
- `forgedcc_render_dump` before and after, as in "Rules for every stage".

### Risks
- Bundles hold bind group 0, so nothing in it may come from the pool. `pooled = false` says so, and `checkPasses` refuses
  a pooled target that a drawing pass binds through group 0.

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
| `settings.useCameraOf(result)` | | Copies it, so that a second render has the same view |

- **`idPngPath` keeps its raw ids.** A script may be decoding it. Its description points to `idColorsPath`.
- **The color of an id** depends only on the id: hue = fraction(id × 0.618034), with steps of lightness and saturation
  taken from the id. The background is black. Ids 1 to 4,096 all differ, and ids 1 to 64 differ from each other by at
  least 24 in some channel.
- **`positionAt`** uses the camera in doubles: the point on the pixel's ray whose distance along the view is the depth.
- `cameraTarget` is the point on the view axis at the depth of the scene's centre.

### Tests
- `output_id_colors` (no GPU): the two promises above.
- `output_depth_png` (no GPU): white and black are the reported depths, and the steps between are even.
- `scene_position`: for 200 pixels on a box 1 m away and on one 1 km away, `positionAt` is on the box's face within 1e-5
  of the distance.
- `scene_camera_again`: a framed render, then one with `useCameraOf`, are byte-identical.
- Node: each field and function from a script, and `legend()` against `objectOf`.

## Stage 2b: views

### Settings and functions
| Field or function | Default | Meaning |
|---|---|---|
| `settings.view` | "" | `front`, `back`, `left`, `right`, `top`, `bottom` or `iso`: an orthographic view that frames the scene. "" uses the other camera fields. |
| `settings.frameOn` | "" | An object to frame instead of the whole scene, as pointer text |
| `settings.hide(object)`, `settings.isolate(object)`, `settings.showAll()` | | Leave objects out of this render, or draw only the chosen ones |
| `settings.backFaces` | "hidden" | "marked" draws back faces in magenta |
| `forgedcc::renderSheet(host, settings, views)` | | Several views in one picture, `views` as "front, top, right, iso" |

- **Directions:** z is up and the front is towards −y, which `kFrameFrom` already assumes. `top` has +y up in the picture
  and `bottom` has −y up, so +x is to the right in both.
- `view` uses the settings' camera over the scene's. Together with `lookFrom` it is an error.
- **Hiding:** `RenderObject` gains `visible`. A hidden object keeps its slot and its mesh, so showing it again uploads
  nothing. It leaves the lists, the id table, the framing and the shadows.
  - The lists it was in are encoded again. No other bundle is.
  - A name that isn't an object in the scene is an error that names it.
- **A sheet** draws each view as a tile of the picture. The result's pixels cover the sheet, and `idAt`, `depthAt`,
  `positionAt` and the rest find the tile first. `result.tileAt(x, y)` names the view.
- **Back faces:** a pass kind `Back` in the main pass draws the lists again after the front faces, with front faces
  culled, in flat magenta, with the same depth test. It has a pipeline for 1 and for 4 samples. Material programs don't
  change.
  - Ids, depth and normals stay as they are. `result.backFacePixels` counts the marked pixels.
- **The `lookFrom` fix:** `render::lookAt` takes +y as up when the direction is nearly parallel to `up` (their unit
  vectors' product is over 0.999), as `frameAll` and the kit's `render.lookAt` do. If `up` is itself ±y, it takes +z.

### Effect on the rules
- `kPassKinds` grows from 4 to 6. With the defaults, nothing is encoded for the new kinds.

### Tests
- `world_lookat` (no GPU): straight down, straight up, and along `up` for the three axes give finite, rigid frames.
- `scene_views`: an L-shaped solid from each of the 7 views, against ids ray-cast in C++. It fills the picture within 2
  pixels of the margin.
- `scene_hide`: the picture equals one of a document without the object; the next frame with it shown uploads no mesh.
- `scene_back_faces`: a box with one face missing and one with a face turned over show magenta where C++ rays say so. A
  closed box gives the same bytes as with "hidden".
- `scene_sheet`: each tile equals its view drawn alone.

## Stage 3a: one lighting struct, program versions, AO

### What every material program calls
The generated text changes once, here, and then holds until after stage 7. `kCompilerVersion` becomes 3.

```slang
public struct Reaching { public float sun; public float ao; public float lights[kMaxPointLights]; };
public struct Lit { public float3 color; public float3 formula; public float3 shadowed; public float3 unshadowed; };

Lit litAt<let version : int>(VertexOut i)            // generated: evaluates the network, then
{                                                    //   Reaching r = reachingAt<version>(i);
    ...                                              //   sum.add(weight, litBy<version>(surface, r)); for each lobe
}
[shader("fragment")] float4 mainFragment(VertexOut i) : SV_Target { return oneTarget(litAt<kMain>(i)); }
```

- `reachingAt` works out the sun, each local light and AO once a fragment. It uses the mesh's own normal, not a lobe's.
- `formula`, `shadowed` and `unshadowed` stay zero until stage 6c. That stage adds an entry point with four targets and
  changes nothing else in the generated text.
- The fixed material in `mesh.slang` uses the same functions.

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

- **Two entry points in one module have not been tried.** They are a fifth text to measure before that row is chosen.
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
- **Bindings:** group 0 gains `ao` (7). It isn't pooled. It grows and doesn't shrink, and the shader gets the used size.
  A new texture re-encodes the prepass and main bundles once, through `viewGeneration_`.
- **`GpuView`** gains `ao[4]`: radius, strength, on, and the turn for the sample (stage 5). It becomes 1,008 bytes.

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

## Stage 3b: faces, lines, and the two presets

### Face ids
- **The attribute** is named `face`: one float a vertex, whole numbers from 0, −1 for no face, the same on a triangle's
  three vertices. Asking for it splits no vertices.
  - It is asked for as a name of the block's own, with componentCount 1 and fill −1, until coredcc has the role. **Nothing
    here waits for that pin.** Today it comes from forgedcc's own source for the complex, not through the capability.
- `RenderMesh` gains `faces`, empty or one a vertex. `complex_source.cc` fills it with the face's row, since every face
  already has its own vertices. A row over 2^24 gives −1, with a warning.
- A mesh without `faces` is drawn with −1 everywhere.
- **The prepass with faces** is a pass kind of its own, `PrepassFaces`, with a third vertex buffer and a fourth target,
  `face` (`r32uint`, the number plus 1, 0 for none). That is 20 of the 32 color bytes a sample.
  - It runs instead of `Prepass` when outlines are on or faces are asked for. The ordinary prepass is unchanged.
  - A mesh's face buffer is uploaded in the first frame that needs it, and is kept.
- **From number to name:** coredcc offers no method for it, so the geometry source does:
  `GeometrySource::facePath(lib, block, number)`. For a complex it is the block's path and `.faces["<key>"]`, with the key
  from UberTopo's `.id` column through `id_key`.
  - The result looks up every face seen in the picture when it is made, because a number is good only for that version of
    the geometry.
- `settings.faces` (false), `settings.faceColorsPath`, `result.faceAt(x, y)` (the path, "" for none).

### Outlines, cavity, sharpening
- **`lines`** needs `depth`, `normal`, `id`; reads `face`; makes `factor`, `r16float`, full size. The tone map reads
  `factor` and multiplies the tone-mapped color by it, before the sRGB encode. The background stays untouched.
- **Outline:** a pixel is on a line when its right, lower or diagonal neighbour has another object or face, or is further
  away than the surface's own slope explains. The nearer surface takes the line, so lines don't double.
  - Between two faces that meet at less than `outline.smoothAngle`, the line fades, and is gone at half that angle.
- **Cavity:** the change of normal across `width` pixels, with the sign from the positions. No effect across a jump in
  depth.
- **`sharpen`** makes the final display image from the encoded picture, 5 taps, limited to the range of those taps. When
  it is off, the tone map makes that image, as today.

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
- `scene_faces`: `faceAt` on each side of a box gives a path that resolves, and the six are different. After an edit that
  removes a face, the others keep their paths.
- `post_plain`: a red whose radiance is (0.8, 0.05, 0.05) comes back within 1 of 255.
- `scene_preset`: `inspect` sets exactly its fields; ids, depth and normals equal those without it.
- **Time:** `inspect` takes at most 50 ms at 512² on WARP, the median of 15 frames after the first, 3 cores, for the
  design's part and for 100 boxes.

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
- It works on the CPU, on what the results hold, and names what is missing: "The first render has no depth. Set
  `depth = true`."
- **Tests:** one box moved among ten gives its bounds and only its name; the same document drawn twice is `same`; a face
  triangulated another way is `same`.

## Stage 4a: groups of casters
Every later shadow stands on this stage, so its rules are exact.

### What changes
- **Lists stay as they are** for the prepass and the main pass: one a material program, with today's bundles and counts.
- **The shadow pass leaves the lists.** `RenderCache` gains `castGroups()`, and only shadow passes use them.
  `PassKind::Shadow` goes.
- **A group ignores materials,** because every caster is drawn with the same depth-only program.

```cpp
enum class CastKind : int32_t { Sun, Cube };          /* two pipelines, so two bundles */
struct CastGroup {
  litestl::util::Vector<DrawItem> items;              /* at most 16 */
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
- The cache makes its object bind group with the main layout's group 2. Dawn must accept it in `castLayout_`'s group 1,
  because the two bind group layouts are equal. If it doesn't, the cache makes a second bind group.

### Who is in a group
A caster is a visible object with triangles that isn't left out of shadows (stage 4b).

- **Grouping afresh:**
  1. An object whose longest side is over half the longest side of all casters' bounds gets a group of its own. Otherwise
     a floor would stretch its group over the whole scene.
  2. The others are sorted by the Morton code of their bounds' centre, 10 bits an axis over the casters' bounds, ties by
     id, and cut into runs of 16.
- **Between frames a group keeps its members.** Nothing is sorted when objects only move.
- **A new caster** joins the group with room whose bounds grow least in surface, or starts one.
- **When members change,** and only then, a fresh grouping is worked out beside the current one. It takes over if the
  current one has more than twice as many groups plus one, or more than twice the summed surface of the groups' bounds.
  - A group that comes out with the same signature as an old one keeps that one's bundles.

### What each event encodes
| Event | Prepass and main bundles | Shadow bundles, for each kind in use |
|---|---|---|
| Nothing changed | 0 | 0 |
| An object moved, any distance | 0 | 0 |
| A mesh edited in place | 0 | 0 |
| A mesh with new buffers | the lists that draw it | the groups that draw it |
| The object buffer grew | all | all |
| The material values' buffer grew | all | 0 (today: all) |
| The environment, the AO texture or the cubes were made again | all | 0 (today, for the environment: all) |
| An object added | its list | 1; or, if a fresh grouping takes over, every group with a new signature |
| An object removed or hidden | its list | 1, or 0 if its group is gone; or as above |
| An object left out of shadows, or put back | 0 | as removed, or as added |
| An object given another program | its old and its new list | 0 (today: both) |

- "All" means the bundles that the frame draws. A list or group out of view is encoded when it is next drawn.
- **The bytes stay small:** a moved object writes 176 bytes. If the fit of the sun's map changes, its matrix is written
  too, now 64 bytes instead of 992.
- `bundlesEncoded` counts shadow bundles, as today. In a scene with a shadowed sun, the first frame encodes one a group
  instead of one a list. No test checks that number now: the scene of `test_rules.cc` has no shadowed sun.
- New counts: `castGroups`, `castersDrawn` (objects times the maps that drew them), `shadowMaps`.
- **Moves make groups loose.** They stay correct, since the bounds are worked out each frame. They cull less until members
  change.

### What it does to the sun's map
- **The map holds the same bytes.** It keeps the largest depth at each texel, which doesn't depend on the order of the
  draws. A group is left out only when its bounds are wholly outside one side of the map's box. The sun keeps a pipeline of
  its own with today's depth bias, so the depths are the same.
- **The sun's fit doesn't change,** except that objects left out of shadows no longer extend its depth.
- **It is culled more finely than now.** Today the map draws whole lists. That should help in large scenes of which the
  view shows a part. In a small scene with everything in view there are more bundles and the same draws, so it may be a
  little slower. The limit is the 3% of "Rules for every stage".

### Uniform records
Cube faces (4b) and samples (5) need many records that one bundle reads in turn.
- `UniformRecords` holds a CPU copy, a GPU buffer of all records, and the small buffer that the bundles read.
- `set(i, bytes)` writes record i only when its bytes changed. `copyTo(encoder, i)` copies it on the GPU before a pass.
- The sun's map is its first user, with one record.

### Tests
- `cast_groups` (no GPU; the grouping is a plain function): 1,000 random boxes and a floor; every caster in exactly one
  group, none over 16, the floor alone; the same input gives the same groups; after 500 random moves, additions and
  removals the two limits still hold.
- `rules_cast`: every row of the table above, with a shadowed sun, 40 objects and two programs. A count that is too low
  fails as well.
- In `rules_cast`, each frame is also compared with one from a new cache, whose groups differ. They must be byte-identical.
- `forgedcc_render_dump` covers the sun. `test_renderer.cc`'s `shadow` case stays as it is.
- **Time:** the default frame within 3%, with 100 and with 1,000 boxes.

### Limits
- A single object is never split. A part made of one large mesh is drawn whole into every face it touches.
- Experiment 3 had its boxes in compact blocks already. A Morton order is a little looser.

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
- The pipeline culls no triangles, as the sun's, and has no depth bias.

### The fitted cube
For a light at p, and casters whose bounds have centre c and half diagonal r, with d = |c − p|:

- **If d > 1.5 r:** Z = (c − p) / d, X and Y across it, and k = 0.98 · √(d² − r²) / r, at most 1,000.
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
  sample, and the view's records. For one sized light and 64 samples that is 24 KB, and 64 views of 2,544 bytes.
- **Not tested.** Experiment 4 had a light that stood still. This is claim 6, and `soft_fit` in 6c tests it.

### The GPU's records
```cpp
struct GpuLight {            /* 128 bytes, 16 of them */
  float position[4];         /* relative to the camera's origin; w: 0 point, 1 rectangle, 2 disc, 3 sphere */
  float radiance[4];         /* w: its cube, or -1 */
  float right[4], up[4];     /* half the light's width and height; w: the spot's cosines (6b) */
  float toShadow[3][4];      /* M's rows; w: near, 2 / (N k), 1 / (N k) */
  float shadowOrigin[4];     /* p or p_s, relative to the camera's origin */
};
```
- `GpuView` becomes 2,544 bytes: 1,008 − 512 + 2,048. The struct is laid out whole now, so 6b and 6c don't change it.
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
| `cube_far` | the same part with the light 100 m away, where k is at its limit |
| `cube_room` | the 6 m room, with the light in the middle and 2 cm under the ceiling |
| `rules_lights` | the events of 4a's table with two casting lights; a moved light encodes nothing |
| `scene_shadows_off` | `castShadows` off, and an object left out, against rays |
| `renderkit_object_shadows` | the attachment saved, loaded, copied and undone in a bare Runtime |

- **Time:** one light adds at most 14 ms at 512² on WARP. 16 lights take at most 250 ms a frame at 512². Experiment 3
  gives about 11 ms (4 for the map, 7 or a little more for the taps) and 200 ms, under load.

## Stage 5: accumulated frames

### The frame
- `settings.accumulate` is 1 to 4,096, by default 1. `result.samples` says how many were drawn.
- For each sample: copy the sample's view record, run the per-sample passes, then `average`. One submit a sample.
- **All records are written before the first submit.** The view's `UniformRecords` has one of 2,544 bytes a sample, so 64
  samples hold 160 KB.
- `average` makes the running sum in `rgba32float`, with two textures that take turns, and a pair of `r32float` for
  `factor` when lines are on. The tone map then reads the sum over N.
- With N = 1 the pass doesn't exist, and the frame is today's, byte for byte.
- **N > 1 draws the main pass with 1 sample a pixel,** whatever `samples` says. The descriptions of both settings say so.
- Data outputs are copied in sample 0 and are the same for any N. When AO or lines are on, the prepass runs in every
  sample.

### What moves
- **The picture:** the projection shifts by (R2(i) − ½) pixels, where R2 is a low-discrepancy sequence in two dimensions.
  Sample 0 doesn't move.
- **AO:** the pattern's turn follows the sample's number.
- **Lights without a size keep their maps** from sample 0.
- The sequences live in `lights/samples`, depend only on the sample and the light's place in the list, and are tested
  without a GPU.

### Long calls
- The process waits for every 8th submit, so the GPU's queue stays short.
- A call that took over 10 s carries a warning that says what took the time and which setting to lower. *Provisional.*

### Tests
- `average_exact`: 7 samples, each also drawn alone with its shift, averaged in C++. The sums agree within 1e-5, relative.
- `average_one`: N = 1 is byte-identical to a render without the setting.
- `average_rules`: a repeated call with N = 16 writes 0 bytes and encodes nothing. One moved object writes 176 bytes.
- `average_data`: ids, depth and normals equal those for N = 1.
- `average_edge`: a slanted black and white edge at N = 64 is within 0.03 of its true coverage.
- `average_again`: two processes give the same bytes.
- **Time:** 64 samples with one shadowed point light at 512² take at most 1.5 s on WARP. *Provisional:* a sum of the parts
  in experiment 3.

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
- `render.light.newObject` keeps its inputs. `RenderSettings.sunIntensity` and `environmentIntensity` are relative units
  for lights from the settings, and don't change.

### Tests
- `renderkit_light_v1`: the document saved in stage 1 loads with the right value in the right member for each of its
  lights, nothing in `unread`, and no issue in the report. Saved again and loaded, it is the same.
- `renderkit_light_alias`: read, write and undo through `intensity`, for each kind, and after a change of kind.
- `scene_lights_v1`: that document draws the same bytes as lights made by today's commands with the same values.
- The existing tests that use `intensity` by path stay as they are, as the proof for scripts. New tests use the new names.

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
  within 1%. Highlights within experiment 1's worst error for that roughness, plus 0.02.
- `area_small`: a panel of 1 mm in candela matches a point light within 1%, straight ahead.
- `area_units`: the same panel in candela and in nits differs by at most 1 of 255. Switching, and undoing, gives the same
  stored bytes.
- `area_sides`: the four sides of a cube under a panel are lit, within 2% of integration where nothing blocks.
- `spot_edge`: the cone's edge lies where it should within a pixel.
- `renderkit_light_v2`: a document saved by 6a's build loads.
- **Time:** 16 rectangles with shadows in one frame at 512² on WARP take at most 400 ms. Experiment 3 gives about 180 ms
  with 1 tap, and 9 taps add about 100.

## Stage 6c: soft shadows of sized lights

### The passes
- When N > 1 and a casting light has a size, the main pass uses another entry point, `separateFragment`, with four
  `rgba16float` targets: `radiance`, `formula`, `shadowed`, `unshadowed`. That is exactly 32 color bytes a sample.
- It has its own pipelines and its own pass kind, `MainSeparate`, so switching between one frame and an accumulated one
  doesn't throw bundles away.
- `average` sums all four. The tone map's input is radiance / N + formula / N · shadowed / unshadowed, for each color
  channel. Where `unshadowed` is 0, the last factor is the share of visible samples, kept in `shadowed`'s fourth channel.

### What each sample adds, for a light and its point p_s
- v, from 0 to 1, is the visibility from the cube drawn at p_s, with one tap. D and S are the diffuse light and the
  highlight from p_s alone, with the whole light's power.
- Into `radiance`: the formula's diffuse light − D · (1 − v). This can be negative in one sample, so it isn't clamped
  there. The average is clamped at 0 once.
- Into `formula`: the formula's highlight. Into `shadowed`: S · v. Into `unshadowed`: S.
- p_s comes from a sequence over the light's surface. Sample 0 uses the light's centre.
- **All lights share the three targets.** The factor is then a ratio of sums over all lights. It hasn't been measured with
  more than one. If it fails, the fallback is the formula minus the blocked light for highlights of roughness 0.3 and
  above, where the design's own table found that accurate, and the ratio below.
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
- **Time:** 64 samples with 16 panels at 512² take at most 20 s on WARP. Experiment 3 gives 12 to 19 s, under load.

## Stage 6d: the HDR file and a transparent background
- `settings.hdrPath` writes the linear radiance before exposure and tone map, as Radiance `.hdr`, with the `stb` that is
  already vendored. With scene lights, the result says which EV100 the values were exposed by.
- `settings.transparent` (false): the background is drawn with alpha 0. The main pass already writes 1 for surfaces, and
  MSAA or the average turns the alpha into coverage.
  - The PNG has straight alpha, so the color is divided by the coverage before the tone map.
  - The `.hdr` format has no alpha, so both together give a warning.
- **Tests:** a written file read back by `readHdrFile` is within the format's 1% of the radiance; a slanted edge's alpha is
  its coverage, within 1/4 with MSAA and 0.03 at N = 64; the opaque picture is unchanged.

## Stage 7: shadows from the environment
*Provisional as a whole.*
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

## What these stages leave ready
- **For the cut view:** `visible`, the pass list, the back faces' pass kind and named views. The clip is left to its plan.
- **For scattering:** `litAt`, which can give the diffuse light apart from the rest; more entry points in a material's
  module; `prepass_depth`, kept when a pass uses it; and `id` for telling objects apart.
- **For passes from kits:** `PassDesc` with names, and the checks at startup. Not the registration.
- **For overlays:** a call without the picture skips the main pass and the programs; `prepass_depth`; a pass can clear and
  own its target.
- **For the voxel field:** environment light stays in one function. Group 0 uses 8 sampled textures after stage 7, of the
  48 that both adapters offer.

## For forge-planner
- Nothing is needed for any stage. `face` is a name of the block's own until the role is pinned.

## For ubertopo
- Nothing is needed. `facePath` uses `id_key` and the `.id` column, which are there at the pin.

## Claims to falsify
**Untested** means that it rests on reasoning only. "By reading" means that I read the code and ran nothing.

1. Drawing the casters in other groups and another order gives the same depth map, and leaving out a group whose bounds
   are outside the map changes no texel. So the sun's pictures stay byte-identical (4a). **Untested.**
2. Correctness never needs a fresh grouping, and an object that only moves never causes one (4a).
3. Every row of "What each event encodes" is right, also when two events fall in one frame (4a). **Untested.**
4. Dawn takes a bind group made with an equal layout from another pipeline layout (4a). **Untested.**
5. Groups of 16 in Morton order are nearly as good as the compact blocks of experiment 3 (4a). **Untested.**
6. The fitted cube works when the light's origin moves with each sample: each sample is right by itself, also across the
   limit of 1.5 r, and nothing but records is written (4b, 6c). **Untested.**
7. One set of three highlight targets is enough for several lights at once (6c). **Untested.**
8. The fit holds up to k = 1,000 in floats: the relative positions, M, and the cube's depth. Measured up to k of about 80.
9. 1.5 texels along the normal and half a texel of depth are enough with the GPU's own rasterizer, on both adapters, for
   cube faces, seams and grazing light. Measured on the CPU, and judged by eye in six pictures on each adapter.
10. A receiver outside the fitted +Z face is never wrongly lit, because no caster stands between it and the light (4b).
11. The mixed way for soft shadows is as good on the GPU, with half-float targets, as in doubles (6c). **Untested.**
12. Negative light in a half-float target and in its sum causes no trouble (6c). **Untested.**
13. One of the first three rows in 3a's table applies. **Open** until experiment 5.
14. Slang removes the code behind a compile-time `version`, and a module can hold several fragment entry points without
    slowing any of them (3a). **Untested.**
15. The generated text changes only in 3a. 6c adds an entry point and touches nothing else in it.
16. Eight sampled textures in group 0 leave enough for C4b on both adapters.
17. `bag()` leaves a version 1 `intensity` in `unread` with its value, and dropping it there loses nothing (6a). By
    reading.
18. A `Private` member without storage can be read and written by path, is undone, and stays out of saved files (6a). By
    reading.
19. An accessor's `save` makes the conversion between candela and nits undo to the same bytes (6b). By reading.
20. An older build keeps a light of a newer payload version as a placeholder and saves it unchanged (6a, 6b). By reading.
21. Looking up the paths of 10,000 faces takes at most 20 ms (3b). **Untested.**
22. The pool never hands out a texture that a kept bundle still draws from (1).
23. `planFrame`'s backward walk gives the right passes for every set of outputs and switches, including for a pass that
    only changes a target (1).
24. Hiding an object uploads nothing, now or when it is shown again (2b).
25. The back-face pass changes no pixel of a closed solid, with 1 and with 4 samples (2b). **Untested.**
26. The prepass with faces gives the same ids, depths and normals as the one without (3b).
27. No stage slows the default frame on WARP by more than 3%. **Untested.**
28. One submit a sample, with a wait every 8th, stays clear of Windows' limit on GPU jobs, also at 4096² (5). **Untested.**

## Pressure test
Not done yet.
