# Readable data

What these give a script is in [rendering.md](../rendering.md). This is how they decide.

## Id colors (`output/readable.h`)
The color depends only on the id; the background is black. With b = (id / 64) mod 64 and whole divisions:
- hue = fraction(id × 0.618034)
- lightness = {0.41, 0.51, 0.60, 0.71}[id mod 4] ± 0.012 × (b mod 8): plus for 0.41, minus for the others
- saturation = {0.90, 0.79, 0.52}[(id / 4) mod 3] − 0.02 × (b / 8)

Ids 1 to 64 differ by at least 27 in some channel, and ids 1 to 4,096 all differ. Obvious tables fail this.

## Cameras and views
- `useCameraOf` keeps the exact camera matrix beside eye, target and up: working it out again can change last bits.
- z is up and the front is towards −y.
- A named view frames the eight corners of the bounds; `frameAll` frames a sphere.
- A hidden object keeps its slot and mesh, so showing it uploads nothing.

## Back faces
- A pass after the prepass marks where a back face is nearer, with a small depth bias.
- **A mark is drawn only as part of a whole 2×2 square.** T-junctions leave one-pixel cracks that no bias closes
  ([B1](../research/renderer-pipeline/results-stages-1-2.md)).

## Faces
- The prepass with faces gives the same bytes as the plain one (`render_faces_prepass`).
- All faces seen are named when the result is made, since a number is good only for that geometry version.

## Lines
- Where two pixels don't lie on one surface, the nearer takes the line. On one surface, a change of face gets a line that
  fades with the smooth angle.
- **The planes are the triangles' own.** The prepass with face numbers writes each pixel's triangle normal, packed in 32
  bits (`packPlane` in `mesh.slang`). Shading normals lean away from it on smooth meshes. So this prepass also runs for
  the cavity alone.
- **One surface** (`planesReach`): on a plane, 1 / depth changes evenly across the picture (in an orthographic view, the
  depth does). The change between two pixels must lie between what their planes give, and those of the first pixel's 8
  neighbours that join it at less than 20°. There is room for 0.05 pixels, and for a millionth of the depth, for rounding.
  - A triangle narrower than a pixel may have no pixel to give its plane. So on one object a small offset also passes, in
    proportion to the neighbours' tilt.
- **Behind a crest** (`behindCrest`): the camera sees the ground just in front of a crest edge-on, so the plane of that
  ground reaches nearly any depth behind the crest. If the depth grows by over 3 pixels more than the planes on the far side explain, it is a step.
- **The steps between pixels come from the matrix's rows.** Differences of two points far from the camera are rounded too
  much: a box turned black in a far orthographic view (`bent_far`).
- **What it misses:** steps under a pixel deep at the crests of gentle ground, and some where both surfaces are seen edge-on.
  How it was measured: [the plan](../plans/2026-12-28-shading-bent-meshes/outcome.md#stage-1-the-line-rule).
- Another copy of a list counts as another object ([copies.md](copies.md#which-copy-is-at-a-pixel)).
- Widths are pixels at a height of 512 and scale with the picture. Large widths are slow on WARP.

## Comparing two renders (`host/render/compare.h`)
- Ids, faces and copies compare by name, so only renders of one document, before and after an edit.
- **The comparison reports a changed depth** when a pixel's point moved along the surface's normal by more than 1/32 of the pixel's footprint:
  |Δdepth| × max(|cos θ|, 1/64) > footprint / 32. A relative tolerance on depth failed for another triangulation of the
  same surface.
- **The comparison counts an edge pixel as unchanged** when both renders hit something there, their depths agree to 1/32 of
  a footprint, and the surface that each render has at the pixel also appears at one of the 8 neighbouring pixels of the other render.
