# Bounced light

Light is gathered by rays on the CPU (`source/forgedcc/render/gather/`), and the main pass reads it from two textures
(`render/bounced_light.h`, `shaders/gathered.slang`). It is off unless `FrameSettings::bouncedLight.on` is set.
How scripts ask for it is in [the guide](../rendering/bounced-light.md), and why it works this way in the
[plan](../plans/2026-12-24-bounced-light.md). The measurements behind the choices are in
[results-bounced-light.md](../research/renderer-pipeline/results-bounced-light.md).

## What goes in and comes out
- **In:** a `RenderWorld`, `GatherSettings` and the picture's size. The entry point is `LightGatherer::gather` in `gather.h`.
- **Out,** in `Gathered`, for every 4th pixel in each direction:
  - `light`: the irradiance (rgb), and the share that arrives of the light that the environment would give with nothing in
    the way;
  - `points`: position (less `centre`), depth along the camera's axis, the smooth normal and the triangle's;
  - `links`: whether light may be shared with the next point to the right and below (see "The blur");
  - `walls`: where two neighbours lie on one surface with something standing between them, how far along the way from one to
    the other it stands in the picture, from 0 to 1;
  - `warning`, `times` and `counts`.
- **What the light holds:** the environment, what glows, and everything that surfaces reflect. The sun's and the lamps' own
  light at the points isn't in it, as the renderer adds that.
- **The gathered light does not depend on the number of threads:** the same input always produces the same bytes. Random numbers depend only on the number of a point or
  hit, and threads write only their own results.

## The steps
| Step | File | What it does |
|---|---|---|
| Tree | `tree.h` | One ray tree of the visible objects' own triangles, in the world less the scene's centre |
| Copies | `copies.h` | One ray tree for each copied mesh, and a tree on top with a box for each copy |
| Scene | `scene.h`, `material.h`, `lights.h` | What each triangle reflects and gives off, and the lights |
| Camera | `points.h` | A ray through every 4th pixel finds the points |
| First rays | `points.h` | 32 rays from each point over its hemisphere, and 8 aimed ones if something small may be bright |
| Cells | `cells.h` | Sorts the hits into cells, and divides a cell where a wall is between its hits |
| Paths | `paths.h` | Up to 256 paths from each group's hits; the group's light is their mean |
| Blur | `blur.h` | 5 × 5 points, which stops at edges and walls |

### The tree
- It stays while the visible objects, their matrices and their meshes' versions stay. The last two trees are kept, so two
  views of one document that hide different objects don't build again each time.
- Use one `LightGatherer` for each document: a mesh is known by its id and version.
- More than 8 million visible triangles give no light and a `warning`. Hidden objects don't count, and a copied mesh counts once.

### Copies
What an object draws through a list (`RenderPlacements`, [copies.md](copies.md)) isn't written out in the flat tree. `CopyTrees` has it.
- **Each copied mesh gets a single `MeshTree`,** built in the mesh's own space and shared by all its copies. A **tree on top** has a box for each copy.
  - A copy's box is put around the placed boxes of 32 nodes of its mesh's tree. That is tighter than the mesh's box turned.
- **A ray** goes through the tree on top, near copies first. It is taken into the space of each mesh whose box it meets. Its direction isn't
  normalised there, so distances along it stay those of the world.
- **`Scene` asks both trees,** in `closest`, `closestFront`, `blocked`, `open` and `empty`. `empty` may call a box filled that isn't, but never the
  other way round.
- **A ray hit is returned as a `TriangleRef`,** which holds a triangle and a copy. The copy is -1 for a triangle of the flat tree; otherwise the triangle is one of the copy's
  mesh. Whatever keeps a triangle keeps the pair.
- **Of two hits at the same distance** the flat tree's counts, then the lower copy's, then the lower triangle's. So threads don't change the bytes.
- **Mirrored copies need nothing:** a ray meets the same side of a triangle in both spaces.
- **Kept:** the last two trees on top, which share the meshes' trees. A mesh's tree goes when neither uses its id and version any more.
  - Any change to a list (or to an object that draws one) makes the tree on top again: about 13 ms for 4,000 copies, 140 ms for 100,000.
  - A picture without copies drops nothing.
- **The scene's centre** (`sceneCentre`) is computed from the scene before any cut. When there are copies, it is rounded to a grid of about 1/16 of the
  scene's diagonal. Without this, a copy that moves at the scene's edge, or a cut plane that moves, would make every tree again.
- **The offset** at which rays start (`rayOffset`) is exact and worked out for each picture.
- **Limits:**
  - 1,048,576 copies, counted for each object that draws them. Over it there is no light, and a `warning`.
  - Copies scaled to nothing along an axis (`flattens`) are left out. `Gathered::flatCopies` counts them.
  - Over 1,000,000 glowing triangles in copies, no ray is aimed at a copy. A copy that a ray meets by chance then gives its light in full, which is right on
    average but noisier. `Gathered::glowingInCopies` counts them.
- **Cost:** where the boxes of 4 trees of a forest overlap, gathering takes 1.6 times as long as with the same trees written out in the flat tree, and where 16 overlap 2.5 times.
  Copies that stand apart cost nothing extra. The [measurements](../plans/2026-12-26-copies-in-bounced-light.md#9-what-came-out) are in the plan.

### What rays meet
- **Hidden objects:** nothing.
- **Objects left out of shadows** receive light, but rays pass through them. So they reflect nothing onto others, and if they
  glow, that lights nothing else either.
- **Back faces** stop rays and reflect as fronts do, but don't glow, and the camera doesn't see them.
- **Mirrored objects** have their triangles turned, so that a front stays a front.
- **Materials** are matt, with the base color. Emission is multiplied by the exposure here, as the GPU does; lights come with
  it.
  - `materialOfTriangle` is the only place that knows which material a triangle has. For an object in several materials it
    finds the triangle's part by halving `RenderMesh::parts`, so 256 parts take 8 steps.
  - A shading network counts with its average base color and emission, if each is a constant, an RGB node or an image linked
    straight to a Principled node that is the output's surface. An image counts with the mean of up to 65,536 of its pixels.
    In any other network the block's own values count. The compiler works this out (`render/network/average.cc`), and no
    program or value depends on it.

### Lights along a path
- At each bounce the path tests the sun. It also tests **one lamp**, chosen at random in proportion to the light that the lamp could give there. Its light is divided by the
  chance of the pick, so the mean stays right. More lamps cost almost nothing.
- Lamps with a size, glowing triangles and an environment picture's bright parts are aimed at, and are also met by chance. The
  two are weighted against each other (the balance heuristic), so neither counts twice.
- From the second bounce on, a path goes on with the chance of the surface's brightest channel.

### Cells
- A cell is a cube in the world, at least 32 pixels wide at its hits. Hits whose normals point along different axes, or in
  opposite directions, are in different cells.
- Hits share light only if they see each other: a ray between them runs above the surface, at 1/16 of the cell's size.
  Without it, a dark room beside a lit one gets 18 to 25% of its light.
- **Thin gaps** aren't treated apart. That ray is about 2 pixels high, so a gap that it runs over is hardly seen by the camera
  either.

### Even directions
- The points of any 5 × 5 square have different parts of one even sequence, so the blur joins rays that look evenly all
  round. That takes about a quarter off the median error of a room lit through a window.

### The blur
- It runs along rows and then along columns, outwards from the centre, and stops at the first point that isn't linked.
- The blur **links** two neighbouring points if their normals are alike, each lies near the plane of the other, and no triangle blocks a
  short ray between them. The ray is needed: the floors on both sides of a thin wall lie in one plane. Without it, seen from above, the
  points beside a 5 cm wall got up to 97% of the lit room's light.

### For whoever reads it
- Point (x, y) is at the centre of pixel (4x + 2, 4y + 2). In a picture whose size is no multiple of 4 the last point of a row
  or column is at the last pixel's centre instead, if that one comes first.
- Where the camera sees nothing, `triangle` is -1 and the light is 0.
- `depth` is a float, along the camera's axis, not the GPU's depth.
- A warning isn't an error: the status is ok, and `points` and `light` are empty.
- With no environment at all, the share is that of the rays that left.

## In the renderer
### What the light replaces
| Part of the shading | With bounced light |
|---|---|
| The environment's diffuse light | The gathered light |
| The environment's highlight | Multiplied by the share of the environment's light that arrives |
| New: a highlight of everything else | The rest of the gathered light, as if it came evenly from all round |
| AO | Darkens only the environment's highlight |
| `environmentShadows` | Ignored, and its maps aren't drawn: gathered light has the sky's shadows |
| The sun, lamps and emission | As before |

- **The third row** keeps metal in a closed room from turning black. It has no picture of the room in it: a mirror shows one
  color. The rest is the gathered light less the share times the environment's light on that surface.
- The light is looked up in `reachingAt`, beside AO, so materials, shading networks, soft shadows and subsurface scattering
  get it from one place.
- **Programs:** the specialization constant `kGatheredLight` (id 65534) and `ProgramKey::gathered`. Without the setting,
  no program is made with it.

### The two textures
`BouncedLight` owns them: `rgba16float` for the light and the share, and `rgba32float` for the points. They are in bind group
0, so they can't come from the pool. They grow with the picture and don't shrink; the picture's size is in the view's record.
- **Each texel of the points texture stores the position of a point relative to the camera,** plus one integer that packs the point's data:
  its normal in 16 bits and two links of 4 bits, to the right and down. A link says that the two are on different surfaces, that they may share light, or at which of 14 places
  between them a wall stands. A float holds whole numbers up to 2^24.

### Reading between points
1. Of the four points around the pixel, those on its own surface count: a normal like its own, and near its plane.
2. Where a wall stands between them, only those on the pixel's side of it. `links` alone isn't enough: they say that a wall is
   there, not which pixels are on which side.
3. If none is left, as on a railing thinner than the 4 pixels between points, 8 × 8 points around it count by their distance
   in space and, above all, by how alike their normals are. Points across a wall are left out.
4. If the camera saw nothing there either, the pixel gets the environment's light, as without the setting.

**Limits:** the lookup smooths away changes in light across an object that is thinner than 4 pixels. Slats of a blind 3 pixels deep, before
a bright sky, are off by 13% at the median; balusters 1 or 2 pixels wide in an evenly lit room by 2%.

### When light is gathered
- **Once a frame,** for the unshifted camera. An accumulated frame's samples shift the picture, and the lookup shifts back.
- **Not in an unchanged frame.** A hash of all that the light depends on is kept beside the textures: size, rays, camera,
  exposure, sun, lamps, environment, materials, and the visible objects' meshes, versions and places. With copies it also has the lists' ids and
  versions, the materials and meshes of their groups, and the scene's centre. Such a frame writes nothing and encodes nothing.
- **A frame that gathers nothing repeats the warnings about copies:** `BouncedLight::problems()` keeps the two warnings beside the hash.
- **All documents share one renderer.** Each has a `RenderCache`, whose `serial()` is never used twice in the
  process, and the serial is kept with the hash. The hash alone wouldn't do: meshes of two documents can have the same ids and
  versions, and a new cache can be at an old one's address.
- **The trees** are kept in the document's own `LightGatherer`, in its `RenderCache`. So two documents or views drawn in
  turn gather each time, but don't build their trees each time.

### What a frame tells
`FrameCounts::gatherMilliseconds` and `gatherRays`, both 0 when nothing was gathered. A scene that is too large is drawn
without bounced light, and `FrameOutputs::problems` has the library's warning.
`FrameOutputs::bouncedLight` says whether the picture has bounced light.

### The cut view
The scene is cut before the renderer sees it. So light comes in where the cut opened a room, and the cut's own faces are objects
that get light like others.
- **A cut copy has a mesh of its own,** which counts in full among the 8 million triangles. So a cut picture can lose its bounced light when the uncut one has
  it. In that case the warning names the cut as the reason (`RenderWorld::wholeTriangles`).

## Tests
`ctest -R render_gather`, about 30 s; the case `long` has the label `long`. Each prints its errors beside their limits.
- `test_known.cc`: light that is known: a glowing box, an open plane, each kind of lamp, an environment picture.
- `test_rooms.cc`: rooms against path tracing with `reference.h`, which follows the same kind of paths from
  each point, without cells and without a blur. The reference's own noise is measured from its two halves and added to the limits.
- `test_walls.cc`: walls of 5, 10 and 20 cm between light and dark, and a wall with a gap below it.
- `test_objects.cc`: hidden, shadowless, mirrored, open and round objects, and objects in several materials.
- `test_kept.cc`: trees that are kept, numbers of threads, limits.
- `test_average.cc`: the average colors of shading networks.
- `copies/` (`ctest -R render_gather_copies`): copies against an object for each copy.
  - `test_rays.cc`: ray by ray, every query and all that a hit tells. This is the most sensitive of the copy tests, and it catches a mistake in one copy of 200.
  - `test_light.cc`: all the light, path tracing, and light that is found by chance. `test_kept.cc`: which trees are made again. `test_limits.cc`: the limits.
  - `forgedcc_gathered_copies_times`, run by hand, tells times ([building.md](../building.md)).
- `forgedcc_gather_times`, run by hand, tells times, compares settings and draws pictures.

`ctest -R render_bounced` runs the renderer's, in `tests/render/bounced/`, each on WARP and on the hardware adapter.
- `test_light.cc`: full-size pictures against path tracing at their own pixels, with railings, blinds, a dark room beside a lit
  one, odd sizes and objects in several materials.
- `test_kept.cc`: an unchanged frame, every change that must gather again, documents and views in turn, limits.
- `test_with.cc`: accumulated frames, shadows from the environment, AO, scattering, networks, a transparent background, soft
  shadows, the cut view, and the highlights.
- `test_copies.cc`: with copies, every change that must gather again, the scene's centre, and the warnings.
- `forgedcc_bounced_pictures`, run by hand, draws pictures and tells what a frame costs.
