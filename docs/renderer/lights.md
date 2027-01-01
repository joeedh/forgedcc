# Lights

## The block `render.Light`
- `illuminance` (sun, lux), `luminousIntensity` (point, spot, area in candela), `luminance` (environment, area in
  nits) are separate, so changing `kind` never turns lux into candela.
- `intensity` is a member without storage, for scripts: it reads and writes the kind's member, and its undo keeps all
  three. It, `kind` and the three post a change of the whole block, so watchers of one name hear a write to another.
- Payload version 1 had one `intensity`; 2 split it; 3 added sizes. An older build keeps a newer light as a
  placeholder.
- Changing `brightnessIn` converts through the light's area. Lengths are stored in metres.
- The object's scale changes neither a light's size nor its direction (mirroring along z turns it round). The panel or
  sphere itself isn't drawn.

## The GPU's records
`GpuLight` and `GpuView` in `gpu_data.h`, mirrored in `shaders/frame.slang`.

## Lights with a size
- Linearly transformed cosines, from a 64² table of the fitted lobe's two widths, skew and angle
  (`lights/area_table.h`, made by `tools/fit_ltc`). A 64² table is accurate enough only because it stores these values
  (not the inverse matrix); see [experiment 1](../research/renderer-pipeline/experiments.md). Run the fit again when the lobe changes.
- The strength is F0·A + B from `brdfLut`.
- Diffuse light is the form factor times baseColor·(1 − metallic)·(1 − F), with F taken once toward the light's mean
  direction: off by at most 7% at grazing views.
- A disc is a polygon of 8 sides, 16 or 24 as roughness falls (24 below 0.15).
- A sphere is the disc of its outline seen from the point.
- The polygon is clipped at the surface's horizon as well as the lobe's.
- A light without a size takes the point light code and gives its bytes.
- In one frame the shadow is cast from the light's centre.

## A normal that a network bends
Principled BSDF's Normal can be linked, usually to a Normal Map or a Bump. The surface then has two normals: `Surface::normal`, which the light
falls on, and `Surface::own`, the real surface's. `Surface::bent` says so. It is a constant in a program's text, so other programs pay
nothing for the rules below. The plan is `docs/plans/2026-12-26-normal-and-height-maps.md`, sections 1 to 7.

- **`relief.slang`** makes the normal, and only networks with relief import it.
  - A map's color becomes a slope along the surface. Slopes add up, so blended sides and Strength are sums and products.
  - The directions come from the derivatives of the position and of the place in the image. There are no stored tangents.
  - `render/network/relief.cc` finds the Image Texture nodes behind a Normal Map's Color; the first one's projection gives the directions.
  - `bentTo` turns a normal that faces away from the camera back until it doesn't.
- **Relief smaller than a pixel makes the surface rougher** (`roughened` in `relief.slang`). A mipmap averages the map's normals, and the
  shorter the average, the more they differed (Toksvig, 2005).
  - With L the average's length and alpha the roughness squared, alpha² becomes alpha² + 2 · strength² · (1 − L) / L, at most 1.
  - The first 0.004 of 1 − L is ignored, because the normals of an 8-bit map aren't exactly 1 long. The rest counts from 0 at full size to
    all of it at the first mipmap, so close up the roughness is exactly the material's.
  - It applies when the map's Color comes straight from an Image Texture, and its Normal reaches Principled directly or through the Normal of
    Bumps. `lostBehind` in `render/network/relief.cc` decides. With `blend`, each side's part counts by its weight.
  - A Bump adds nothing, and a network without a Normal Map keeps its text.
  - Mipmaps of 8-bit maps are 8-bit too, and the two adapters round them differently. For gentle relief on polished metal the highlight
    differs by that: `tests/render/relief/test_distance.cc` has the same case with 16 bits, where they agree.
- **`bump.slang`** makes the normal from heights, and only networks with a Bump node import it.
  - The compiler (`bump()` in `render/network/emit.cc`) writes the nodes behind Height four more times, reading places half a step to
    each side along two directions on the surface. The differences are the slope, which adds to the linked Normal's.
  - What moves: Geometry's Position and Object Position, UVs, and the unlinked Vectors of Image Texture and Noise. Nodes that don't
    depend on these are written once. A Bump behind another Bump's Height counts as constant.
  - A moved read of an image uses the same binding. It keeps the sides of Box projection, the mipmap and whether the place is outside a
    Clip image, so none of them makes an edge.
  - The step (`stepOf`) is the same both ways: the longer axis of the pixel on the surface, but at least a texel of the finest image
    behind Height and at most 256 pixels. An image whose place doesn't change along the surface asks for no step.
  - Moves are counted in pixels on the screen, so whatever changes evenly over a triangle moves by its own derivatives.
  - Close up, with several pixels to a texel, the slope can jump by 2 to 5% of its size from one pixel to the next. WARP filters an
    image in steps of 1/256 of a texel, and the hardware adapter also rounds the result to half floats, which shows most in heights
    that change little from texel to texel.
  - Heights or a Distance that aren't finite give no relief.
  - Each image behind Height adds 28 lines to a program, and a frame that compiles eight of them takes about twice as long as one with
    none. `forgedcc_relief_times` measures what a frame costs.
- **The sun, points and spots:** `aboveHorizon` is 0 for light from behind the real surface or the relief, and fades near the horizon.
- **The environment's highlight** fades by (1 + r·own)² where the reflection points below the real surface.
- **Bounced light** was gathered for the own normal. The environment's part of it is corrected to the bent one, never below 0.
- **Shadows from the environment:** a sample from below the real surface gives no light.
- **Lights with a size have no such rule.** They light the bent normal as if the surface under it weren't there, so relief on a closed
  object is too bright where a large panel is partly below its horizon. The rule that the plan had, a share taken from the part of the light
  that is above the horizon, missed the plan's limit of 20%. Against integration, it was off by more than that in 18% of the cases
  with a panel at least as large as its distance, and by 14 times at worst.
- **Shadow lookups, AO, scattering's blur and the data outputs** use the own normal.
- **The fixed material** has no Normal, and neither do cut faces.
