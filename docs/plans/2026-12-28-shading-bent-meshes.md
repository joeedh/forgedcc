# Bent, twisted and smoothed meshes: lines and shading

- **Status:** approved by the owner on 2026-12-28, with yes to all three questions at the end. Pressure-tested (see "Pressure test", which also lists what changed since draft 1).
  Stage 1, the line rule, is built (2026-12-28, see "Outcome of stage 1"). Stage 2, averaged normals, is not started.
- **Asked by:** the owner, through forge-planner.
- **Two parts:** A, the false marks in the `inspect` view; B, how the small faces of a bent mesh are shaded. A can stand alone. B needs A.
- **Marks in this text:** [run] was measured or drawn with a prototype, [read] is from the code or docs, [inferred] is a conclusion that nobody checked.
- **Base:** forgedcc 55654d0, UberTopo 95522a9, coredcc e8ea960. All pictures are from an RTX 5050 unless a line says WARP.

## In short
- **A.** The line pass guesses from shading normals whether two pixels lie on one surface. It guesses wrong where a triangle is narrower than a pixel, and wherever the
  shading normal isn't the triangle's own. Give the pass the triangle's plane, and compare depths with what the planes around a pixel allow.
- **B.** Averaged normals are the only choice that also smooths balls, bent plates and the walls of holes. One angle limit for everything would hide real edges, such as
  the ridge of a low roof. So an object asks for it, and everything else stays flat as today.

## Pictures
All in `c:/dev/artifacts`, each ending in `_forgedcc_forge-planner_2026-12-28.png`, and in the owner's viewer.

| Name | Shows |
|---|---|
| `bent-marks` | `inspect` today and with the new rule: post, ball, plate with holes, coarse sphere, generated ground |
| `bent-marks-close` | The marks at 7 times their size, and a dashed 90° edge that becomes even |
| `bent-shading-posts` | A twisted post, with and without cuts across: flat, a normal for each corner within a face, averaged |
| `bent-shading-shapes` | Plate, plate with holes, ball and rounded cube: flat and averaged |
| `bent-shading-keep` | Box, prisms and a low roof: what one limit of 25° for everything would change |
| `bent-shading-limits` | A low sun on coarse balls, and averaged normals with the line rule of today |
| `bent-lines-built` | `inspect` before and after stage 1, with the ground also from low above it |
| `bent-review-cone` | Cones, flat and averaged as in the prototype: the sides turn towards the tip's normal |

## Part A: what is wrong
The rule today [read, `lines.slang`, `together`]: two neighbouring pixels are on one surface if each point is as close to the other's plane as the angle between
their normals explains. The planes come from the shading normals. If they are not on one surface, the nearer pixel gets a full dark line.

### Causes
- **Dots on a twist, a ball and around a hole in a bend** [run].
  - Between the two pixels lies a third triangle, narrower than a pixel and tilted by a few degrees. The two pixels' own planes are nearly parallel, so the rule
    allows almost no offset, and the third triangle gives one.
  - The path between the pixels crossed three triangles in 573 of 574 false pairs on a post, 83 of 83 on a ball and 92 of 95 on a rounded cube.
  - Half-float normals are not the cause: exact normals give the same dots.
- **Coarse curved faces turn black** [run]. The shading normal leans away from the triangle's plane, so two pixels of one flat triangle already look like a step. This is
  item 3 of [the open items](2026-12-22-open-items.md). It is due: generated ground is such a face today, and so is a bent face of a `projectable` complex.
- **Stripes on a twist without cuts across are real edges** [run]. The two triangles of a band meet at about 22°, above the 20° from which an edge gets a full line. No line rule
  should remove them. Averaged normals do.
- **Breaks in an outline** [run]. Where a body hides another part of itself and both are seen almost edge-on, the angle between them explains nearly any offset, so no line is drawn.
  - On a bent plate this is rare. Of 72 views at 512², one had a real gap, of 45 pixel pairs: the planes were 4° apart, and the points about 75 pixel widths apart in depth.
  - The break that was first reported may be this one. I couldn't compare, because its camera isn't recorded.
- **Dashes along 90° edges** [run]. The rule's factor 1.25 is below the 1.41 that a right angle needs, so parts of the edge get a second line.

### How much is wrong
One picture of each at 512², outlines only, judged against rays through the same mesh [run]. "False" are dark pixels on a surface without a step or edge within a pixel.
"Missed" are pixels at a real one without a line.

| Shape | Surface pixels | False today | False, new rule | Missed today | Missed, new rule |
|---|---|---|---|---|---|
| Twisted post, 8 across | 52,429 | 96 | 1 | 0 | 0 |
| Twisted post, 1 across | 52,424 | 5 | 5 | 1 | 1 |
| Bent plate | 44,334 | 0 | 0 | 0 | 0 |
| Bent plate with holes | 41,349 | 5 | 0 | 0 | 0 |
| Cube made into a ball | 55,126 | 10 | 2 | 0 | 0 |
| Rounded cube | 76,679 | 78 | 4 | 1 | 1 |
| Coarse sphere, smooth normals | 53,657 | 52,327 (98%) | 0 | 0 | 0 |
| Generated ground | 72,679 | 36,974 (51%) | 6 | 4 | 3 |
| Small steps, gaps, boxes that touch | 54,399 | 2 | 2 | 0 | 1 |
| Box | 103,458 | 1 | 1 | 0 | 0 |
| Prism, 8 sides | 81,761 | 1 | 1 | 0 | 0 |

- **The view matters.** Over 24 views at 384² the post with 8 across had 6,778 false pixels, 1.0% of its surface [run].
- **Over 12 views at 384², the final rule in the renderer itself** on the RTX 5050, today and new [run, pressure test]:

| Shape | False today | False, new rule | Missed today | Missed, new rule |
|---|---|---|---|---|
| Twisted post, 8 across | 2,919 | 17 | 0 | 0 |
| Twisted post, 4 across | 4 | 5 | 16 | 1 |
| Twisted post, 1 across | 491 | 416 | 0 | 0 |
| Bent plate with holes | 268 | 7 | 2 | 2 |
| Cube made into a ball | 495 | 32 | 0 | 0 |
| Rounded cube | 716 | 63 | 1 | 1 |
| Coarse sphere, smooth normals | 487,146 | 2 | 0 | 6 |
| Generated ground | 168,961 | 17 | 71 | 78 |
| Small steps, gaps, boxes that touch | 10 | 11 | 9 | 10 |

## Part A: the change
- **A target for the triangle's own plane.** The prepass that writes face numbers also writes the plane's normal, from the derivatives of the position, packed in 32 bits.
- **The new rule.** On a flat triangle, 1 / depth changes evenly across the picture (in an orthographic view, depth does).
  1. From one pixel to the other, the change has to lie between what the planes of both pixels and of the first pixel's 8 neighbours give, with room for 0.05 pixels plus a
     millionth of the depth (for rounding, see "Pressure test"). Only neighbours of the same object count, and only if the edge to them is soft: planes or shading normals less than 20° apart.
  2. If not, a small offset still passes on one object, in proportion to the neighbours' tilt and at most 4 pixels deep. This is for triangles too narrow to have a pixel.
- **Shading normals** still decide how strong the line on an edge is (from 10° to 20°), and what the cavity shows.

**Advantages**
- It fixes the dots, the black faces and the dashes with one rule, without settings and without anything from the mesh.
- It is what makes averaged normals usable: with today's rule they turn `inspect` black (`bent-shading-limits`) [run].

**Costs**
- 4 bytes a pixel more in the prepass: 28 of the 32 bytes that all targets may have together [read], and 64 MB at 4096².
- On WARP an `inspect` frame of the post at 512² took 63 ms against 48 ms [run]. Both wrote the new target, so its own cost is not in the difference. On the RTX 5050 the
  difference was lost in the noise of reading the picture back.
- **The cavity gets wider at large widths.** `lines_width` fails: 32 pixels where it expects about 16 at a width of 8 and 1,024 pixels of height [run]. The test expects the gap that today's
  rule leaves in the band, and says so in a comment. The band is whole now, so the test has to change, and wide cavities look stronger.
- Every `inspect` picture changes a little, along 90° edges for example.
- **Time on the RTX 5050** [run, accumulated frames at 2048², per sample]: at the default width about 15 ms today and 19 ms with the new rule, at a width of 8 about 60 ms and 80 to 85 ms.
  On WARP at 512², 28 ms and 41 ms. Both rules ran with the new target written.
- **The prepass with face numbers has to run for the cavity too.** Today it runs only for outlines, face numbers or copies (`renderer.cc`, `faces`).

**What it makes worse: steps over the crest of gentle ground**
- Near a crest the ground is seen edge-on, so its own planes allow nearly any change of depth, and the ground behind it passes as the same surface. The limit of 4 pixels in step 2 doesn't
  apply here. In one frame of the generated ground a step 11.8 pixels deep has no line [run].
- On smooth rolling ground with slopes up to 14°, seen from 8° above the horizon, the new rule missed 42 of 144 pixel pairs with a step of 1 to 4 pixels, 17 of 170 with 4 to 16, and none of 553 above 16
  [run, simulated].
- An outline therefore fades out in dashes where a crest gets lower. Today's rule loses none of these on smooth ground, but only because it paints most of the ground black.

**What it doesn't fix**
- The gap on the plate in the one view above. Both parts are seen so nearly edge-on that their planes allow any depth.
- The faint light grid on a flat-shaded ball. It is the cavity on real facets; averaged normals remove it.
- Short ticks at the edges of a post without cuts across, once its normals are averaged (`bent-shading-posts`, right): 3,256 false pixels over 12 views, 1.8% of its surface [run].

**Other rules I tried** [run], false and missed pixels in 24 views:
- **The triangle's plane with today's formula:** black faces go, most dots stay (post 6,778 to 4,151).
- **Planes, with room for the neighbours' tilt:** few dots (29), but outlines vanish (ground 691 missed, post with 4 across 346).
- **A fixed amount of room:** loses 692 pixels of real small steps.
- **Groups of smoothly joined faces from the CPU:** few dots (11), but 982 missed on the ground, and every mesh needs its neighbours.

## Part B: where normals come from today
- **UberTopo** gives each face vertices of its own and one normal, so faces are flat. Only bent faces of a `projectable` complex get a normal for each corner
  (`dcc/complex_render.h`, `write_normals`) [read].
- **coredcc's** `GeometryBuffers` computes smooth normals from shared vertices when a block gives none [read].
- **forgedcc's** extractor copies what it gets (`render/extract/read_mesh.cc`) [read].
- `setPositions` with `split` turns each bent face into triangles with a face each, so afterwards every triangle is flat [read].

## Part B: the choices
"Off by" is the angle between the drawn normal and the shape that was meant, averaged over the surface [run].

| Shape | Flat, as today | Each corner within a face | Averaged, limit 25° to 30° |
|---|---|---|---|
| Post, 8 across | 1.66° | 1.28° | 0.15° |
| Post, 1 across | 7.93° | 6.88° | 0.96° |
| Bent plate | 0.17° | as flat | 0.00° |
| Ball, 12 pieces a side | 3.49° | as flat | 0.30° |
| Ball, 6 pieces a side | 6.96° | as flat | 1.00° |

1. **Flat, as today.** Shows the mesh as it is, and every real edge. A bend shows facets, and a twist without cuts across looks striped.
2. **A normal for each corner within a face.** Twists look nearly as smooth as with averaging. But a face has to stay whole and bent, which only `projectable` complexes allow. On split meshes
   it changes nothing, and neither on plates, balls and holes, whose faces are flat.
3. **Averaged across faces, up to an angle limit.** Smooth everywhere, and 90° edges stay sharp. It can hide real edges below the limit.
4. **Edges marked as soft by the commands that cut and bend** (a choice I add). An edge is soft if its two faces were one flat face before. This never hides a real edge.
   It needs a new value on UberTopo's edges, kept through every operator, file and copy, and a mesh made from arrays has no marks. Not prototyped.

### How to average
- **Weight each face by its angle at the corner.** Equal weights leave the post without cuts across 4.50° off instead of 0.96° [run].
- **A flat part keeps its normal** if it is at least twice as large as every other part at that corner. Without this, the flat part of a plate with 8 bands is up to 2.1° off next to the bend. With it, 0.00° [run].
- **Join faces only across edges with exactly two sides,** at the same positions [run].
- **A corner averages only faces within the limit of its own face** (new in draft 2). Joining from edge to edge isn't enough: around the tip of a cone every edge is soft, so the tip gets the cone's
  axis as its normal. `bent-review-cone` shows it. The new condition was tried only on the normals, in JavaScript [run].

  | Off by, limit 25° | Flat | Joined from edge to edge (prototype) | Only faces within the limit |
  |---|---|---|---|
  | Cone, 24 sides, 3 times as high as its radius | 2.79° | 17.80° | 0.92° |
  | Cone, 24 sides, as high as its radius | 1.62° | 8.79° | 0.70° |
  | Ball, 6 pieces a side | 5.95° | 0.97° | 1.05° |
  | Ball with 12 pieces, posts with 1 to 8 across | 1.70° to 7.87° | 0.12° to 0.69° | the same |

- **Leave smooth normals alone,** such as those of generated ground.

### How the limit is set
- **One limit for a whole render, or as the default: no.** At 25° a low roof loses its ridge, both its shading and its line, and a prism with 24 sides turns into a cylinder (`bent-shading-keep`) [run].
  Existing pictures would change without anyone asking.
- **For each mesh:** possible, but the neutral blocks and UberTopo would both have to know about shading.
- **For each object: recommended.** An attachment beside `render.ObjectShadows`, set by a command that can be undone. Without one the object is flat, so no existing picture changes.
- **25° as the value in the guide.** 24 sides (15°) and the post's 22° edges turn smooth. A prism with 12 sides (30°) stays faceted; at 30° only rounding decides that. At 40° it turns round [run].

### What goes wrong, and what doesn't
- **Sun and hard light on coarse shapes** [run]. The shadow follows the real facets, so on a ball with 6 pieces a side the light ends in a visible edge, and faint dotted seams show
  (`bent-shading-limits`). The seams are in flat pictures too, but hidden by the facets. With 12 pieces a side both are hard to see. Bounced light softens them.
- **Point and area lights** looked right on the coarse ball, and the point light on the post too [run, one view each].
- **The cut view** looked right on the rounded cube and the plate with holes [run, one view each]. Normals are averaged before the cut.
- **Hole rims and thin triangles** [run]: rims stay sharp, hole walls turn smooth, and the long triangles of the post without cuts across show only faint streaks.
- **Outlines** stay a polygon with any choice. More bands help there.
- **Normal maps:** relief starts from the shading normal and takes its directions from derivatives [read], so it should work. Not drawn.
- **Picking** uses only triangles [read]. The `normals` output gives the averaged normal, so it no longer tells how a face lies.
- **Comparing renders:** a normal that moves by 0.001 counts as a change [read]. Moving one corner will then also mark the faces next to those that moved [inferred].
  It can reach further: the rule for flat parts compares whole areas, so a corner that moves by 0.01 at the far end of a flat part can split that part. In one example the normals at an edge
  nobody touched turned by 6° [run, on the normals alone].
- **Time and memory:** 120 ms for 101,568 triangles in the prototype, on one thread, once each time the mesh changes [run, one measurement on a busy machine]. The mesh doesn't grow. Two objects
  that share a block but not a limit need two meshes, which the extractor can't hold today (see "What each repository changes") [read].

## Recommendation
- **A:** build the new rule, first and alone. It repairs pictures that mislead today, also for ground that UberTopo generates.
- **B:** choice 3, set for each object, flat by default. The guides for bending, twisting and smoothing set 25° in their examples.
  - **Main drawback:** a script has to ask for it. One that doesn't still gets facets.
  - Choice 4 can come later as a better default. It would use the same averaging.

## What each repository changes
- **forgedcc, A:** `shaders/lines.slang`, `shaders/mesh.slang`, `passes/prepass.cc`, `passes/lines.cc`, `passes/lists.cc`, `passes/frame.cc`, `pipeline/pipelines.cc`,
  `pipeline/plan.cc`, `formats.h`, and `renderer.cc` (when the prepass writes face numbers).
- **forgedcc, B:** the attachment and its command in `kits/renderkit`, the averaging as a file of its own in `render/extract`, a helper in `forgedcc-script`, and the docs.
  - **The limit in the key of a mesh is more than a field** [read]. In `extract.cc` the id of a mesh is the handle of its data block, and `dataOf` and `faceRef` turn it back into one. The id needs the
    limit, and those two need another way to the block. A change of limit also has to make the mesh stale, because today only a new version of the block does.
  - **Copies** (`instances.cc`) [read]: the prototypes' meshes, `BlockInstances` and `RenderPlacements` are kept once for each block and shared by its objects, and the names of copies are found through the
    block's handle. All of them need the limit too.
  - If two objects with one block and two limits are rare enough, the first version can refuse the second limit with a warning, and the ids can stay as they are.
- **For ubertopo-1:** nothing for the recommendation. Choice 4 would need the marks on edges.
- **For forge-planner (coredcc):** nothing.

## Stages
1. **The line rule** (part A, one pull request): the target, the rule, its tests, `readable-data.md`, `shapes.md`, item 3 of the open items, and the sentence about dots in `scripting-geometry.md`.
2. **Averaged normals** (part B, one pull request, after 1): the attachment, the averaging, copies, the script helper and the examples in the guides.

## Tests
- **Stage 1**
  - Twisted post, ball, coarse sphere and ground against rays, on WARP and hardware, with a limit on false and missed pixels in several views.
  - The scene of small steps, gaps and boxes that touch. An orthographic view of each.
  - An orthographic camera 1,000 to 30,000 view heights away, for a box, a ball and a sphere. The cavity without outlines gives the same picture as with face numbers.
  - A limit on missed steps at the crests of gentle ground, by the depth of the step.
  - `lines_width` with the whole cavity band. The other line tests unchanged.
  - `forgedcc_render_dump` with effects off gives the same hashes.
- **Stage 2**, mostly without a GPU
  - Normals against the exact shapes of the table above. Flat parts exact. 90° edges, the box and the prism with 8 sides to the last bit as before.
  - Cones, and a corner whose soft edges go all the way around it.
  - An object without the attachment gives the same bytes as before.
  - Undo, saving, copies, two objects with one block and two limits, the cut view, `inspect` with averaged normals.

## Claims to falsify
1. The dots come from a third triangle narrower than a pixel, not from rounding.
2. 1 / depth between two pixels on one bent surface stays between what the planes of the 9 pixels allow, but for triangles without a pixel.
3. The rule for small offsets doesn't hide real steps on one object that matter. It can hide some that are less than 4 pixels deep.
4. The derivatives give the right plane on every adapter, also for triangles smaller than a pixel, copies, mirrored objects and sheets.
5. One more target fits the limits of every device that forgedcc supports.
6. The new rule holds at widths above 2, at 4096², and in accumulated frames.
7. "A flat part keeps its normal" does no harm where a large flat face meets a curved one that isn't tangent to it.
8. Averaging in the extractor reaches every path to the picture: copies, parts with materials, the cut view and bounced light.
9. Nobody needs smoothing without asking for it, so flat is the right default.

## What I ran
- **Existing tests with the new rule,** on WARP and hardware: `faces_prepass`, `lines_outline`, `lines_smooth`, `lines_cavity`, `lines_sharpen` and `post_plain` pass; `lines_width` fails as described.
  `pipeline_*` pass, and `scene_preset`, `scene_faces`, `scene_compare_same` and `scene_compare_edges` on hardware.
- **After these tests I changed the rule once more:** edges between averaged normals count as soft. The pressure test ran the tests again with that rule.
- **At 1024² with lines 2 pixels wide,** nine shapes gave false pixels only in single digits, except the ground with 19. It missed 10 there, against 2 today.

## Pressure test
Done on 2026-12-28 by a reviewer who had the plan, the code and the prototype. Counts are from the renderer on the RTX 5050 unless a line says otherwise. "Simulated" is an independent copy of both rules
or of the averaging in JavaScript.

**Tests with the final rule,** on WARP and hardware [run]
- `scene_faces`, `scene_preset`, all `scene_compare_*`, `faces_prepass`, `lines_outline`, `lines_smooth`, `lines_cavity`, `lines_sharpen` and `post_plain` pass.
- `lines_width` fails on both, as the plan says, and passes on both with today's rule.
- With the added room for rounding, `faces_prepass`, `scene_preset` and the line tests other than `lines_width` pass again. The rest was not repeated.
- Not run: `pipeline_*` and `gpu_pipelines` (not built).

**What broke, and what changed in the plan**
- **Far orthographic cameras** [run]. The draft dropped today's allowance for rounding. A plain box at 512² has 2,806 dark pixels with either rule. From 3,300 view heights away the new rule drew 66,630 and today's still 2,806.
  It starts at about 1,300 view heights, and earlier in larger pictures [inferred]. Views that forgedcc frames itself stay close enough [read]. With a millionth of the depth as extra room the new rule drew 2,806 or 2,807
  at every distance up to 33,000, and the counts of the other pictures changed by at most one pixel. Now in the rule.
- **The cavity by itself** [run]. Without outlines and face numbers no plane is written, and the rule falls back to shading normals. On the coarse sphere 38,462 pixels differ from the picture with face numbers, by up to
  18 of 255. Now in the costs and the file list.
- **Claim 3, partly** [run]. Steps up to about 16 pixels deep can lose their line at the crest of gentle ground. Now in "What it makes worse", and in question 1.
- **Averaging at the tip of a cone** [run]. It was worse than flat shading. The new condition in "How to average" repairs it and costs nearly nothing elsewhere.
- **"The limit in the key of a mesh"** [read] was too short a description. See "What each repository changes".

**Claims that held**
- **1** [run, simulated]: today's rule still gives dots with exact depths and normals, so rounding isn't the cause. The third triangle was not checked again.
- **2** [run]: at most 63 false pixels over 12 views, except on the post without cuts across.
- **4** [run]: WARP gives nearly the same counts as hardware for four shapes, one view each. A mirrored post matches the plain one as well as today (76 pixels differ, 87 today), and a scaled one shows no jump in dark pixels.
  Sheets are separate renders [read]. Copies were drawn only as the ground's single copy.
- **5** [read]: 28 bytes in 6 targets. forgedcc asks for no more than the default limits, 32 bytes and 8 targets, so 4 bytes are left.
- **6** [run]: accumulated frames, and lenses down to 0.2°, show no jump in dark pixels. At 2048² with the default width there are at most 25 false pixels a picture. At a width of 8 at 1024² they rise to 1.7% on the ground,
  against 38% today. 4096² was not drawn.
- **7** [run, simulated]: a flat face beside a curve that starts at 10° or 20° stays exact, and on average the normals are no further off than with flat shading. The edge between them disappears, as every edge below the limit does.
- **8** [read]: averaging happens on the whole mesh before it is split by material and before the cut. Bounced light uses the triangles' planes for its rays.
- **Nothing changes unless asked** [run]: 84 files (pictures, depth, normals and ids of 7 scenes, plain, `inspect` and `studio`) are the same to the byte with and without the prototype, when neither part is on.
- **Small steps** [run, simulated]: flat laps of 0.1 to 2 pixels, sheets with gaps from 0.09 pixels, stairs, and boxes that touch or cross keep their lines, but for a few where today's rule fails too. On a curved shape, steps
  below about a quarter of a pixel are lost more often than today.
- **Time to average** [run]: 117 ms for 101,568 triangles.

**The two marks in `bent-marks`** [run]
- **The box at the top of the coarse sphere is a real edge.** The test mesh is open at both poles, and the line is the rim of that hole.
- **The dashes on the ground are real, but broken.** They are the ends of crests that hide ground behind them. The dashes are right, and the gaps between them are missed steps.

**Simpler ways**
- **Part A:** none found that is as good.
- **Part B:** refusing two limits on one block (question 3) saves most of the work in the extractor.

**Claim 9 is the owner's to decide** (question 2). Other users of the shading normal that the draft didn't name: ambient occlusion, the scattering blur, the point lights' shadow lookup and `normalAt` [read]. Smoothing
changes them too, and none was checked on its own.

**Not checked:** averaged normals with normal maps and UV seams, lists with many copies, `compareRenders` itself after a small edit, undo and saving (nothing exists yet), and adapters other than the RTX 5050 and WARP.

## Outcome of stage 1
Built on 2026-12-28 as part A describes, with the additions below. Everything here was measured with the renderer itself on the RTX 5050 unless a line says otherwise.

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

## Open
- The new rule on lists with many copies, and at 4096².
- Averaged normals with normal maps, and what `compareRenders` reports after a small edit.
- The dotted seams of the sun's shadow. They are there today, and are a matter of the shadow's offset, not of this plan.
- The outlines that both rules miss where surfaces are seen edge-on, and steps under a pixel deep at the crests of gentle ground.

## Questions for the owner
The owner answered yes to all three on 2026-12-28.

1. **Shall part A be built first, by itself?** Recommended: yes. All `inspect` pictures change a little, and wide cavities get stronger. The price is that outlines over the crests of gentle ground can break up where the
   step behind them is less than about 16 pixels deep. Today such ground is mostly black.
2. **Shall averaged normals be something an object asks for, with flat as the default?** Recommended: yes, with 25° in the guides. The other way is smooth by default, which hides
   shallow real edges.
3. **May the first version refuse two different limits on objects that share one block?** Recommended: yes, with a warning. Supporting both means new keys for meshes and lists of copies throughout the extractor.
