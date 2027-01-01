# Files and pixel data

What the output files hold, and how exact the values are.
What a render can be asked for in general, its settings and its result are in [Rendering from a script](../rendering.md).

## Readable outputs
- **Id colors.** A color depends only on its id, so two renders of one scene agree. Ids 1 to 64 differ from each
  other by at least 27 of 255 in some channel, and ids 1 to 4,096 all differ. The formula is in
  `render/output/readable.h`. `legend()` names the objects in the picture with their colors and ids; it agrees with
  `objectOf`.
- **The depth PNG** is grey with alpha. The nearest depth in the image is white and the farthest black, with even steps
  between them, so the depth of a grey value g is `depthPngFar − g / 255 × (depthPngFar − depthPngNear)`. The
  background is transparent. The PNG has 8 bits; for exact depths, read `depthAt` or the PFM.
- **`positionAt`** works in doubles from the camera: it is the point on the pixel's ray (through its centre) whose
  distance along the view direction is the depth. In a 256-pixel square image (`scene_position`), it is on a box's
  face within 1e-5 of the distance: the largest seen was 6e-7 on a box 1 km away and 5.1e-6 on one 1 m away. A
  smaller image is less exact on a near box, because the GPU places vertices on a grid of 1/256 of a pixel.
- **`cameraTarget`** returns a point on the view axis. The point has the same depth as the scene's centre, or lies at the
  near clip when the centre is behind the camera. `cameraUp` is the camera's own up, at right angles to its view.

## The `.hdr` file
`settings.hdrPath` writes the light of the picture itself, before it is turned into a picture: linear Rec. 709, without
the clipping and rounding of the PNG. Writing it changes no byte of the PNG written in the same call.
- **Under the scene's lights the values are exposed.** The lights are multiplied by the exposure before anything is
  drawn, so a value is nits / (1.2 · 2^EV100). `result.ev100` is that EV100, and `result.hdrToNits` is 1.2 · 2^EV100:
  multiply a value by it to get nits. A sky of 250 nits at EV100 7 is 1.63 in the file, and 1.63 × 153.6 is 250.
- **Under the settings' or the inspection lights** the values are in those lights' relative units, `exposure` isn't in
  them, and `hdrToNits` is 0.
- **What isn't in it:** `exposure`, the tone map, outlines, cavity, sharpening and the magenta of marked back faces, all
  of which come later. AO, shadows, `samples` and `accumulate` are in it.
- **Precision:** each channel is within 1% of the pixel's largest channel (the format keeps 8 bits a channel and one
  exponent a pixel, and rounds down).
- **The top of the range:** the renderer cuts radiance at 65,000. A warning counts the pixels that reach it: "12 pixels
  in the .hdr file are cut at about 65000, the most the renderer holds: their radiance is higher. Raise the EV100, or
  lower the lights, to keep it." In an accumulated frame a pixel counts when its average reaches the limit.
- The file has no alpha: see the next section. A path that can't be written is an error, and so is `hdrPath` with
  `picture` false. A sheet's file covers the whole sheet.

## A transparent background
`settings.transparent = true` draws the objects alone, to lay over something else. The environment isn't shown, also
when it is a picture, but it still lights the objects and is reflected in them.
- **The alpha** of a pixel is the share of it that objects cover: in steps of 1/4 with `samples` 4, 0 or 1 with
  `samples` 1, and in steps of 1/N with `accumulate` N. Use `accumulate` for smooth
  edges: at 64 samples the alpha along an edge is within 0.015 of the true coverage on average and 0.05 at worst, and
  with `samples` 4 within 0.09 and 0.22.
- **The color isn't multiplied by the alpha** (straight alpha, as PNG wants it), so the edge of a red object is red and
  not a dark red. Where the alpha is 0 the color is 0. Pixels that objects cover fully have the same bytes as without
  `transparent`.
- **Outlines** along the object's edge have the edge's alpha. In a single frame an outline is found at pixels' centres,
  so a pixel that objects cover only outside its centre shows their color without the line, as it does in the opaque
  picture. With `accumulate` the line keeps its color to the edge.
- **When back faces are marked,** they are drawn in opaque magenta.
- **With `hdrPath`** the `.hdr` has a black background, and its edge pixels are darker by what isn't covered. A warning
  says so.
- **Exposure:** the warning for an almost black or white picture (mean brightness under 2% or over 98%) looks at the
  objects alone.
- **Sheets** have alpha too, and their unused places are empty. **`compareRenders`** works as usual between two
  transparent renders. Between a transparent and an opaque one, the background counts as only shaded.
