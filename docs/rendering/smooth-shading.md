# Averaged normals for bent shapes

How to make a bent, twisted or smoothed mesh look like one smooth surface. It is a choice for each object. What it does inside, and the
measurements behind it, are in [the plan](../plans/2026-12-28-shading-bent-meshes.md).
Bending itself is in [Geometry from scripts](../scripting-geometry.md#bending-twisting-and-smoothing).

## Asking for it
A mesh is drawn with flat faces, so a ball made of 800 triangles looks like 800 triangles. An object can ask for averaged normals: the
faces that meet at a small angle are then shaded as one surface.

```ts
forgedcc.shadeSmooth(ctx, 'Ball')       // faces that meet at up to 25 degrees
forgedcc.shadeSmooth(ctx, 'Ball', 35)   // up to 35 degrees
forgedcc.shadeFlat(ctx, 'Ball')         // flat again
```

- **Only the light on the surface changes.** The mesh, the silhouette, shadows, faces, volumes and picks stay as they are.
- **The object** is given by its name or as a Ref. Any object with triangles can have it: a complex, a generated object, a script's own object
  type, and an object with a list of copies.
- **The command** behind both is `render.object.setSmoothNormals(object, angle)`, for code without the library. Its angle is in radians, 25 degrees
  (0.436) when left out, and 0 is flat.
- **Undo:** each call is one undo step, and none when the object has that angle already.
- **It is saved** with the object and copied with it, as the attachment `render.SmoothNormals`. An object without one is drawn flat, as before.
- **It stays right after edits.** The renderer averages again when the mesh has changed.

## Which angle
- **25 degrees** suits most bends: neighbouring pieces of a bend with 4 bands or more for each 90 degrees are closer than that, and an edge of 90 degrees
  stays sharp.
- **45 degrees after a twist in a graph.** The triangles of a twisted face meet at an angle that more bands don't make smaller:
  [how to find it](../scripting/procedural-graphs.md#twisting-and-bending-a-shape).
- **A real edge at or below the angle disappears,** and so does its outline in `inspect`. A groove or a chamfer of 20 degrees is no longer seen.
  Give a smaller angle, or leave the object flat.

**When not to use it:**
- **Low roofs and other shallow edges.** The two sides of a roof with a slope of 10 degrees meet at 20 degrees.
- **Averaging also smooths a prism with 15 sides or more,** even if you want its sides to look flat. Neighbouring sides of such a prism meet at 24 degrees or less.
- **Coarse shapes in hard light.** The surface looks round but its shadow is cast by the flat pieces, so the edge of the light can run in steps.
  Cut more bands, or use a softer light.
- **A twist without cuts across it.** Its sides look smooth, but `inspect` can draw short false lines along the edges. Cut it 8 times across, as the guide does.

## How normals are averaged
- **At each corner of a face,** the normals of the faces around that point are averaged, each with the weight of its angle there.
- **Faces are joined over an edge** when exactly two sides meet there, the corners are at the same positions, and the faces are at most the angle apart.
  Open borders and edges with three faces or more stay sharp.
  - Two sheets of one mesh that end at the same place are joined there too, though they share no corner. A gap of 0.001 keeps them apart.
  - A leaf with a second face for its back at the same place has four sides at each edge between its pieces, so it stays flat. Give the back a gap of 0.001.
  - Sheets that only [cross](../scripting-geometry.md#sheets-that-cross) are averaged each for itself.
- **A corner only averages faces within the angle of its own face.** So the tip of a cone keeps its shape: opposite sides are not averaged.
- **Flat parts stay flat.** If one flat part takes up much more of a corner than any other, its normal is used as it is. So the flat end of a
  bent plate has no gradient.
- **forgedcc doesn't average a face that already has smooth normals,** or join it to its neighbours. Such faces are:
  - a script object's own normals;
  - the ground of a generated terrain.
- **Bent faces of a complex made with `projectable`** are drawn flat, with one normal each, and are averaged as other faces are.
- **Materials and UV seams don't matter:** normals are averaged across both.
- **Copies in a list** are averaged each for itself, and never joined to each other.

## Objects that share their data
Objects with the same mesh share one set of normals, so they need the same angle.
- **When they differ, the smallest angle counts, for all of them.** An object without averaged normals counts as flat, so if one of them is flat, all are
  drawn flat.
- **Hidden objects don't count,** if they are hidden in the document. Objects that only a render's settings leave out do count.
- **A render warns,** and names the objects: "'A', 'B' share their data but not one limit for averaged normals, so all are drawn flat. Give each the same limit with
  render.object.setSmoothNormals, or data of its own."

## Results of a render
- **A render's `normalAt` and normal files give the averaged normals.** `normalAt` always has the length 1. In a `.pfm` file a normal between two corners can be a
  little shorter.
- **Comparing:** turning it on or off changes most of an object's pixels. After a small edit, the faces next to the edited ones change too, because they share corners.
- **Time:** about 110 ms for a mesh of 100,000 triangles, once after each change of the mesh or the angle. A render without changes averages nothing.
