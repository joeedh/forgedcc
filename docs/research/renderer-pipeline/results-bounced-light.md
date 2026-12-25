# Bounced light: stage 0's times and errors

For the plan [Bounced light](../../plans/2026-12-24-bounced-light.md). Measured on 2026-12-25 with `forgedcc_gather_times`
(`tests/render/gather/`, run by hand), without a GPU.

- **Machine:** Core Ultra 9 386H with 16 cores, RelWithDebInfo. Other programs kept 5 to 11 cores busy the whole time.
- **Settings:** a point at every 4th pixel, 32 rays, cells at least 32 pixels wide, 8 aimed rays from each point and 1 at each
  bounce, paths ended by chance.
- **Worlds** are made in C++, not by a script. The house has six rooms, a sun and one lamp unless the table says otherwise.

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
- **One thread** takes 5.4 s for the 521,616 house at 512² (one run).
- **Draft 1's setting** (every 2nd pixel, 16 rays, 4 bounces) takes 1.2 to 1.9 s in the houses, and 3.4 s with six lamps.
- **Every lamp gets a shadow ray at every bounce,** which is why six lamps cost twice as much as one.
- **Cell size:** 16 pixels took 1,040 ms in the 521,616 house and 64 pixels took 630 ms (single runs).
- **Building the tree,** 8 threads: about 20 ms for 30,000 triangles, 0.31 to 0.44 s for 500,000, 1.0 to 2.2 s for 2 million.

## Errors
At the points of a 512 × 384 picture, about 490 of them, against long path tracing in the same program. An error is a share of
all light at the point.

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
- **The same bytes** with 1 and 8 threads.

## What it showed about the plan
- **The test for walls lets light out of thin gaps.** A glowing panel 1 cm below the ceiling lit the ceiling around it: points
  above the panel and beside it see each other through the gap, so they shared their light. Rooms came out 2 to 5% too bright.
  In these measurements the panels are set into the ceiling.
- **Not in the program:** environment pictures, lights with a size or a cone, averaged colors of networks, and reading at full
  size. Objects left out of shadows, mirrored objects and orthographic views are written but not tested.
