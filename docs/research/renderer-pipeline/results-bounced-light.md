# Bounced light: times and errors

Stage 0's measurements come first, then [stage 1's](#stage-1) and [stage 2's](#stage-2).

For the plan [Bounced light](../../plans/2026-12-24-bounced-light.md). Measured on 2026-12-25 with `forgedcc_gather_times`
(`tests/render/gather/`, run by hand), without a GPU.

- **Machine:** Core Ultra 9 386H with 16 cores, RelWithDebInfo. Other programs kept 5 to 11 cores busy the whole time.
- **Settings:** a point at every 4th pixel, 32 rays, cells at least 32 pixels wide, 8 aimed rays from each point and 1 at each
  bounce, paths ended by chance.
- **Worlds** are made in C++, not by a script. The test house has six rooms, and a sun and one lamp light it. Some tables use other lights and say so.

## Times
In ms, with 8 threads, without building the tree. Medians of 5 runs.

| Scene | 512² | 768² | Of 512²: first rays | Paths | Million rays at 512² |
|---|---|---|---|---|---|
| Bare room, sky and sun | 177 | 395 | 58 | 69 | 1.22 |
| Furnished house, 30,336 triangles | 617 | 1,346 | 158 | 383 | 2.37 |
| Furnished house, 521,616 | 724 | 1,458 | 190 | 442 | 2.38 |
| Furnished house, 2,067,216 | 688 | 1,488 | 178 | 431 | 2.39 |
| The 521,616 house with six lamps | 1,482 | 3,093 | 194 | 1,208 | 5.11 |
| The 521,616 house, a glowing panel for the lamp | 748 | 1,633 | 225 | 445 | 2.05 |
| 1,000 boxes from outside | 65 | 146 | 21 | 11 | 0.54 |
| Room with a glowing panel | 198 | 469 | 74 | 81 | 1.25 |

- **Run again by another session** with 10 to 11 cores busy elsewhere: 932 ms for the 521,616 house (best run 697), and
  1,745 ms with six lamps. The light was the same, bit for bit.
- With only **one thread,** the gather for the 521,616 house at 512² takes 5.4 s (one run).
- **Draft 1's setting** (every 2nd pixel, 16 rays, 4 bounces) takes 1.2 to 1.9 s in the houses, and 3.4 s with six lamps.
- **Every lamp gets a shadow ray at every bounce,** which is why six lamps cost twice as much as one.
- **Cell size:** 16 pixels took 1,040 ms in the 521,616 house and 64 pixels took 630 ms (single runs).
- **Building the tree,** 8 threads: about 20 ms for 30,000 triangles, 0.31 to 0.44 s for 500,000, 1.0 to 2.2 s for 2 million.

## Errors
At the points of a 512 × 384 picture, about 490 of them, against long path tracing in the same program. Each error in the table is given as a fraction of
all the light at that point.

| Room | Median, 95% below | All light against the reference | Noise of the reference | Without aimed rays |
|---|---|---|---|---|
| Window, sky | 5.1%, 16% | 0.996 | 1.8%, 5.8% | |
| Window, sky and sun | 2.8%, 9.8% | 0.991 | 1.3%, 4.4% | |
| Closed, lamp | 1.2%, 4.6% | 1.003 | 1.0%, 3.2% | |
| Glowing panel 1.2 m | 2.2%, 6.9% | 1.004 | 1.6%, 4.8% | 5.1%, 16% |
| Glowing panel 0.6 m | 3.8%, 11% | 0.990 | 2.8%, 9.4% | 10%, 37% |
| Glowing panel 0.3 m | 4.6%, 14% | 0.998 | 3.7%, 12% | 24%, 80% |
| Glowing panel 0.1 m | 12%, 41% | 0.991 | 12%, 38% | 39%, 278% |
| Furnished house, 30,336 triangles | 2.8%, 19% | 1.003 | 1.1%, 5.0% | |

- **The 0.1 m panel can't be judged:** the reference is as noisy as the result.
- **A closed glowing box** has πL / (1 − a) on average within 0.11%, for a of 0, 0.5 and 0.8. With aimed rays the worst point is
  6.4% off.
- A run with 1 thread and a run with 8 threads produce **identical bytes.**

## What it showed about the plan
- **The test for walls lets light out of thin gaps.** A glowing panel 1 cm below the ceiling lit the ceiling around it: points
  above the panel and beside it see each other through the gap, so they shared their light. Rooms came out 2 to 5% too bright.
  In these measurements the panels are set into the ceiling.
- **Not in the program:** environment pictures, lights with a size or a cone, averaged colors of networks, and reading at full
  size. Objects left out of shadows, mirrored objects and orthographic views are written but not tested.
- **Corrected by stage 1:** the 2 to 5% came from judging too few points, not from the light. See "Thin gaps" below.

## Stage 1
Measured on 2026-12-25 with the library (`source/forgedcc/render/gather/`), on the same machine.

### Times
In ms at 512², 8 threads, medians of 5 runs, without building the tree. Other programs kept 2 to 5 cores busy.

| Scene | Stage 0 | Stage 1 | Million rays |
|---|---|---|---|
| Bare room, sky and sun | 177 | 176 | 1.26 |
| Furnished house, 30,336 triangles | 617 | 685 | 2.41 |
| Furnished house, 521,616 | 724 | 784 | 2.41 |
| Furnished house, 2,067,216 | 688 | 802 | 2.41 |
| The 521,616 house with six lamps | 1,482 | 824 | 2.47 |
| The 521,616 house, a glowing panel for the lamp | 748 | 773 | 2.08 |
| 1,000 boxes from outside | 65 | 69 | 0.55 |
| Room with a glowing panel | 198 | 192 | 1.28 |

- **At 768²** the house with six lamps takes 1,807 ms (3 runs), against 3,093 in stage 0.
- **Threads,** the 521,616 house, one run each: 6,147 ms with 1, 779 with 8, 587 with 12. The light was the same.
- **Tree and lights,** 8 threads: 20 ms for 30,000 triangles, 372 for 500,000, 1,257 for 2 million. When the tree is kept:
  0.4, 3.4 and 14 ms.

### Errors
At about 490 points of a 512 × 384 picture, against path tracing with ten times stage 0's paths in the window rooms
(`render_gather_long`).

| Room | Median, 95% below | All light | Noise of the reference | Section 2 of the plan |
|---|---|---|---|---|
| Window, sky | 3.2%, 14% | 1.8% off | 0.9%, 2.9% | 3.2%, 15% |
| Window, sky and sun | 1.8%, 8.4% | 0.5% off | 0.7%, 2.0% | 4.3%, 14% |
| Closed, lamp | 0.7%, 3.0% | 1.2% off | 0.3%, 0.9% | 1.4%, 5.4% |
| Furnished house, 30,336 triangles | 2.4%, 17% | 0.5% off | 0.9%, 3.7% | |
| The same with six lamps | 2.3%, 15% | 0.1% off | 1.0%, 3.8% | |

Rooms lit by a glowing panel alone, with fewer paths (`render_gather_panels`, `render_gather_hanging`):

| Panel | Set into the ceiling | Noise | 1 cm below it | Noise |
|---|---|---|---|---|
| 1.2 m | 2.2%, 9.1% | 1.8%, 5.6% | 2.9%, 11% | 2.7%, 8.2% |
| 0.6 m | 3.4%, 11% | 2.4%, 8.2% | 5.4%, 15% | 3.2%, 12% |
| 0.3 m | 6.3%, 15% | 2.2%, 12% | 8.1%, 30% | 6.3%, 24% |
| 0.1 m | 8.3%, 30% | 1.7%, 28% | 20%, 50% | 9.3%, 46% |

- **The 0.1 m panels can hardly be judged:** the reference is almost as noisy as the result.

### One lamp a bounce: kept
| Scene | All lamps | One lamp |
|---|---|---|
| Closed room, eight lamps | 1.5%, 5.3%; 3.25 million rays | 1.6%, 5.0%; 1.05 million |
| House of 30,336 triangles, six lamps | 2.8%, 17.7%; 998 ms | 3.0%, 16.5%; 539 ms |
| House of 521,616 triangles, six lamps | 1,526 ms | 824 ms |

- All lamps at the first bounce and one after it was no better (2.8%, 16.7%, 687 ms), so it was left out.

### Thin gaps: nothing changed
- I tested **the idea** of storing ray hits separately when another surface covers the hit point at a short distance. With panels 1 cm below the ceiling:

| Panel | As it is | Kept apart if covered within 1/8 of the cell |
|---|---|---|
| 1.2 m | 2.0%, 7.8% | 2.1%, 8.2% |
| 0.6 m | 3.5%, 12.8% | 3.7%, 14.0% |
| 0.3 m | 6.8%, 25.6% | 7.2%, 32.9% |

- **It doesn't help,** nor with 1/16 to 1/2 of the cell, and it was taken out again.
- **Why stage 0 found rooms too bright:** a strip of ceiling beside the panel is very bright and narrower than the distance
  between two points. The blur spreads it to the points around. Judged at every 25th point, the sum depends on whether one of
  those falls into the strip. With every point judged, the 1.2 m panel's room has 0.999 of the light it should have.
- I also tried **other heights** for the ray that looks for walls, from 1/32 to 1/4 of the cell. In rooms where a wall ends 1 or
  3 cm above the floor, all these heights gave identical errors.

### Two rooms seen from above
The most light in a dark room, as a share of the mean light beside it.

| Walls | As it is | Cells not divided | Blur without a ray between points |
|---|---|---|---|
| 5 cm | 0 | 25% | 97% |
| 10 cm | 0 | 21% | not measured |
| 20 cm | 0 | 18% | not measured |

- **With a gap of 1 cm** below a 5 cm wall, up to 2.4% comes through, and a point gets at most 2.2% too much (21% with cells not
  divided).

### Sequences shared by the blur's points: kept
Errors before and after.

| Room | Each point its own | Shared |
|---|---|---|
| Window, sky | 4.5%, 15.7% | 3.2 to 3.3%, 15.0 to 15.4% |
| Window, sky and sun | 2.5%, 9.1% | 1.9%, 8.1 to 8.4% |
| Closed, lamp | 0.9%, 3.6% | 0.9%, 3.3% |

### More paths for each cell: 256
The owner chose 256 on 2026-12-25, instead of the plan's 128. **The tables above were measured with 128.**

| Paths | Window, sky | Window, sky and sun | House, 30,336 triangles | The same, six lamps |
|---|---|---|---|---|
| 128 | 3.6%, 15.0% | 2.0%, 8.6% | 2.7%, 18.7%; 629 ms | 2.6%, 16.3%; 596 ms |
| 256 | 3.1%, 10.1% | 1.6%, 6.7% | 2.5%, 16.5%; 688 ms | 2.5%, 14.7%; 706 ms |
| 512 | 2.6%, 8.8% | not measured | 794 ms | 909 ms |

### Round objects of few sides
- On a sphere with 16 sides, single points near the edges had no neighbour to share light with, and were up to 13% off. Their
  smooth normal leans away from the triangle, so points of the same triangle seemed to lie in different planes. With either
  normal allowed, the worst point is 5.7% off.

### With 256 paths
Measured on 2026-12-25, after the owner's choice.

| Room | Median, 95% below | All light |
|---|---|---|
| Window, sky | 2.8%, 9.8% | 0.04% off |
| Window, sky and sun | 1.4%, 6.2% | 0.1% off |
| Closed, lamp | 0.5%, 2.3% | 0.4% off |
| Furnished house, 30,336 triangles | 2.3%, 17% | 0.8% off |
| The same with six lamps | 2.3%, 14% | 0.6% off |

- **Times** at 512² with 8 threads: the house of 521,616 triangles takes 1,000 ms with one lamp and 1,008 with six (medians of 3
  runs). Other programs kept about 10 of the 16 cores busy, against 2 to 5 for the tables above, so the two don't compare.

### Panels of 0.1 m: no light lost or made up
- **What went wrong:** with 256 paths, `render_gather_panels` failed for the 0.1 m panel (median 11.6%, limit 9.7%). It had passed
  with 128 by a lucky draw. Over eight cameras the median was 6 to 15% with either number.
- **Why:** the panel's sides glow and light a narrow, very bright strip of ceiling. Few rays find it.
  - A reference of 8,192 paths a point mostly misses the strip. The reference is too dark, although the two halves of its paths give matching results. With 32,768 paths its
    noise went up, from 1.7 to 4.0%, instead of down to half.
  - One picture's light is up to 11% off in all, to either side.
- I found **no bias.** Summed over every point and 16 cameras, the gathered light was 0.995 times the reference's light. It was 0.977 times the light of a second reference that does not aim its rays and is therefore noisier.
- **The tests now:** `render_gather_small_panels` compares all the light over four cameras (0.3% and 1.6% off, limit 5%). The errors at
  points are judged in `render_gather_long`, against 32,768 paths. The limits for them are the same as before.

### The long check with 256 paths
`forgedcc_gather_tests long`, run once on 2026-12-25: passed, in 138 s. The rooms with a window or a lamp gave the numbers above.

| Panel of 0.1 m | Median, 95% below | All light | Noise of the reference | Limits |
|---|---|---|---|---|
| Set into the ceiling | 6.6%, 21% | 6.6% off | 4.3%, 16% | 12%, 41%; 20% |
| 1 cm below it | 16%, 56% | 22% off | 7.9%, 26% | 23%, 76%; 30% |

- One panel hanging below the ceiling stays the hardest case: all light at the judged points was 22% off.

## Stage 2
Measured on 2026-12-25 with the renderer (`forgedcc_bounced_tests` and `forgedcc_bounced_pictures` in `tests/render/bounced/`), on the
same machine. Hardware is an RTX 5050 laptop GPU.

### Whole frames
The furnished house of 108,168 triangles at 512², with a sun and one lamp. Medians in ms.

| | Light off | Gathered new | Of it gathering | Unchanged |
|---|---|---|---|---|
| WARP, 3 rounds | 265 | 1,299 | 890 | 393 |
| Hardware, 3 rounds | 14.7 | 916 | 903 | 10.8 |
| Hardware again, 2 rounds, quieter machine | 10.5 | 863 | 842 | 15.6 |

- Before the WARP rounds, other work was using about 60% of all cores. I did not record the **load** during the WARP rounds or the first hardware rounds. During the run in the last row the load was about 20%.
- At 512², WARP and hardware both gather in less than 2 s, the limit that the owner set. At 1024 × 768 the same house takes 2.0 to 2.7 s to gather.
- In the house, reading the gathered light in the shader takes WARP about 130 ms a frame. On hardware the difference is less than the noise.

### The default frame, with the setting off
`forgedcc_render_times 100 warp 512 --cores 3 --repeat 15`, the build before stage 2 and the one after it in turns. Best render time
of each run, in ms.

| Load | Before | After |
|---|---|---|
| 30 to 67% | 51.8, 51.3, 48.3, 44.6 | 45.9, 49.2, 47.2, 45.2 |
| 30 to 38% | 46.2, 44.6, 45.1, 44.1 | 43.9, 44.1, 45.5, 44.7 |

- I found no slowdown in the default frame. In the quieter runs, the mean of the best times is 1% lower than before. Single runs differ by up to 5%, so
  a difference of 1 or 2% can't be ruled out.

### Errors at full size
Against path tracing at the pictures' own pixels. An error is a share of all light at the pixel. WARP and hardware give the same
numbers to within 0.1%.

| Picture | Median, 95% below | All light | Noise of the reference |
|---|---|---|---|
| Closed room, lamp | 1.0%, 4.3% | 0.6% off | 1.1%, 3.4% |
| Window, sky | 2.2%, 7.6% | 0.2% off | 1.7%, 4.3% |
| Furnished house | 3.0%, 30% | 1.2% off | 1.7%, 7.8% |
| Balusters of 1 cm, 1 or 2 pixels wide | 2.1%, 18% | 0.5% off | 1.2%, 4.2% |
| What is behind them | 1.1%, 3.9% | 0.1% off | 1.0%, 3.1% |
| Slats of 3 mm before the sky | 14%, 69% | 3.6% off | 1.6%, 7.1% |
| Of them, the edges alone | 11%, 321% | 38% too bright | 5.7%, 19% |
| What is around the slats | 3.7%, 15% | 2.9% off | 2.2%, 7.3% |
| Lit floor within 7.5 cm of a 5 cm wall | 3.7%, 8.1% | 4.6% too bright | 1.2%, 2.9% |
| Room at 203 × 149 | 1.4%, 4.6% | 1.3% off | 1.0%, 3.2% |
| Room opened by a cut | 0.6%, 3.9% | 0.0% off | 0.5%, 1.7% |

- **Slats:** the library's own points there are already 8.1%, 54% off. The two sides of a slat get very different light, and its edge
  is less than a pixel high.
- I tested for **leaks** through walls 5 cm thick, in five views. A dark room beside a lit room receives exactly 0 light, and so does a dark room beside the lit outdoors. Before the shader checked which side of the wall a pixel is on, up to 43% of the light came through.
- I rendered **a glowing box** at picture sizes from 1 × 1 to 130 × 63 pixels, and at 2 × 256 pixels. The worst pixel is 5.8% off.

### Highlights: the share, and the rest from all round
Pictures in `C:\dev\artifacts`, named `bounced-light-<what>_forgedcc_gi-planner_2026-12-25.png`.

| Way | Metal in a room with a lamp | Glossy floor before a window |
|---|---|---|
| The share alone | `metal-highlight-share-only`: nearly black | `glossy-floor-highlight-share-only`: right, no window mirrored |
| No share | `metal-highlight-no-share`: shines with a sky that can't be seen | `glossy-floor-highlight-no-share`: the floor glows far too brightly |
| **The share, and the rest evenly from all round** | `metal-lamp-room-with`: takes the room's color | `glossy-floor-with`: as with the share alone |

- None of these methods **shows the window's mirror image** on the floor. That needs rays along the reflection, which the plan leaves out.

### What the pictures show
- **The house** (`house-with`): no leaks and no halos along edges. A room without lamp or sun is nearly black behind its door.
- **Blotches** like bricks or streaks on the walls and floor of dim rooms lit through a window (`room-with`, `glossy-floor-with`,
  `blinds-with`). They are the library's cells, each with its own noise.
- **Darker strips** in places where a wall meets the floor (`room-with`, `blinds-with`).
- **Slats** have broken light and dark lines along their edges (`blinds-with`).
