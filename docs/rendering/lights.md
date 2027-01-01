# Lights and shadows

The scene's lights, their sizes and shadows, and the average of many samples, which softens shadows and edges. Light that goes from surface to surface has
a guide of its own, [Bounced light](bounced-light.md).
What a render can be asked for in general, its settings and its result are in [Rendering from a script](../rendering.md).

## The scene's lights
- **Each kind has its own member, in its own unit:**

  | Kind | Member | Unit | Default |
  |---|---|---|---|
  | sun | `illuminance` | lux | 100,000 (direct sunlight) |
  | point, spot | `luminousIntensity` | candela | 1,000 (a 100 W bulb is about 140) |
  | area | `luminousIntensity`, or `luminance` with `brightnessIn` nits | candela, or nits | 1,000 cd |
  | environment | `luminance` | nits (cd/m²) | 5,000 (a clear sky) |

  Changing a light's `kind` keeps all three, so a sun turned into a point light and back keeps its lux.
- **At most 16** point, area and spot lights together are drawn; a warning names each light left out.
- **`intensity` still works** for reading and writing: `lights["Sun"].intensity` is the member for the light's kind.
  Undo puts back all three members. The catalog and the property window don't show it; use the members.
- **Files saved with light payload version 1** stored a single `intensity` for each light. Loading such a file puts
  that `intensity` into the member that matches the light's kind, and the picture is the same. Version 2 files, from before lights had sizes, draw the same picture too.
  Saved again, a file is version 3, which an older forgedcc keeps as a placeholder and doesn't draw.

## Area lights and spots
- **An area light** (`kind` area) is a panel: `shape` rectangle, of `width` by `height`, or disc, with `width` as its
  diameter. It shines from one side, along its object's −z, as a sun and a spot do. A new one is 1 m square and shines
  down.
- **Candela or nits:** `brightnessIn` says which member counts.
  - In candela (the default), `luminousIntensity` is the light straight ahead of the panel, seen from far away. A larger
    panel gives the same light, softer.
  - In nits, `luminance` is how bright the panel's surface is. A larger panel gives more light.
  - Changing `brightnessIn` converts by the panel's area, so the picture stays the same. Undo puts back the exact values.
- **`radius`** makes a point light a sphere. Its candela stay, so only the highlights and the light nearby change.
- **A spot** shines in a cone. `spotAngle` sets the cone's full angle from edge to edge (default 0.8 radians, 46°).
  `spotBlend` sets what fraction of that angle, measured inwards from the edge, fades out (default 0.15; 0 gives a sharp edge). `radius` works for it too.
- **Lengths are in metres** for a script, whatever unit the scene shows.
- **The object's scale changes neither size nor direction,** except that mirroring it along z turns the light round.
- **What the picture shows:** the light on surfaces and the light's reflection in them. The panel or sphere itself isn't
  drawn: put an object with an emissive material there to see one, and leave it out of the shadows.
- **Highlights are approximate.** Diffuse light is within 0.3% of the exact value seen from above and within 7% at
  grazing angles. A highlight keeps its shape best on smooth surfaces. On rough ones, single points at grazing angles are
  off by up to about a third of a full highlight.
- **No size:** a panel without a width or height is left out with the warning "An area light needs a width above 0. Use
  a point light for a light without a size."
- **`angle`** is a sun's whole width in the sky, in radians, from 0 to 0.17 (10°). The real sun's is about 0.0093. It
  softens the sun's shadow in accumulated frames ("Soft shadows"); the sun's light and highlights stay those of a point.

## Shadows
- **Which lights cast:** the scene's sun and each of its point, area and spot lights (up to 16), while the light's `castShadows` is
  on, which is the default. The settings' sun casts while `sunShadowed` is on; the settings have no point lights.
- **Older scenes with point lights look different** from stage 4b of the renderer's pipeline on: their point lights
  cast shadows now. A saved light keeps its `castShadows`, so one switched off stays off.
- **Leaving an object out:** `render.object.setCastShadows(object, castShadows)` (undoable) leaves an object out of
  every light's shadows, the sun's too, or lets it cast again. It still receives shadows. It is kept with the object
  as the attachment `render.ObjectShadows`, copied with it and saved.
- **A point light's cube** is fitted to the objects that cast: when the light stands well outside them, its faces'
  texels are spent on them, so a small part far away still gets sharp shadows. A light among them (a room's lamp)
  gets a plain cube. A spot's cube follows its cone when that is narrower. `pointShadowSize` sets its faces' size. At 2048 a light's cube takes 16 times the memory of one
  at 512: 100 MB against 6 MB.
- **Where a light with a size can leak:** a surface that faces away from the light's centre but still sees part of the
  light gets that part without a shadow in a single frame, even when something blocks it. The shadows come from the
  centre, so they can't say which part is blocked. Accumulating samples mends it: on a blocked surface of that kind, where
  one frame shows all of the panel's light, 4 samples left 22% of it on average and 16 left none (`soft_leak`).
- **The warning** "The shadows of 'Lamp' are too coarse for small parts. Raise pointShadowSize to 2048, or move the
  light closer." comes when a texel is over a fiftieth of the smallest object in view, for at most 3 lights. The limit
  is provisional.

## The sun on wide ground
One shadow map for a terrain of 2 km has texels of 1.4 m. With a low sun that gives dark patches on roads and ground, and thin shadows are missing.
So the map is split in four, each part for a range of distances from the camera, where one map would be too coarse.
- **`settings.sunShadowSplit`** is "auto", "always" or "never". `result.sunShadowMaps` says what was done: 1 or 4, or 0 without a shadow from the sun.
  - **"auto"**, the default, splits the map when a shadow's texel would be longer than about 6 pixels on the ground next to the camera. It does so on
    large terrain, and also for a room or a small object on a wide floor when the sun is low. Small scenes stay as they were.
  - **"never"** gives the pictures from before this setting (2026-12-26).
- **In an animation, give "always" or "never".** While a camera flies towards the ground, "auto" changes its mind at one frame, and up to about 5% of the pixels
  change their color a little there. The parts themselves hold still while the camera moves.
- **The table shows how splitting changes shadow errors** on a tile of 2 km, seen from 4 m above its road. The numbers are shares of the ground that faces the sun:

  | Sun | Wrongly dark, one map | Split | Wrongly lit, one map | Split |
  |---|---|---|---|---|
  | 5° | 22.8% | 0.3% | 13.6% | 0.1% |
  | 10° | 15.4% | 0.1% | 5.8% | 0.05% |
  | 20° | 0.5% | 0.02% | 0.6% | 0.01% |

- **What stays:** where two parts meet, the soft edge of a shadow gets wider in one step. It shows on ground that a very low sun only grazes.
- **Cost:** no memory. On the processor 0.2 ms for that tile and 8 ms more for 10,000 objects, for each picture, and up to four times as many casters drawn.
  After an edit of a mesh of 340,000 triangles, 6 ms once.

## Accumulated frames
- **What it does:** `settings.accumulate = 64` draws 64 samples in one call and returns their average. Each sample
  moves the picture by less than a pixel and turns AO's directions; the average is taken of the light before the tone
  map, and of the lines' factor. Edges, outlines, cavity and AO come out smooth. `result.samples` says how many were
  drawn.
- **It replaces `samples`:** above 1, the main pass takes one sample a pixel. At 64 samples, the pixels along an edge
  are within about 0.015 of their true coverage on average and 0.05 at worst; a single sample is off by 0.2 on average.
- **Data are sample 0's:** ids, depth, normals, faces, the back faces marked and AO's output are the same bytes for any
  `accumulate`, and `positionAt` and `faceAt` agree with a single frame.
- **Shadows of lights with a size are soft,** and so is that of a sun with an angle: see "Soft shadows". Every other
  light's shadow map is drawn once, in sample 0, and every sample uses it.
- **The same bytes:** the samples follow fixed sequences, with no clock, so a document and its settings give the same
  picture in another process on the same adapter.
- **How long:** a sample costs about half a single frame, since it has no multisampling. Measured at 512² with 100
  boxes, 64 samples take 0.6 s on WARP (0.87 s with a shadowed point light) and 7.5 ms on an RTX 5050. At 4096² with
  1,000 boxes and AO, 64 samples take 16.6 s on WARP and 1.3 s on the RTX 5050.
- **When the samples take more than 10 s,** the result has a warning such as this: "Accumulating 64 samples at 4096x4096
  takes about 16.6 s, 260 ms a sample. Lower accumulate, or the picture's size, to make it quicker." The 10 s limit is provisional. The first call of
  a kind can take longer than it says: the graphics driver compiles shaders at their first draw, which isn't counted, as
  fewer samples wouldn't shorten it.
  With 2 or 3 samples it never comes, as with a single frame: too few to tell drawing from that compiling.
- **Memory:** the sums take 32 bytes a pixel, 40 with outlines or cavity, and the multisampled targets (48 bytes a
  pixel) are not made. The default frame's targets take 48 bytes a pixel accumulated, against 68 for a single frame.

## Soft shadows
Accumulate samples to get them: `settings.accumulate = 64`. In a single frame every shadow is sharp, cast from the light's
centre.
- **Which lights:** area lights, point lights and spots with a `radius`, and a sun with an `angle`, while they cast shadows.
  Each sample casts the shadow from another point of the light.
- **How many samples:** 16 show where a shadow is soft, with visible steps; 64 are good for most pictures; 256 for wide
  shadows and for sharp reflections of a blocked light. Those reflections converge slowest: with roughness 0.05 and 64
  samples, single pixels at the shadow's edge are off by up to about 0.6 of the light, and the error over a floor is 0.11
  (rms). From roughness 0.2 up it is 0.04 or less.
- **No noise without a shadow:** a lit surface gets the light's formula, as in a single frame. Only blocked light comes from
  the samples.
- **A sun's shadow** fades over 2 · h · tan(angle / 2), h being the distance from the edge that casts it. At 0.0093 that
  is 9 mm for each metre.
- **Close to a light,** nearer than √(area / samples), a blocked surface can be slightly too light. More samples shrink
  that.
- A spot's `radius` does not change how sharp the cone's edge is; only `spotBlend` does. The cone is cast from the light's centre.
- **Cost for each light and sample,** at 512² with 100 boxes, on top of a sample without lights (10 ms on WARP): about 9 ms
  for a rectangle, 12 for a disc and 13 for a sphere, or about 0.1 ms each on an RTX 5050. So 64 samples take:

  | | No light | 1 rectangle | 16 rectangles | 16 discs | 16 spheres |
  |---|---|---|---|---|---|
  | WARP | 0.65 s | 1.4 s | 9.9 s | 13.1 s | 14.1 s |
  | RTX 5050 | 8.6 ms | 17 ms | 115 ms | 112 ms | 114 ms |

  These are from a day when this machine's WARP was fast; on a slow day it takes about 2.3 times as long.
- **Memory:** 168 bytes a pixel with a soft light that has a size, against 48 for other accumulated frames: 2.6 GB at
  4096². A sun's angle adds nothing.
- **The warning** "16 lights with a size and 64 samples: every sample works each of them out, which can be slow. Lower
  accumulate, or give fewer lights a size, to make it quicker." comes when lights times samples is over 256.

## Shadows from the environment
`settings.environmentShadows = true`, with `accumulate` above 1: objects darken each other's diffuse light from the
environment, at any distance.
- **How:** each sample picks one direction into the environment, a bright part more often than a dark one, and draws a
  shadow map along it. The diffuse light is the environment's, less what the samples found blocked.
- AO estimates sky visibility from nearby geometry only. These shadows measure that visibility, so AO no
  longer darkens the diffuse light. It still darkens the environment's highlights, which have no shadows of their own.
- **How many samples:** 64 show the shadows with faint steps in them, and 256 are smooth. The error next to a block on a
  floor under an even sky, as a share of the open floor's light:

  | Samples | A typical point (rms) | The worst point |
  |---|---|---|
  | 16 | 0.04 | 0.23 |
  | 64 | 0.018 | 0.10 |
  | 256 | 0.006 | 0.03 |

- **Noise appears only in shadows.** Where nothing stands over a surface, the setting changes nothing.
- **A sun in the environment's picture** casts a shadow, as sharp as the sun is small there. Pictures wider than 1,024
  columns are halved for this until they fit, so a smaller sun counts as 0.35° to 0.7° wide. The diffuse light itself comes
  from nine harmonics, as without the setting. So where all of a small sun is blocked, a few percent of its light can be
  left, or be missing from other lights there.
- **Thin sheets** (surfaces without thickness) let environment light through to a shading normal that leans away from the
  sheet. The sun's shadows behave the same way.
- **Objects left out of shadows** (`render.object.setCastShadows`) are left out of these too.
- **In a single frame** it does nothing. The warning "environmentShadows does nothing in a single frame. Set accumulate to
  64 or more to see shadows from the environment." comes when the script set it, not when the preset "studio" did.
- **With bounced light** it is ignored, and there is no such warning: [that light](bounced-light.md) has the sky's shadows in it, also in a single frame.
- **Cost:** for each sample, at 512², about 3 ms with 100 boxes and 10 ms with 1,000 on WARP, and 0.04 and 0.5 ms on an
  RTX 5050. So the whole frame takes, without and with the setting:

  | Boxes | Samples | WARP | RTX 5050 |
  |---|---|---|---|
  | 100 | 64 | 0.60 s, 0.79 s | 7 ms, 10 ms |
  | 100 | 256 | 2.4 s, 3.0 s | 26 ms, 37 ms |
  | 1,000 | 64 | 1.3 s, 1.9 s | 28 ms, 61 ms |
  | 1,000 | 256 | 4.9 s, 7.5 s | 100 ms, 234 ms |
