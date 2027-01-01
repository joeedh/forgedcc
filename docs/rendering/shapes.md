# Showing shapes

Settings that make a shape easier to read: back faces, ambient occlusion, faces, outlines, cavity and sharpening. The preset "inspect" sets several of
them at once.
What a render can be asked for in general, its settings and its result are in [Rendering from a script](../rendering.md).

## Back faces
With `backFaces` "marked", a back face that is nearer than every front face is drawn pure magenta (#ff00ff). On a
closed solid with its faces turned out, that happens only where faces are missing or turned over, so magenta points
at a mesh that is open or has faces facing in.
- The marks come from a pass of their own: the picture's colors, ids, depth and normals elsewhere stay as they are.
- A mark is drawn only where it covers a whole square of 2 × 2 pixels. Where faces meet at T-junctions, the GPU can
  leave cracks of single pixels between front faces, through which a back face shows. The 2 × 2 rule keeps those
  out. A mark is one sample a pixel, so its edges are jagged.
- `backFacePixels` counts the magenta pixels.
- The pass costs time only when asked for: about 14% of a 512² frame of 100 boxes on WARP (2.7 ms).

## Ambient occlusion
With `ao.on`, the environment's light is darkened where the surroundings hide the sky: in corners, in creases, under
and beside objects. Light from the sun, from point lights and from emission is never darkened.
- **`ao.radius`** is how far a point looks for what hides it, in scene units. 0, the default, takes 5% of the diagonal
  of the drawn objects' bounds; `result.aoRadius` says what that came to. Moving an object can change that radius, so
  set it when two renders will be compared.
- **`ao.strength`** goes from 0 (no darkening) to 1. Other values are refused.
- **The renderer checks `ao.radius` and `ao.strength` even when AO is off.** It refuses a radius that is negative or not a number, and a strength outside 0 to 1,
  whether or not `ao.on` is set. Valid values with AO off change nothing in the picture.
- When the environment's mean light is under a tenth of the brightest direct light's, the renderer warns: "Ambient occlusion is on, but the environment light is too weak to show it. Raise the environment's
  brightness." The
  default settings' environment (0.05) is that weak against their sun (3): raise `environmentIntensity` or
  `environmentColor`. It doesn't come with bounced light, where AO darkens only the environment's reflections.
- **How it works.** GTAO (ground-truth ambient occlusion) on the screen, at half size, from the depth and normals,
  then a blur that keeps edges; the picture reads it bilaterally. It sees only what is on the screen: an occluder
  hidden behind another object or outside the picture doesn't count, and the picture's outermost pixels are less
  exact. Objects thinner than about 3 pixels occlude less than they should.
- **Cost.** The first picture with AO on makes one more version of each material's program, and later switches make
  none. It also runs the prepass. On WARP it adds about a fifth to a frame of 100 boxes: 9.6 ms at 512², 34 ms at 1024² (2026-12-18).

## Faces
With `faces` on, `result.faceAt(x, y)` names the face under a pixel, as pointer text a script can resolve, for example
`@block(ubertopo, 67bd…).faces["0003bd3d858f6119f55f43be163ccb7d"] : ubertopo.Face`.
- **Only complexes and [generated objects](../scripting/procedural-graphs.md#generated-objects) have faces.** An object of another type gives "" everywhere, as does the background.
  - A generated object's face is `….faces["<placement>/<face>"] : ubertopo.GeneratedFace`. Its members say which kind of face it is, such as a wall or a window.
  - To read a face's members in a script, get its path with `elementPath`.
- **The path is the face's persistent id.** An edit that removes or adds faces leaves the other faces' paths as they
  were (`scene_faces`).
- **The renderer looks up the paths when it makes the result,** for every face in the picture. It cannot do this later, because the number that the GPU gives a face is the face's row, and a row number is valid only for the version of the geometry that was drawn. That takes about 0.6 µs a face (10,000 faces in 6 ms,
  experiment B4), so `faceAt` itself is a table lookup.
- **`faceColorsPath`** writes each face of each object in a color of its own, black for the background: a picture of
  where the faces are.
- Faces turn the ids on, and run the prepass with face numbers in the plain prepass's place. Its depths, normals and
  ids are the same bytes (experiment B3).

## Outlines, cavity and sharpening
- **Outlines** (`outline.on`) draw a dark line where the object, the copy or the face changes, or where a surface passes in
  front of another. The nearer of two surfaces takes the line, so lines don't double. They need face numbers, which
  outlines turn on for themselves.
  - `outline.strength`, from 0 to 1: 1 is black.
  - `outline.width`, in pixels at a picture height of 512, scaled with the height: from 0.25 to 8. So 8 is 32 pixels at
    a height of 2048 (`lines_width`). Wide lines cost: at 2048² on the RTX 5050, a sample of an accumulated frame
    takes 31 ms with outlines 8 wide and 5.6 ms at the default width. On WARP, wide lines take seconds.
  - `outline.smoothAngle`, in radians from 0 to π/2: between faces that meet at less, the line fades, and is gone at
    half of it. The default (0.35, 20°) leaves the facets of a cylinder of 64 sides without lines, and keeps them at
    its rims and its silhouette (`lines_smooth`).
  - A step between two parallel faces is found however small: a step of 0.1 mm on a part of 200 mm is outlined all
    along (`lines_outline`), because the two faces are different faces and don't meet.
  - With [averaged normals](smooth-shading.md) an edge within the object's angle gets no line, and no light or dark band from the cavity.
  - Bent, twisted and smooth meshes get lines only at real edges and steps, also coarse ones (`bent_shapes`). A twist
    without cuts across keeps its stripes, because its triangles really meet at an angle.
  - Where the ground rolls gently, a crest's line ends where the step behind it gets less than about a pixel deep.
- **Cavity** (`cavity.on`) lightens convex edges and darkens concave ones, from how the normal changes across
  `cavity.width` pixels. `cavity.ridge` and `cavity.valley`, from 0 to 1, say how much. Across a jump in depth it does
  nothing, and flat areas are unchanged. The band along an edge is twice `cavity.width` wide. It runs the prepass with
  face numbers, as outlines do.
- **Sharpening** (`sharpen.on`) pushes each pixel of the picture away from the mean of its 4 neighbours by
  `sharpen.strength` (0 to 1), and keeps it within the range of those 5 pixels: no halos, and a flat picture is
  unchanged.
- **All values are checked with the effects off too**, as AO's are. An out-of-range value is refused with its name and
  range, as "outline.width is 20: give pixels at a picture height of 512, from 0.25 to 8".
- **What they change.** Outlines and cavity multiply the tone-mapped picture; ids, depth and normals stay as they are.
  The background is never touched. Sharpening changes only the picture file and `colorAt`.
