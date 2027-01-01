# Bent, twisted and smoothed meshes: outcome

What was built for [the plan](../2026-12-28-shading-bent-meshes.md), what differs from it, and what was measured. Both stages were built on 2026-12-28.
How to use averaged normals: [the guide](../../rendering/smooth-shading.md).

## Stage 1: the line rule
Built as part A describes, with the additions below. Everything here was measured with the renderer itself on the RTX 5050 unless a line says otherwise.

**What differs from the plan**
- **Crests keep their lines.** A second condition finds the ground behind a crest: a pixel's neighbour lies behind a crest of its own object if the depth between them grows by over
  3 pixels (for each pixel between them) more than the planes at the neighbour explain. Those are its own plane and the planes of the 5 pixels around it that lie farther on or to its sides.
- **Far orthographic cameras needed more than room for rounding.** The new test `bent_far` drew most of a box black from 10,000 view heights away when the clip planes were close together.
  The steps from pixel to pixel were a difference of two large points. They now come from the rows of the camera's matrix.
- **The neighbours are read only when the first comparison fails,** which most pixels never need.

**False and missed pixels,** 12 views at 384², counted as in part A's second table:

| Shape | False before | False now | Missed before | Missed now |
|---|---|---|---|---|
| Twisted post, 8 across | 2,916 | 19 | 0 | 0 |
| Twisted post, 1 across | 491 | 416 | 0 | 0 |
| Bent plate with holes | 269 | 33 | 2 | 2 |
| Cube made into a ball | 496 | 32 | 0 | 0 |
| Rounded cube | 718 | 63 | 1 | 1 |
| Coarse sphere, smooth normals | 487,149 | 2 | 0 | 6 |
| Generated ground | 169,105 | 123 | 71 | 0 |
| Small steps, gaps, boxes that touch | 10 | 11 | 9 | 10 |
| Box | 4 | 4 | 0 | 0 |
| Prism, 8 sides | 5 | 5 | 0 | 0 |

- The post with 4 across was not measured again.
- The ground and the plate with holes have more false pixels than the plan's rule gave (17 and 7). They are the price of the crest lines. In the simulation nearly all of those extra pixels
  lay within 5 pixels of a real step. In a picture they are a few loose dots beside the end of a crest line.

**What was tried for the crests**, simulated on smooth hills in 18 views. "Missed" counts pixel pairs at a real step without a line, by the depth of the step in pixels:

| Rule | False | Missed, 1 to 4 deep (of 1,942) | Missed, 4 to 16 deep (of 1,802) |
|---|---|---|---|
| The plan's rule | 493 | 245 | 62 |
| **Built:** 3 pixels, planes farther on and to the sides | 1,033 | 40 | 0 |
| 2 pixels, only the planes farther on, taken 1.5 times as steep | 1,566 | 34 | 0 |
| 2 pixels, planes farther on and to the sides | 1,629 | 20 | 0 |
| 1 pixel | 8,779 | not noted | not noted |
| As built, but only where the nearer plane reaches 1.5 times as deep as the step | 707 | 97 | 10 |

- In the renderer, the last one left 512 wrong pixels in the test `bent_crests` where the built rule leaves 715. It missed 147 of 1,595 steps of 1 to 4 pixels where the built one misses 68. So it was dropped.
- Steps under a pixel deep are still often missed: 512 of 1,579 in `bent_crests`.

**Times** with `forgedcc_render_times`, the best of several runs, before and now. On the RTX 5050 each frame accumulates 64 samples, on WARP it is one sample:

| Picture | Before | Now |
|---|---|---|
| 2048², outlines at the default width, a sample | 3.8 ms | 5.6 ms |
| 2048², outlines 8 wide, a sample | 19 ms | 31 ms |
| 2048², `inspect`, 64 samples | 306 to 336 ms | 462 to 467 ms |
| 1024², only the cavity, 64 samples | 38 to 46 ms | 56 to 64 ms |
| WARP, 512², outlines | 74 ms | 87 ms |
| WARP, 512², `inspect` | 91 to 96 ms | 110 ms |

- Without outlines and cavity nothing changes: `forgedcc_render_dump` gave the same 104 files before and after, on hardware and on WARP.

**Tests** (`tests/render/bent/`, `ctest -R "^bent_"`), each on WARP and hardware
- `bent_shapes`, `bent_crests` and `bent_far` fail with the renderer from before. `bent_crests` also fails without the condition for crests, and `bent_far` without the room for rounding.
- `bent_cavity` passes with the renderer from before too. It guards the new rule: the cavity by itself must give the same picture as with face numbers.
- `lines_width` now expects the whole band of the cavity: twice the width, without a gap.
- `pipeline_*` and `gpu_pipelines`, which the pressure test left out, pass.

## Stage 2: averaged normals
Built as part B describes: an object asks for it with an angle, and without one it is drawn flat, with the same bytes as before.

**What was built**
- **Kit `render`:** the attachment `render.SmoothNormals` holds the angle, and the command `render.object.setSmoothNormals(object, angle)` sets it. The angle is in radians, 25° when left out,
  and 0 takes the attachment away. A call that changes nothing is no undo step.
- **The averaging:** `render/extract/smooth_normals.h`, without a GPU.
- **The extractor** keeps the angle with each cached mesh and each cached list of copies, and makes them again when it changes, also by undo.
- **`forgedcc-script`:** `shadeSmooth(ctx, object, degrees)` and `shadeFlat(ctx, object)` in `shading.ts`.

**Objects that share a block**
- The smallest angle counts for all of them. An object without the attachment counts as 0, so one flat object makes all of them flat. That way the result doesn't depend on the order of the objects.
- Objects hidden in the document don't count. Objects that only a render's settings leave out do, so that hiding one for a picture doesn't change the others.
- Every render warns while the angles differ, and names the objects.
- The ids of meshes stay as they were, as question 3 allowed.

**What differs from the plan**
- **Bent faces of a `projectable` complex are averaged too.** The plan said that they have a normal for each corner. They have one normal each, like all faces without a surface. Only faces with a surface,
  such as generated ground, and script objects that give their own normals keep what they have.
- **`normalAt` gave normals that were too short,** by up to 0.2% between corners with different normals, although its description promises length 1. It makes them unit length now. The `.pfm` file still has the raw values.

**How far the normals are off,** in degrees, averaged over the surface, with a limit of 25°:

| Shape | Flat | Averaged |
|---|---|---|
| Post, 8 across | 1.704 | 0.124 |
| Post, 4 across | 2.535 | 0.288 |
| Post, 1 across | 7.873 | 0.687 |
| Bent plate, 32 bands / 8 bands | 0.134 / 0.537 | 0.000 / 0.000 |
| Ball, 12 pieces a side | 2.985 | 0.298 |
| Ball, 6 pieces a side | 5.953 | 1.067 |
| Cone, 24 sides, 3 times as high as its radius | 2.792 | 0.923 |
| Cone, 24 sides, as high as its radius | 1.622 | 0.696 |
| Cone, 24 sides, half as high | 0.929 | 0.646 |
| Prism with 24 sides, meant as a cylinder | 2.607 | 0.000 |

- They are measured in C++ on the extracted meshes. In the renderer, `normalAt` on the ball with 12 pieces gives 2.841 flat and 0.304 averaged, at most 0.760.
- The plan's table for part B has slightly other numbers, because it was measured in another way. Its table of cones agrees.

**The same as before**
- 96 files (pictures, depth, normals and ids of 12 scenes, plain and `inspect`) are the same to the byte as with the build before this change when no object asks.
- The box and the prism with 8 sides give the same 16 files with 25° as flat.
- Generated ground and a sphere with smooth normals of its own give the same files with 25° as without.

**Times**

| | Flat | Averaged |
|---|---|---|
| 101,568 triangles, the averaging alone | – | 85 to 102 ms |
| Cone with 5,000 sides, the averaging alone | – | 62 to 67 ms |
| 101,568 triangles, the whole extraction | 55 ms | 155 to 180 ms |
| The same again, nothing changed | 2.4 to 5 ms | 2.4 to 5 ms, no mesh made |

- A list of 400 copies of a post makes one mesh, in 14 ms with the rest of the extraction. A render after that needs 0.4 ms.

**We also took pictures of the other code that uses the shading normal,** flat and with 25°, because nobody had checked it.

| What | What the pictures show |
|---|---|
| Ambient occlusion | Right on a coarse ball on a floor, without seams |
| Scattering | Right in both color modes |
| Point light and its shadow | Right. On the coarse ball the edge of the light follows the flat pieces a little, as the plan says |
| Area light, shadows from the environment, bounced light | Right |
| `normalAt` | Gives the averaged normal. It was too short, see above |
| Normal map | Follows the smooth surface, also across UV seams of an unwrapped ball |
| Lists with many copies | Each copy is smooth, and the copies are not joined |
| `compareRenders` | Moving one corner by 2% marks 426 pixels flat and 1,912 averaged, all in a box of 59 × 54 pixels around it (27 × 25 flat). Turning it on marks the whole object |
| The cut view | Same areas and same cut pixels. Only 109 pixels at edges differ in color |

- After undo no pixel differs from the picture before, and after saving and loading none either.
- **`inspect` at 25°:** pixels darker than without lines although no edge is within 2 pixels, over 12 views at 384²:

  | Shape | Flat | Averaged |
  |---|---|---|
  | Post, 8 across / 1 across | 3 / 69,765 | 3 / 1,623 |
  | Plate with holes | 205 | 0 |
  | Ball, 12 / 6 pieces a side | 0 / 26,643 | 0 / 7 |
  | Cone / script's vase / rounded cube | 0 / 2 / 7 | 0 / 6 / 7 |

  On the flat shapes most of these are lines at real edges of less than 25°, such as the 22° edges of the post without cuts across. What is left on that post are short ticks along its edges, as the plan says.

**Tests**
- `tests/render/smooth/` (`ctest -R "^smooth_"`), without a GPU: the shapes above with a limit for each, flat parts and 90° edges to the last bit, tips of cones, open borders and edges with three faces,
  given normals, the limit itself, undo and redo, shared blocks, parts with materials, copies and lists, saving, and a file from before this change.
- `tests/renderkit/test_smooth_normals.cc` the command, and `tests/node/shading.test.ts` the script functions, `normalAt` and undo in the renderer.
- **Each of these changes to the code makes tests fail:** averaging the whole tip of a cone, no rule for flat parts, equal weights, joining across edges with three faces, joining to given normals, leaving the angle out of a cached mesh,
  of a cached list or of the choice of copies' meshes, an undo step for a call that changes nothing, no averaging in the reader, and `normalAt` without the correction.
