# Bounced light on the CPU

How `source/forgedcc/render/gather/` works. The renderer doesn't use it yet: that is stage 2 of the
[plan](../plans/2026-12-24-bounced-light.md). The measurements behind the choices are in
[results-bounced-light.md](../research/renderer-pipeline/results-bounced-light.md).

## What goes in and comes out
- **In:** a `RenderWorld`, `GatherSettings` and the picture's size. The entry point is `LightGatherer::gather` in `gather.h`.
- **Out,** in `Gathered`, for every 4th pixel in each direction:
  - `light`: the irradiance (rgb), and the share that arrives of the light that the environment would give with nothing in
    the way;
  - `points`: position (less `centre`), depth along the camera's axis, the smooth normal and the triangle's;
  - `links`: whether light may be shared with the next point to the right and below (see "The blur");
  - `warning`, `times` and `counts`.
- **What the light holds:** the environment, what glows, and everything that surfaces reflect. The sun's and the lamps' own
  light at the points isn't in it, as the renderer adds that.
- **The same input gives the same bytes,** with any number of threads. Random numbers depend only on the number of a point or
  hit, and threads write only their own results.

## The steps
| Step | File | What it does |
|---|---|---|
| Tree | `tree.h` | One ray tree of every visible triangle, in the world less the scene's centre |
| Scene | `scene.h`, `material.h`, `lights.h` | What each triangle reflects and gives off, and the lights |
| Camera | `points.h` | A ray through every 4th pixel finds the points |
| First rays | `points.h` | 32 rays from each point over its hemisphere, and 8 aimed ones if something small may be bright |
| Cells | `cells.h` | Sorts the hits into cells, and divides a cell where a wall is between its hits |
| Paths | `paths.h` | Up to 128 paths from each group's hits; the group's light is their mean |
| Blur | `blur.h` | 5 × 5 points, which stops at edges and walls |

### The tree
- It stays while the visible objects, their matrices and their meshes' versions stay. The last two trees are kept, so two
  views of one document that hide different objects don't build again each time.
- Use one `LightGatherer` for each document: a mesh is known by its id and version.
- More than 8 million visible triangles give no light and a `warning`. Hidden objects don't count.

### What rays meet
- **Hidden objects:** nothing.
- **Objects left out of shadows** receive light, but rays pass through them. So they reflect nothing onto others, and if they
  glow, that lights nothing else either.
- **Back faces** stop rays and reflect as fronts do, but don't glow, and the camera doesn't see them.
- **Mirrored objects** have their triangles turned, so that a front stays a front.
- **Materials** are matt, with the base color. Emission is multiplied by the exposure here, as the GPU does; lights come with
  it.
  - `materialOfTriangle` is the only place that knows an object's material.
  - A shading network counts with its average base color and emission, if each is a constant, an RGB node or an image linked
    straight to a Principled node that is the output's surface. An image counts with the mean of up to 65,536 of its pixels.
    In any other network the block's own values count. The compiler works this out (`render/network/average.cc`), and no
    program or value depends on it.

### Lights along a path
- At each bounce the sun is asked, and **one lamp**, picked by the light that it could give there. Its light is divided by the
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
- Two neighbours are **linked** if their normals are alike, one lies in the plane of the other, and a short ray between them
  is free. The ray is needed: the floors on both sides of a thin wall lie in one plane. Without it, seen from above, the
  points beside a 5 cm wall got up to 97% of the lit room's light.

## What to know when using it (stage 2)
- Point (x, y) is at the centre of pixel (4x + 2, 4y + 2).
- Reading between points at full size needs `links` as well as depth and normals, or light gets through thin walls again.
- Where the camera sees nothing, `triangle` is -1 and the light is 0.
- `depth` is a float, along the camera's axis, not the GPU's depth.
- A warning isn't an error: the status is ok, and `points` and `light` are empty.
- With no environment at all, the share is that of the rays that left.

## Tests
`ctest -R render_gather`, about 30 s; the case `long` has the label `long`. Each prints its errors beside their limits.
- `test_known.cc`: light that is known: a glowing box, an open plane, each kind of lamp, an environment picture.
- `test_rooms.cc`: rooms against path tracing with `reference.h`, which follows the same kind of paths from
  each point, without cells and without a blur. The reference's own noise is measured from its two halves and added to the limits.
- `test_walls.cc`: walls of 5, 10 and 20 cm between light and dark, and a wall with a gap below it.
- `test_objects.cc`: hidden, shadowless, mirrored, open and round objects.
- `test_kept.cc`: trees that are kept, numbers of threads, limits.
- `test_average.cc`: the average colors of shading networks.
- `forgedcc_gather_times`, run by hand, tells times, compares settings and draws pictures.
