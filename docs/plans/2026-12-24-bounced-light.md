# Bounced light (global illumination)

State: **draft 1, 2026-12-24.** Not pressure-tested yet, not approved. Nothing is built.

- **Asked for by the owner (2026-12-24):** basic global illumination in the renderer.
- **The recommendation changed.** The owner said yes to a plan for *bounce lights* (small temporary lights in accumulated
  frames). A simulation made for this plan found another way more exact at every size tried: rays from the visible
  surfaces, worked out on the CPU before the frame is drawn. This plan recommends that way, called *gathered light* here.
  Section 2 compares the two.

## 1. The problem
- Light doesn't bounce from walls ([headless.md](../headless.md), "Light and materials").
  - With \`accumulate\` at 1 the sky lights a room as if its walls weren't there.
  - With 64 samples and \`environmentShadows\`, only what sees a window is lit, and most of a room is almost black.
- In the simulated rooms (section 2) bounced light is about half of all light: 49% with sky through a window, 53% with sun
  as well, 56% in a closed room with a lamp. Seen from outside, the house gets 5% of its light that way.

### Goals
- Rooms by day and by lamplight look right, without a made-up environment light.
- It works with \`accumulate\` at 1 and above.
- The same call gives the same bytes. With the setting off, every output is byte for byte what it is today.
- It works on WARP, the default adapter, and on hardware.

### Not in this plan
- Mirror images of the room in shiny surfaces, light focused by glass or metal, and light through transparent materials
  (there are none yet).
- Interactive speed. The voxel field of the [pipeline's design](2026-12-17-renderer-pipeline.md) stays the candidate for that.

## 2. What was compared
A standalone C++ simulation, not the renderer. Four scenes of boxes with grey surfaces: a 6 × 5 × 3 m room seen from inside
(sky through a window; sky and sun through it; closed, with a lamp) and the same house from outside. The reference is path
tracing with 8 more bounces. An error is a share of all light at the point.

**Bounce lights.** N is lights × samples, so 2 lights in each of 64 samples is N = 128. The best of the ways tried to choose
them at each N, starting from 2,048 candidate points found from the visible surfaces:

| Scene | N | Median error | 95% are below |
|---|---|---|---|
| Window, sky | 128 | 9.5% | 39% |
| Window, sky | 1,024 | 6.2% | 26% |
| Window, sky and sun | 128 | 12% | 38% |
| Window, sky and sun | 1,024 | 5.8% | 25% |
| Closed, lamp | 128 | 6.6% | 28% |
| Closed, lamp | 1,024 | 3.4% | 17% |

**Gathered light.** 256 × 192 points, 16 rays each, a cache with 0.5 m cells, a 9 × 9 blur that keeps edges:

| Scene | Median error | 95% are below | Rays for the picture |
|---|---|---|---|
| Window, sky | 4.4% | 17% | 1.5 million |
| Window, sky and sun | 4.3% | 14% | 1.9 million |
| Closed, lamp | 1.6% | 5.8% | 2.3 million |
| House from outside | 0.2% | 1.8% | 0.7 million |

- **Why bounce lights lose:** their error is the same over large areas, so it shows as blotches and false shadows, and no blur
  removes it. Their brightness must also be limited near corners, which darkens the picture: by 7 to 12% of the bounced light
  at N = 128. They would also share the limit of 16 lights.
- **The sky's own light gains too.** With the sky gathered in the same rays (cells of 0.2 m), 95% of the points in the window
  room are within 19% of all light. \`environmentShadows\` with 64 samples has an error of up to 82% there from the sky's part
  alone, since few of its directions pass through the window.
  - From outside the two are alike: 1.0% against 1.9%.
- **What the simulation doesn't show:** real meshes, colors, textures, curved surfaces, light sources with a size, an
  environment picture, or times. Its rays are tested against 12 boxes.

## 3. The design

### In short
1. Before the frame, the CPU finds the surface point behind every second pixel in each direction.
2. From each point it sends 16 rays over the hemisphere, more of them near the normal.
3. A ray that leaves the scene brings the environment's light. One that hits a surface brings the light which that surface
   reflects, taken from a cache.
4. The result is blurred along surfaces and uploaded as a half-size texture.
5. The shader reads it in place of the environment's diffuse light, as it reads AO today (\`aoAt\`).

### The scene for the rays
- coredcc's \`GeometryBvh<TriangleSource<float>>\`, over the render world's triangles in world space, less the scene's centre.
  - It finds the closest hit, may be asked by several threads, and breaks ties by the lowest triangle, so its answers don't
    depend on the order of work.
  - A \`RenderWorld\` is what is drawn: hidden objects are out of it and the cut view has cut it. Rays see the same scene.
- **Objects left out of shadows** (\`castsShadows\` false) are left out here too: they are lit, but block and reflect nothing.
- **Kept between calls** with the document's render state, not in the shared renderer. It is built again when a mesh, a
  transform or the set of objects changes.
- **Memory:** a copy of every triangle of every object, also of objects that share a mesh. A limit (8 million triangles)
  turns gathered light off for the frame, with a warning. Trees shared between such objects can come later.

### The light a hit reflects
- **Color:** the hit's material. Fixed materials use their base color. A shading network uses one average color, worked out
  when it is compiled: the constant or the image's mean behind its base color, else the block's own base color.
  - Metals reflect as if they were matt, with their base color.
  - Emission counts, so glowing panels light a room.
- **Light arriving at the hit:** the sun, the point, area and spot lights, each with a shadow ray, the environment, and
  further bounces by following a path, up to \`bounces\` in all.
- **The cache:** hits are sorted into cells by position and by the main direction of their normal. A cell's light is the mean
  of up to 128 paths, each from a different hit in it.
  - **Cell size** follows the distance from the camera, in powers of two, so that near and far cells cover about the same
    number of pixels.
  - **Walls:** a cell can hold points on both sides of a wall, such as the floor inside and the ground outside. Hits share light
    only if they can see each other, tested with a short ray 1 cm above the surface. In the simulation this cost 0.8 million
    more rays at 16 rays a point.
    - The simulation had no scene where this mattered: its dark room never had hits outside. Stage 1 needs such a test.

### Noise that doesn't change
- Each point turns a fixed sequence of directions by an amount that depends only on its pixel. No clock and no thread number
  goes in, and cells are worked out in sorted order.
- Work is split over threads by rows and by cells, and each writes only its own results.

### Bright spots in an environment picture
- A small bright sun in a picture would be found by few rays and give bright specks. \`EnvironmentPoints\` already picks
  directions by brightness, on the CPU. Each point sends 4 of its rays there, and the two ways of choosing are weighted
  against each other (the balance heuristic).

### The renderer
- **Two half-size textures of the renderer's own,** as AO's is, since bind group 0 may hold nothing from the pool:
  - light (\`rgba16float\`; the fourth channel is the share of rays that reached the environment);
  - depth and normal, so that reading between texels doesn't cross an edge or a corner.
- **A specialization constant,** \`kGatheredLight\` with id 65534, beside \`kEnvironmentShadows\`. A program without it stays what
  it is, and \`ProgramKey\` gets a field for it.
- **What it replaces:** \`irradiance(view, s.normal)\` in \`environmentLight\`. Every material, network and the scattering pass gets
  it from there.
- **With \`environmentShadows\` on,** the map along the environment isn't drawn: gathered light holds the sky's shadows already.
- **AO** then darkens only the environment's highlights, as it does with \`environmentShadows\`.
- **Highlights of the environment** are also multiplied by the fourth channel, compared with an open surface. Otherwise a metal
  chair in a closed room shines with the sky.
- **Accumulated frames** gather once, for the unshifted camera, and every sample reads the same texture. The cost doesn't grow
  with \`accumulate\`.
- **An unchanged frame** gathers nothing and writes nothing: the document's state keeps a hash of the camera, size, lights,
  materials, objects and mesh versions that the textures were made from.

### Settings
| Field | Default | Meaning |
|---|---|---|
| \`bouncedLight.on\` | false | Gathers light |
| \`bouncedLight.rays\` | 16 | Rays from each point, 4 to 256 |
| \`bouncedLight.bounces\` | 4 | How often light may bounce, 1 to 16 |

- The result says how long it took (\`gatherMs\`) and how many rays it sent.
- The headless mode's \`render\` gets \`bouncedLight\`, for \`studio\`.

## 4. What it costs
Estimates, to be replaced by stage 0's measurements:
- A 512² picture has 65,536 points. From the simulation, 16 rays a point and 0.5 m cells need 2.0 to 3.1 million rays for
  the rooms, and up to 4.1 million with the test for walls.
- coredcc measured 0.81 µs for a random ray among 10,000 triangles on one thread. That gives 1.6 to 3.3 s of work, or 0.2 to
  0.4 s if 8 threads share it perfectly. Larger scenes are slower.
- The headless mode's 768² picture has 2.25 times the points.
- For comparison, 64 samples at 512² on WARP take 0.65 s without lights and 0.95 s with one point light (100 boxes).

## 5. Stages
Each ends with something that can be judged.

- **Stage 0: measure.** A program run by hand, on real render worlds: a house made by script and 1,000 boxes. It gives times
  for the tree and for the rays, on 1 thread and on all.
  - **Go on if** a room at 512² with 16 rays takes at most 1 s with 8 threads. If not, bring the numbers to the owner.
- **Stage 1: the CPU part,** \`source/forgedcc/render/gather/\`, with no GPU. Tests:
  - a closed box whose surfaces all glow with L and reflect a share a: every point gets exactly πL(1 − aⁿ⁺¹)/(1 − a) after n
    bounces;
  - an open plane under an even sky gets exactly the sky's light;
  - the window room against long path tracing, within the errors of section 2;
  - a dark room beside sunlit ground, both seen in one picture: the room stays dark;
  - the same bytes with 1 thread and with 16.
- **Stage 2: the renderer.** The textures, the constant and the shader, with the usual rules: \`forgedcc_render_dump\` unchanged
  with the setting off, at most 3% slower by default, no writes for an unchanged frame.
- **Stage 3: settings and guide.** The script and headless settings, the warnings, \`rendering.md\`, \`headless.md\` and pictures of
  rooms.

## 6. Questions for the owner
1. **Gathered light in place of bounce lights?** Recommended, for section 2's reasons.
2. **Should \`studio\` turn it on?** Recommended, once stage 2's times are known. It would make rooms right with one sample, but
   it changes every \`studio\` picture and adds the time of section 4.
3. **Is it all right that this work stays on the CPU, also with a hardware adapter?** WebGPU has no ray tracing. A compute
   shader with its own tree could come later behind the same texture.

## 7. For forge-planner
- [Several materials in one object](https://github.com/joeedh/forgedcc/blob/forgedcc/mesh-materials/docs/plans/2026-12-24-object-materials.md)
  (draft 1, its sections 4 and 5) and this plan don't conflict, but this one adds a reader of \`RenderObject::material\`.
- A ray's hit gives a triangle of a mesh, and needs that triangle's material. With parts that is a search in
  \`RenderMesh::parts\` by index, then \`partMaterials\`. \`forEachMaterial\` alone doesn't answer it, so a second function,
  \`materialOfTriangle(world, object, triangle)\`, is wanted beside it. Whichever plan is built second adds it.
- The tree is built from \`RenderMesh::indices\` in their order, which parts keep.

## 8. Pressure test
Not done yet.
