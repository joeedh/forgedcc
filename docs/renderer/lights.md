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
  (`lights/area_table.h`, made by `tools/fit_ltc`). Storing these, not the inverse matrix, is what makes 64² enough
  ([experiment 1](../research/renderer-pipeline/experiments.md)). Run the fit again when the lobe changes.
- The strength is F0·A + B from `brdfLut`.
- Diffuse light is the form factor times baseColor·(1 − metallic)·(1 − F), with F taken once toward the light's mean
  direction: off by at most 7% at grazing views.
- A disc is a polygon of 8 sides, 16 or 24 as roughness falls (24 below 0.15).
- A sphere is the disc of its outline seen from the point.
- The polygon is clipped at the surface's horizon as well as the lobe's.
- A light without a size takes the point light code and gives its bytes.
- In one frame the shadow is cast from the light's centre.
