# Comparing renders

How to find out what an edit changed in a picture.
What a render can be asked for in general, its settings and its result are in [Rendering from a script](../rendering.md).

## Comparing two renders
`forgedcc::compareRenders(before, after)` (`fd.compareRenders` from TypeScript) says what an edit changed. It returns
a `forgedcc::RenderDifference`, worked out on the CPU from what the two results hold.

| Field or method | Meaning |
|---|---|
| `status` | Whether it could compare; its message says what to fix |
| `same` | No pixel's object, copy, face, depth or normal changed. Pixels that only changed color don't count |
| `changedPixels` | How many pixels changed that way |
| `left`, `top`, `right`, `bottom` | Their bounds, in pixels from the top left, inclusive; all −1 when none changed |
| `shadedPixels` | Pixels where only the color changed |
| `objects()` | The objects at the changed pixels, in either render, as pointer text, sorted |
| `faces()` | The faces there, as `faceAt` names them, sorted; empty without `faces` |
| `writePicture(path)` | A PNG of the later picture in grey, with changed pixels in orange and color-only changes in blue |

- **One document, before and after an edit.** Objects are compared by name (their pointer text), and so are faces,
  not by number. A block's name is its id, which another document doesn't share. Two documents built the same way
  therefore differ at every pixel.
- **The same camera.** Render the second with `settings.useCameraOf(first)`. Otherwise an edit that moves the scene's
  bounds would reframe it. Two cameras that differ in any bit are refused: "The two renders have different cameras.
  Set the second with useCameraOf(first)." Different sizes and sheets are refused too.
- **What both results need:** `ids`, `depth` and `normals`. A missing one is named, as "The first render has no
  depth. Set `depth = true`." Faces and the picture are compared when both results have them. A comparison also fails with an error if
  only one of the two results has faces, or only one has the picture. The error names the missing setting.
- **A pixel changed** when:
  - its object or face is another one, or another copy in an object with [many copies](surfaces.md#many-copies-in-one-object). Copies
    are known by their keys, so another order of the list is no change. Like faces, they need `faces` in both results;
  - its normal moved by more than 0.001 in some component;
  - or its point moved along the surface's normal by more than 1/32 of the pixel's footprint (its width in the world
    at that depth).
- **What stays the same.**
  - A face triangulated another way moves the depth by up to 1/76 of a footprint along the view, but under 1/346
    along the normal. So it is the same.
  - A pixel that only shows the neighbouring face across an edge that moved by a hair isn't a change either. "By a
    hair" means the depth agrees to 1/32 of a footprint and each surface is next to the pixel in the other render.
    Another triangulation flips such pixels.
- **What it can't see.**
  - A surface that moves by less than 1/32 of a pixel. At 512 × 384 a pixel of the design's 200 mm part is about
    0.5 mm, so a 0.1 mm step is found.
  - Where a surface is seen almost edge-on, the angle is counted as at least 1/64, so its depth must move by about 2
    footprints there.
  - Where two faces meet at a shallow angle, the edge between them can move by up to a pixel unseen, as long as their
    depths there stay within 1/32 of a footprint.
- **Shaded pixels** can be anywhere: moving an object refits the sun's shadow map, and a material edit changes color
  only. A material edit is `same`, with `shadedPixels` above 0.
- **Bounced light** changes the color of a large part of the picture when one object moves. Compare with it off: see
  [the numbers](bounced-light.md#comparing-two-renders).
- **Averaged normals** ([the guide](smooth-shading.md)) make the changed region a little larger: an edited face also turns the normals of the faces it is averaged
  with. Nothing further away changes.
- **AO's automatic radius** follows the scene's bounds, so set `ao.radius` when comparing with AO on.
