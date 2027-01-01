# Color spaces

What the colors in forgedcc's documents and renderer mean. There is no color management yet. This page fixes
what stored values mean, so that color management can be added later without changing what files mean.

## Today
- **Working space:** the renderer shades in linear RGB with Rec. 709 (sRGB) primaries. Nothing else is
  supported, and no primaries are named in code.
- **Stored colors are linear Rec. 709.** This covers the render kit's `baseColor` and `emission` on
  `render.Material`, a light's `color`, and, from C4, the color literals in a shading network. glTF uses the
  same convention. If the working space ever differs, colors are converted to it at extraction; files don't
  change.
- **The environment image** is a Radiance `.hdr`, read as linear Rec. 709 (the format names no primaries).
- **Output:** tone mapping takes linear Rec. 709 in, then encodes sRGB for the PNG (`render/shaders/post.slang`).
  - The ACES fit (Stephen Hill's) has sRGB built into both ends: it goes from sRGB into the RRT's space and back.
    A later display transform for another display replaces it, rather than adding a step after it.
  - **The plain tone map** (`toneMap` "plain", stage 3b) is the exposure, a clip of each channel to 1, then the sRGB
    encode: a color comes back as it was given, as long as it is under 1. A radiance of (0.8, 0.05, 0.05) is shown
    as (231, 63, 63) (`post_plain`). It suits flat, even light such as the inspection lights; under bright light it
    clips highlights to white, where ACES rolls them off.
  - Outlines and cavity multiply the tone-mapped color before the encode, and the result is clipped to 1 again.
  - The exposure check in `host/render/document.cc` measures the PNG's luminance with Rec. 709 weights, weighted by
    the alpha when the background is transparent.
- **The `.hdr` output** (`hdrPath`, stage 6d) holds the values that the tone map takes as input. They are linear Rec. 709,
  with no sRGB encoding and no clipping below 65,000. The format names no primaries; the environment reader takes it back as the same colors.
  - Under the scene's lights the values are nits / (1.2 · 2^EV100), since lights are exposed before they are drawn.
    `result.hdrToNits` turns them back. Under the settings' lights they are relative, before `exposure`.
  - Each channel is rounded down, within 1/128 of the pixel's largest one.
- **Straight alpha** (`transparent`, stage 6d): the PNG's color is the surfaces' own, and its alpha the share of the pixel
  they cover. The main pass adds up color times coverage in linear light; `post.slang` divides by the coverage first,
  then tone-maps and encodes. So lay the PNG over a background in linear light (decode both, mix by the alpha, encode)
  to get the edges of the opaque picture: the same with the plain tone map, and close with
  the others, which map the mix and not its parts. Programs that mix the encoded values draw slightly darker edges.
- **coredcc's `color` socket** (step 6, planned) holds RGB values in the host's working space, and carries no other color information. Its
  conversion from color to float uses luminance weights that are a setting (`SocketTypeRegistry`, default Rec.
  709). A shader takes them as a uniform; they aren't part of a network's structure.

## For C4 (forge-planner's suggestion, 2026-12-13; not yet decided)
- The image block gets a color-space field in its first version, even if it has only three values: sRGB, linear
  Rec. 709, and "not a color" (normal maps, roughness and other data). A data texture that is converted as a
  color breaks silently.
- The model discussed with the owner: one working space for the whole document and renderer, not one per
  network, with conversions only at the edges. Those edges are textures in, stored colors in, color pickers both
  ways, and the display transform out.
