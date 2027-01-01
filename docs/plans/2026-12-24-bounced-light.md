# Bounced light (global illumination)

State: **draft 3, 2026-12-25.** Draft 1 was pressure-tested by a fresh agent (section 8); draft 2 has its changes, and stage 0
measured them. **Stage 0 is done and met its limit. Stage 1, the CPU part, stage 2, the renderer, and stage 3, the
settings and the guide, are built** (their outcomes are in section 5).

- **Asked for by the owner (2026-12-24):** basic global illumination in the renderer.
- **The recommendation changed.** The owner said yes to a plan for *bounce lights* (small temporary lights in accumulated
  frames). A simulation made for this plan found another way more exact at every size tried: rays from the visible
  surfaces, worked out on the CPU before the frame is drawn. This plan recommends that way, called *gathered light* here.
  Section 2 compares the two.

## 1. The problem
- Light doesn't bounce from walls ([headless.md](../headless.md), "Light and materials").
  - With `accumulate` at 1 the sky lights a room as if its walls weren't there.
  - With 64 samples and `environmentShadows`, only what sees a window is lit, and most of a room is almost black.
- In the simulated rooms (section 2) bounced light is about half of all light: 49% with sky through a window, 53% with sun
  as well, 56% in a closed room with a lamp. Seen from outside, the house gets 5% of its light that way.

### Goals
- Rooms by day and by lamplight look right, without a made-up environment light.
- It works with `accumulate` at 1 and above.
- The same call gives the same bytes. With the setting off, every output is byte for byte what it is today.
- It works on WARP, the default adapter, and on hardware.

### Not in this plan
- Mirror images of the room in shiny surfaces, light focused by glass or metal, and light through transparent materials
  (there are none yet).
- Interactive speed. The voxel field of the [pipeline's design](2026-12-17-renderer-pipeline.md) stays the candidate for that.

## 2. What was compared
A standalone C++ simulation, not the renderer. Four scenes of boxes with grey surfaces: a 6 × 5 × 3 m room seen from inside
(sky through a window; sky and sun through it; closed, with a lamp) and the same house from outside. The reference is path
tracing. Errors are given as fractions of the total light at the point.

**Bounce lights against gathered light,** both with 9 bounces, as the reference had:
- Bounce lights: N is lights × samples, so 2 lights in each of 64 samples is N = 128. The best of the ways tried to choose
  them, from 2,048 or 4,096 candidate points found from the visible surfaces.
- Gathered light: 256 × 192 points, 16 rays each, a cache with 0.5 m cells, a 9 × 9 blur that keeps edges.

| Scene | Bounce lights, N = 128: median, 95% below | N = 1,024 | Gathered: median, 95% below |
|---|---|---|---|
| Window, sky | 9.5%, 39% | 6.2%, 26% | 4.4%, 17% |
| Window, sky and sun | 12%, 38% | 5.8%, 25% | 4.3%, 14% |
| Closed, lamp | 6.6%, 28% | 3.4%, 17% | 1.6%, 5.8% |

- **Why bounce lights lose:** their error is the same over large areas, so it shows as blotches and false shadows, and no blur
  removes it. Their brightness must also be limited near corners, which darkens the picture: by 7 to 13% of the bounced light
  at N = 128. They would also share the limit of 16 lights.
- **The path-traced reference has its own noise,** mostly in the window rooms, where the noise makes up a large part of the
  error measured for gathered light. The noise makes gathered light look worse than it is, so the comparison still holds.

**How far to follow the light, and how many points.** A second run, read at the pixels of a 512 × 384 picture, with a better
reference (30,000 paths a point, no limit on bounces) and 0.5 m cells. "Ended by chance" is explained in section 3.

| Points, rays, blur, bounces | Window, sky | Window, sky and sun | Closed, lamp | Million rays |
|---|---|---|---|---|
| every 2nd pixel, 16, 9 × 9, 4 bounces | 13%, 26% | 17%, 35% | 11%, 17% | 1.2 to 1.5 |
| every 2nd pixel, 16, 9 × 9, ended by chance | 3.6%, 15% | 4.6%, 19% | 1.4%, 5.2% | 1.1 to 1.5 |
| every 4th pixel, 16, 5 × 5, ended by chance | 4.1%, 18% | 5.5%, 19% | 1.9%, 6.8% | 0.5 to 0.8 |
| **every 4th pixel, 32, 5 × 5, ended by chance** | 3.2%, 15% | 4.3%, 14% | 1.4%, 5.4% | 0.7 to 1.0 |

- Four bounces lose 16% of the bounced light in all three rooms. Draft 1 had that as its default.
- **This plan uses the settings in the bold row as its default.** Those settings are as accurate as a point at every second pixel with 16 rays, and cast about a third fewer rays.

**The sky's own light gains too.** With the sky gathered in the same rays (cells of 0.2 m), 95% of the points in the window
room are within 19% of all light. With `environmentShadows` and 64 samples, 95% are within 82% from the sky's part alone,
since few of its directions pass through the window. From outside the two are alike: 1.0% against 1.9%.

**What the simulation doesn't show:** real meshes, colors, textures, curved surfaces, light sources with a size, an
environment picture, or anything thinner than the distance between points. Its rays are tested against 12 boxes.

## 3. The design

### In short
1. Before the frame, the CPU finds the surface point behind every fourth pixel in each direction.
2. From each point it sends 32 rays over the hemisphere, more of them near the normal.
3. A ray that leaves the scene brings the environment's light. One that hits a surface brings the light which that surface
   reflects, taken from a cache.
4. The result is blurred along surfaces and uploaded as a quarter-size texture.
5. The shader reads it in place of the environment's diffuse light, in the way it reads AO today (`aoAt`).

### The scene for the rays
- coredcc's `GeometryBvh<TriangleSource<float>>`, over the drawn triangles in world space, less the scene's centre.
  - It finds the closest hit, may be asked by several threads, and breaks ties by the lowest triangle, so its answers don't
    depend on the order of work.
- **Objects with `visible` false are skipped.** They stay in the `RenderWorld`: hiding and the cut only mark them. The cut view
  also swaps meshes, so rays see the scene as it was cut.
- **All drawn objects are in the tree.** Those left out of shadows (`castsShadows` false) are found by the rays from the camera,
  since they receive light, and passed through by all other rays.
- **Back faces:** rays from the camera pass through them, as the main pass doesn't draw them. Mirrored objects count as the
  renderer counts them. Other rays are stopped by both sides, as in the shadow maps.
- **Kept in the document's render state,** and built again when a mesh, a transform, or the set of visible objects changes.
  Two trees are kept, so that a cut view and a whole view in turn don't rebuild it every time.
- **Memory:** a copy of every triangle of every object, also of objects that share a mesh. Above 8 million triangles (about
  0.4 GB, an estimate) the frame is drawn without gathered light, with a warning.

### The light a hit reflects
- **Color:** the hit's material. Fixed materials use their base color. A shading network uses averages worked out when it is
  compiled, of its base color and of its emission: the constant or the image's mean, else the block's own values.
  - Metals reflect as if they were matt, with their base color.
  - The GPU applies the exposure to emission, while lights arrive with it. The CPU does the same.
- **Light arriving at the hit:** the sun, the point, area and spot lights, the environment, and further bounces along a path.
  - **Many lamps:** a shadow ray to every lamp at every bounce makes six lamps cost twice as much as one. Stage 1 tries one lamp
    a bounce, picked by the light it could give there, and keeps it if the errors stay as they are.
  - A light with `shadowed` false gets no shadow ray, so that direct and bounced light agree.
- **Paths are ended by chance:** from the second bounce on, a path goes on with the chance of the surface's brightest channel,
  and its light is divided by that chance. On average nothing is lost, and dark scenes stop early. So there is no setting for
  the number of bounces. A path stops at 64 in any case.
- **The cache:** hits are sorted into cells by position and by the main direction of their normal. A cell's light is the mean
  of up to 256 paths, each from a different hit in it (128 until the owner chose 256 on 2026-12-25).
  - **Cell size** follows the size of a pixel in the world at the hit: the smallest power of two that is at least 32 pixels. It works for orthographic views, which
    most named views are, and for any field of view.
  - **Walls:** a cell can hold points on both sides of a wall, such as the floor inside and the ground outside. Hits share light
    only if they can see each other, tested with a short ray just above the surface. Its height is a share of the cell's size,
    not a fixed length, since a part may be 20 mm wide or drawn in millimetres.
  - **Thin gaps:** Stage 0 found rooms 2 to 5% too bright because light crossed thin gaps. In the case of a panel that hangs
    1 cm below the ceiling, points above the panel see the points beside it, but mustn't share light with them. One idea is to keep apart the hits whose normal soon meets a
    surface; stage 1 has to find what works.

### Rays aimed at what is small and bright
- Chance finds small sources too rarely. In a closed room lit only by a glowing panel, 16 rays gave these errors: 20% (95%
  are below) for a panel 1.2 m wide, 41% for 0.6 m, 72% for 0.3 m and 248% for 0.1 m.
- Each point therefore also aims 8 rays at sources, and each bounce of a path one, and the two ways of choosing are weighted against each other
  (the balance heuristic):
  - at **glowing triangles**, picked by power;
  - at the **environment picture's** bright parts, picked by `EnvironmentPoints`. It needs a new function that gives the chance
    of a direction. An environment of one color gets no such rays.

### The blur
- It compares depth and normals, and that isn't enough: the floors on both sides of a thin wall lie in one plane. Seen from
  above, a dark room's floor got 31% of the lit room's bounced light in the first point beside a 5 or 10 cm wall.
- **It therefore works outwards from the centre and stops at the first edge it meets,** first along rows, then along columns.
- **What remains:** a wall that falls between two points isn't seen by the blur, and may leak into the points beside it. The
  same goes for the reading at full size. A short ray between two neighbours before they share light is a possible remedy.
  Stage 1 measures whether it is needed.

### Noise that doesn't change
- Each point turns a fixed sequence of directions by an amount that depends only on its pixel. No clock and no thread number
  goes in, and cells are worked out in sorted order.
- Threads take small chunks of work, and each writes only its own results. Fixed bands were 14 to 66% slower with 8 threads.
  litestl's pool uses at most 12 threads.

### The renderer
- **Two textures of the renderer's own,** as AO's is, since bind group 0 may hold nothing from the pool:
  - light (`rgba16float`; the fourth channel is the share of the environment's light that arrives);
  - depth and normal (`rgba32float`: a half float can't hold a depth above 65,504), so that reading between points doesn't cross
    an edge or a corner.
- **A specialization constant,** `kGatheredLight` with id 65534, beside `kEnvironmentShadows`. A program without it stays what
  it is, and `ProgramKey` gets a field for it.
- **What it replaces:** `irradiance(view, s.normal)` in `environmentLight`. That function doesn't know the pixel, so the light is
  looked up in `reachingAt`, beside AO, and handed on. Every material, network and the scattering pass gets it from there.
- **With `environmentShadows` on,** the map along the environment isn't drawn: gathered light holds the sky's shadows already.
- **AO** then darkens only the environment's highlights, as it does with `environmentShadows`.
- **Highlights of the environment** are multiplied by the fourth channel, or a metal chair in a closed room would shine with the
  sky. This may go too far: metal in a room lit by a lamp could turn almost black. Stage 2 draws that case, and a glossy floor
  before a window, before this is settled.
- **Accumulated frames** gather once, for the unshifted camera, and every sample reads the same texture. The cost doesn't grow
  with `accumulate`.
- When a frame is unchanged, the renderer gathers no light and writes no textures.
  - One renderer serves every document of the process, so the textures say what they were made from: a hash of the document,
    camera, size, settings, lights, materials, visible objects and mesh versions is kept beside them, in the renderer.
  - Two documents or views drawn in turn gather every time.
- **A sheet** gathers once for each of its views.

### Settings
| Field | Default | Meaning |
|---|---|---|
| `bouncedLight.on` | false | Gathers light |
| `bouncedLight.rays` | 32 | Rays from each point, 4 to 256 |

- The result says how long it took (`gatherMs`) and how many rays it sent.
- The headless mode's `render` gets `bouncedLight`, for `studio`.

## 4. What it costs
- **Measured by the pressure test,** with coredcc's tree in a separate program: 512², 8 threads, a Core Ultra 9 386H with 16
  cores and other work on it. This was draft 1's default: every 2nd pixel, 16 rays, 4 bounces.
  - It has no blur, no aimed rays and no material lookups. The last column adds the test for walls, assuming that it divides
    evenly over the threads.

| Scene | Triangles | Time | With the test for walls |
|---|---|---|---|
| Bare room | 144 | 0.48 s | 0.57 s |
| Room, 200 things | 28,924 | 0.94 s | 1.1 s |
| Room, 1,000 things | 551,804 | 1.28 s | 1.4 s |
| The same, finer meshes | 2,265,212 | 1.56 s | 1.75 s |
| 1,000 boxes from outside | 12,012 | 0.51 s | 0.54 s |

- Draft 1 estimated 0.2 to 0.4 s and was wrong: a ray in a furnished room took 2.2 to 3.5 µs with its shading, not 0.8.
- **Building the tree** takes 0.24 s for 552,000 triangles and 0.9 s for 2.3 million, once for each change of the scene.
- **Stage 0 measured this plan's default** ([times and errors](../research/renderer-pipeline/results-bounced-light.md)): 0.6 to
  0.9 s for a furnished house with one lamp at 512² and 8 threads, and 1.5 to 1.7 s with six lamps. All of these stay under the
  owner's 2 s. At 768² the house takes 1.5 s, and 3.1 s with six lamps.
- The headless mode's 768² picture has 2.25 times the points. Each more light adds shadow rays.
- For comparison, 64 samples at 512² on WARP take 0.65 s without lights (100 boxes; [rendering.md](../rendering.md)).

## 5. Stages
Each ends with something that can be judged.

- **Stage 0: measure. Done 2026-12-25, limit met.** A program run by hand, on real render worlds: a furnished house made by script and 1,000 boxes. It
  times the new default, with the aimed rays, the test for walls and the blur, on 1 thread and on 8.
  - **Go on if** a furnished room at 512² takes at most 2 s with 8 threads, without building the tree (the owner's answer to
    question 2; it was 1 s before). If it takes longer, bring the numbers to the owner.
- **Stage 1: the CPU part,** `source/forgedcc/render/gather/`, with no GPU. Tests:
  - a closed box whose surfaces all glow with L and reflect a share a: every point gets πL / (1 − a), within a stated error;
  - an open plane under an even sky gets the sky's light, up to rounding;
  - the window room against long path tracing with no limit on bounces, within the errors of section 2;
  - rooms lit by glowing panels from 1.2 m down to 0.1 m, set into the ceiling and hanging 1 cm below it;
  - a dark room beside sunlit ground, both in one picture, and two rooms seen from above with walls of 5, 10 and 20 cm: the dark
    room stays dark. The simulation's own dark room can't be used, as rays slip through the seams between its boxes;
  - the same scene in metres and in millimetres, in perspective and orthographic views;
  - objects that are hidden, left out of shadows, mirrored, or open meshes; a sphere with 16 sides;
  - the same bytes with 1 thread and with 12;
  - the times of stage 0's scenes again: the furnished house, also with six lamps, stays under 2 s at 512² with 8 threads.
  - **Built 2026-12-25,** on branch `forgedcc/bounced-light`. [How it works](../renderer/bounced-light.md), and its
    [times and errors](../research/renderer-pipeline/results-bounced-light.md#stage-1). All tests above exist and pass.
    - **Times:** at 512² with 8 threads, gathering takes 0.78 s for the house of 521,616 triangles, and 0.82 s for that house with six lamps.
    - **Picking one lamp a bounce** was adopted, because the errors did not change.
    - **Networks** count with their average colors if these are a constant, an RGB node or an image. Images are averaged when
      light is gathered, not when the network is compiled, since the compiler doesn't see their pixels.
  - **What turned out differently:**
    - **Thin gaps need no rule.** Stage 0's rooms weren't too bright; too few points had been judged. Keeping covered hits apart
      made errors slightly larger, so it was left out.
    - **The blur needs the ray between neighbours.** Without it, points beside a 5 cm wall got up to 97% of the lit room's light.
      The result says which neighbours are linked, and stage 2 needs that for reading at full size.
    - **Points that the blur joins now take their ray directions from one shared, evenly spaced sequence.** Before, each point rotated a sequence of its own. Without it, the sky
      through a window missed section 2's error: 4.5% instead of 3.2%.
    - **An object left out of shadows gives no light if it glows,** as rays pass through it.
    - **256 paths for each cell** instead of 128 would take a third off the largest errors in the room with sky through a window,
      for 9 to 18% more time in the house. The owner chose 256 on 2026-12-25.
- **Stage 2: the renderer.** The textures, the constant and the shader, with the usual rules: `forgedcc_render_dump` unchanged
  with the setting off, at most 3% slower by default, no writes for an unchanged frame. Also:
  - documents A, B and A again, and two views in turn: each picture is the one a fresh process draws;
  - full-size pictures against path tracing, with railings and blinds thinner than the distance between points;
  - the two pictures of highlights from section 3.
  - **Built 2026-12-25,** on branch `forgedcc/bounced-light-renderer`. [How it works](../renderer/bounced-light.md#in-the-renderer), and
    its [times, errors and pictures](../research/renderer-pipeline/results-bounced-light.md#stage-2).
    - **The rules hold:** the dump's 104 files are byte for byte the same on WARP and on hardware with the setting off, the default
      frame is no slower on WARP, and an unchanged frame gathers, writes and encodes nothing.
    - **Times:** the furnished house at 512² takes 1.3 s on WARP and 0.9 s on hardware when its light is gathered new.
    - **Objects in several materials** give and reflect light by their parts (`materialOfTriangle`).
  - **What turned out differently:**
    - **Highlights: the share alone wasn't enough.** It turned metal black in a room lit by a lamp, as section 3 feared. Without it,
      metal and glossy floors in closed rooms shine with the sky. So the share stays, and the rest of the gathered light is
      reflected as if it came evenly from all round. A mirror shows one color, not the room.
    - **The second texture stores each point's position instead of its depth.** It also stores the normal and the links, packed into one number. The shader then
      needs no camera matrix to find a point's plane, and the links need no texture of their own.
    - **Reading at full size needs more than the links.** A link records that a wall stands between two points, but not which pixels lie on each side of the wall.
      The library now says where the wall stands, too (`Gathered::walls`).
    - **An object thinner than 4 pixels** often gets no gather point. Its pixels take light from 8 × 8 points around, mostly from
      those whose normals are like theirs. Balusters come out well; the edges of a blind's slats don't.
    - **The document's part of the hash** is a serial number of its `RenderCache`, never used twice, since the renderer doesn't
      know documents.
- **Stage 3: settings and guide.** The script and headless settings, the warnings, `rendering.md`, `headless.md` and pictures of
  rooms.
  - **Built 2026-12-25,** on branch `forgedcc/bounced-light-settings`. [The guide](../rendering/bounced-light.md) has the settings,
    the times and the limits.
    - **The preset `studio` turns on bounced light,** both in scripts and in the headless mode.
    - **`environmentShadows` stays in the preset,** for scenes too large for bounced light. It then needs `accumulate` above 1.
    - **Times:** a room of a house with 186 objects takes 0.5 s more at 512² and 1.2 s at 1024 × 768 for each new picture.
  - **What turned out differently:**
    - **Comparing renders:** moving a vase changes the color of 67% of a room's pixels by day, against 0.9% without bounced light.
      What changed in shape is still found exactly. By day 12% of the pixels differ by more than 2 levels of 255, so no small
      threshold would help. The guide says to compare with `inspect`, or with bounced light off.
    - **WARP pays for each sample too:** 64 samples of that room at 768² take 27 s, against 10 s without. On a graphics card a
      sample costs nearly the same.
    - **More rays help against blotches:** 128 make them clearly fainter, for 2.7 times the time. More samples don't help.
      The headless mode's `render` got `rays` for this afterwards.

## 6. Questions for the owner
Answered by the owner: 3 on 2026-12-25, when stage 2's times were known, and the others on 2026-12-24.

1. **Gathered light in place of bounce lights?** Yes.
2. **How long may it take?** 2 s for a furnished room at 512² is still useful, for beauty renders. The plan had asked for 1 s.
3. **Should `studio` turn it on?** Yes. It makes rooms right with one sample, but it changes every `studio` picture and adds the
   time of section 4.
4. **Should the sky light a room that a cut opens?** Yes. Shadows already see the scene as it was cut.
5. **May gathering stay on the CPU even when a hardware GPU adapter is available?** Yes. WebGPU has no ray tracing. A compute
   shader with its own tree could come later behind the same texture.

## 7. For forge-planner
- [Several materials in one object](https://github.com/joeedh/forgedcc/blob/forgedcc/mesh-materials/docs/plans/2026-12-24-object-materials.md)
  (draft 2, approved; its sections 4 and 5) and this plan don't conflict, but this one adds a reader of
  `RenderObject::material`.
- A ray's hit gives a triangle of a mesh, and needs that triangle's material. With parts that is a search in
  `RenderMesh::parts` by index, then `partMaterials`. `forEachMaterial` alone doesn't answer it, so a second function,
  `materialOfTriangle(world, object, triangle)`, is wanted beside it. This plan adds it, if that one is built first as expected.
- The cut view's own faces have no parts, so for them it returns `material`.
- The tree is built from `RenderMesh::indices` in their order, which parts keep.

## 8. Pressure test
By a fresh agent, 2026-12-24, on draft 1. It read the code, ran the simulation with changes, and timed the method with
coredcc's tree. This session read the code behind the first three findings again, and ran the simulation again for the fifth.

### What broke
| Finding in draft 1 | Change |
|---|---|
| The textures belong to one renderer for all documents, but the check for an unchanged frame was kept with each document: A, B, A drew A with B's light | The hash is kept beside the textures |
| Objects left out of shadows were left out of the tree, so the points behind them were lit in their place | All drawn objects are in the tree; only rays that aren't the camera's pass through them |
| Hidden objects do stay in the `RenderWorld` | They are skipped, and hiding one changes the tree |
| The cost was 2 to 5 times too low, and furnished rooms fail stage 0's limit | Fewer points, measured numbers, a question to the owner |
| 4 bounces lose 15 to 23% of the bounced light, and section 2 had tested 9 | Paths ended by chance |
| Small glowing panels are far too noisy | Rays aimed at glowing triangles |
| The blur carries light through walls of 5 and 10 cm seen from above | It stops at the first edge; a test |
| Cells sized by distance don't work for orthographic views | Sized by the pixel |
| The test for walls used a fixed 1 cm | A share of the cell's size |
| The open plane can't be exact with rays aimed at the environment, and `EnvironmentPoints` can't give a direction's chance | None for an environment of one color; a new function |
| Nothing was said of lights without shadows, of exposure on emission, of networks that glow, or of back faces | Each has a rule |
| Section 2 called a 95% figure the largest error, and gave a time that no document has | Corrected |

### What survived
- Gathered light beats bounce lights, and the tables are what the simulations print.
- coredcc's tree: the closest hit, ties, and queries from several threads.
- The same bytes with 1, 4, 8, 12 and 16 threads, in five scenes.
- The test for walls doesn't grow out of hand: 1.0 to 1.4 million more rays in the rooms, at most 20 groups in a cell.
- One place in the shaders serves fixed materials, networks and scattering; constant id 65534 is free; two more textures fit.
- Section 7 agrees with the plan for several materials in one object.

### Still open
- The highlights' factor, thin railings at full size, and coarse meshes with smooth normals: stages 1 and 2 test them.
- The new default's time, and the exactness of the aimed rays: stage 0 and stage 1.
