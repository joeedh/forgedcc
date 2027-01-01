# A faster cut view: pressure test

Tested on 2026-12-26 against draft 1 of [the plan](../2026-12-26-faster-cut.md), with throwaway code that is not in the repository.

Marks: [run] measured or tried, [read] seen in the code, [inferred] follows from those, not checked. Times are the best of three runs taken in turn, unless
a line says otherwise. "Body" means one closed outline of an object, "copy" one entry of an object's list of copies.

## Verdict
- The goals can be reached, but not with the changes as written. Two causes are missing from the plan, and both have small fixes:
  - points go into the triangulation in a bad order (`mortonOrder` in `arrange.cc`);
  - each cut face fills an array as long as the whole group's points (`FaceBuilder::corner` in `section.cc`).
- Build these two and the choice of axis first. Groups (change 1) are then an extra, not the main fix.
- Changes 3 and 4 need decisions before they are built: which copy is "first", and what bounds the work and the memory.
- Everything is in forgedcc. No pull request in UberTopo or litestl is needed.

## Findings
| # | Severity | Finding | Proposed change |
|---|---|---|---|
| 1 | High | The slow triangulation comes from the order of the points. Groups don't help a terrain with poles: 4,022 ms before, 4,018 ms with groups, 99 ms with a better order [run]. | Insert the points in random rounds, each about twice as large as the one before, in Morton order inside a round. Start with a round of about 1,000 points. |
| 2 | High | The "2.0 s that still grow with the square" are `FaceBuilder::corner`: faces × points of the group [run]. | A small hash table for each face. |
| 3 | High | "The first copy" isn't stable. A third copy 10 km away changed which of two overlapping copies came first [run]. Lists are sorted along a curve through the box of the whole list. | Define "first" by the copy's place in the document's list, for changes 3 and 4 alike. |
| 4 | High | Many copies in nearly one spot grow with the cube, today already: 250 boxes, each moved by 1.2 mm, take 7.4 s, 500 take 194 s. 2,000 ended the process: an allocation of 17.8 GB failed [run]. A higher limit lets more scenes reach this. | Bound the number of crossings and of entries in cells. Above it, answer `overlapsUnknown`. |
| 5 | High | 16,384 copies bound neither time nor memory. Spheres of 992 triangles, each cut differently, use 3.4 GB with the graphics card and 4.3 GB with WARP [run]. With 10,000 triangles each it would be about 27 GB [inferred]. | Limit the triangles too (see "The limit"). |
| 6 | Medium | `facesThatMeet` also sorts along a fixed axis. The plan names only `splitCrossings`. For 16,000 copies in a row: 1,211 ms, and 35 ms with the axis chosen [run]. | Choose the axis in both, by the sum of the boxes' widths relative to the extent, not by the longer side alone. |
| 7 | Medium | Change 3 breaks written promises and tests (see "Each cell once"). "An object for each body" is then no reference where copies overlap, though the plan's test rule says so. | List them in the plan. Use exact areas there. |
| 8 | Medium | Change 5 names the wrong case. A scene with only copies does get the warning. It is missing when an object has copies **and** a mesh of its own without triangles: `sideOf` calls an empty box "kept", so the object counts as partly drawn [run]. | Treat a mesh without triangles as `Hidden` in `WorldCut::cut`. That one condition brought the warning back [run]. |
| 9 | Medium | The goal for 2,000 bodies depends on the direction of the row: 9.8 s along x, 55.6 s along y, of which 37.9 s are `splitCrossings` [run]. The axis (change 2) matters for change 1's scene as well. | Measure both directions. |
| 10 | Low | A large face is compared triangle by triangle with each copy whose box meets it. A ring of 80,000 triangles around 1,000, 4,000 and 16,000 copies: 0.9, 2.0 and 7.1 s, though nothing overlaps [run]. | Leave it, or sort the large face's triangles once. Write it down as known. |
| 11 | Low | `CutResult::pairs` holds each pair of copies: 8 million for 4,000 copies in one place, 32 million for 8,000 [run]. Only the cut's own tests read it [read]. | Drop it. Add up by pair of objects while going through the cells. |

## 1. Why one triangulation is slow
- **Cause:** along a Morton curve, nearly each new point lies outside or at the edge of what is there, so many triangles are replaced each time. In the terrain:
  189 triangles for each point on average, 1,985 at most. With the better order: 3.9 [run].
- It is not the constraints (5 to 90 ms), the search for the triangle, or the exact arithmetic [run].
- The random rounds must come from a fixed hash of the point's number, so that results repeat.

| `arrange` alone, ms [run] | Today | Order | Groups | Both |
|---|---|---|---|---|
| Terrain with 2,000 poles, 28,000 points | 4,022 | 99 | 4,018 | 107 |
| 2,000 poles in one large outline, 64,400 points | 440 | 309 | 444 | 315 |
| 8,000 rooms in a grid, 32,000 points | 286 | 159 | 305 | 165 |
| One outline of 100,000 points | 2,395 | 403 | 2,398 | 431 |
| 2,000 bodies in a row along x, 1,024,000 points | 7,239 | 4,290 | 2,719 | 2,698 |
| 4,000 separate bodies, scattered, 128,000 points | 1,118 | 620 | 345 | 382 |

| First cut of one mesh with 2,000 bodies, s (`WorldCut` only) [run] | Today | Axis | Axis, order | Axis, groups | All three |
|---|---|---|---|---|---|
| Row along x | 9.8 | 9.4 | 6.4 | 4.9 | 4.8 |
| Row along y | 55.6 | 17.7 | 6.8 | 4.8 | 4.9 |

- **Recommendation: fix the cause.** Add groups only if 5 s in place of 6.5 s for separate bodies is worth the code.

## 2. What still grows with the square
Whole cut of 16,000 copies, in seconds [run]. "Axis" is the plan's change 2 in both sweeps, "fixed" also has the table for each face:

| Layout | Today | Axis | Fixed |
|---|---|---|---|
| Row across the sorting axis | 33.8 | 4.4 | 0.70 |
| Square grid | 5.6 | 6.1 | 2.2 |
| Diagonal | not measured | 17.1 | 1.2 |
| One long copy across all others | not measured | 13.1 | 0.94 |

- So the 3 s goal fails for a diagonal without finding 2, and holds for all four with it. A grid turned by 45° takes 3.1 s.
- All copies in exactly the same place: 1,000 take 0.22 s, 4,000 take 3.9 s, 8,000 take 17 s. That is not fixed by any change here.

## 3. Groups by boxes
- They don't change results. 40,000 random scenes (touching at points and edges, nested, crossed, open, flat, up to 100 km apart) gave the same owners, the same
  triangles and the same filled sides with groups, with the new order and with both [run].
- The existing tests of the cut (plain, copies, overlaps, random, spaces) pass with each change switched on, alone and together [run].
- Why it holds: crossings are split first, so outlines that touch share a point, and a nested outline's box lies in the outer one's [read].
- What differs: the order of the triangles in a face's mesh, and `cells` is 0 in place of 1 when all outlines are flat lines [run].

## 4. Each cell once
- **Changes:** `cutAreas`, `overlaps`, the area of each copy, and which copy `instanceAt` answers in an overlap. **Stays:** ids and colors, which are the object's [read].
- An object with a mesh and a list: its mesh comes first, then the copies [read]. Say so in the guide.
- Attached copies (`attached`, such as wires) report no overlap, but their area would shrink. The guide needs a sentence, or it looks like a mistake [read].
- **Texts that promise the sums** [read]: `cut.h` (`CutPiece::area`, `CutObject`, `CutResult::overlaps`), `docs/rendering/views.md` (cut areas, overlaps, the 4,096),
  `docs/renderer/copies.md`, `docs/headless.md`.
- **Tests that must change** [read]: `compare`, `touching`, `attached` and `limit` in `test_cut_copies.cc`; `compareCut` and `testLeftOut` in `test_scene_instances.cc`.

## 5. The limit
Moving the plane by one step, today's code, median. "Alike": all copies are cut at the same height, so they share one piece. "Different": each is turned [run].

| | Graphics card, alike | Graphics card, different | WARP, alike | WARP, different |
|---|---|---|---|---|
| 4,096 boxes | 45 ms | 1.4 s | 0.53 s | 2.1 s |
| 16,384 boxes | 0.16 s | 13 to 25 s | 1.9 s | 17 s |
| 4,096 spheres | 0.11 s | 2.2 s | 1.4 s | 3.5 s |
| 16,384 spheres | 0.43 s | 8.6 s | 4.4 s | 13 s |
| Memory, 16,384 spheres | 0.8 GB | 3.4 GB | 2.1 GB | 4.3 GB |

- `forgedcc_cut_copies_times` measures only the cheap case. It needs one with turned copies.
- With findings 1, 2 and 6 fixed, 16,384 different boxes take 3.2 s with the graphics card (one run).
- A cut sphere of 992 triangles costs about 165 KB. **Proposal:** 16,384 copies or 8 million triangles, whichever comes first. Pieces cut alike count once.
- Over the limit, should the cut **leave out some copies, or all of them?** For a picture, leaving out only some is better, because most of the picture is then right and the warning gives the number of copies left out. For numbers it is worse, since an area that is too
  small looks plausible. So cut the first ones, and give no area for that object, as today [judgement].

## 6. Loss of area in large meshes
The cause is right, but incomplete: area is also gained [run]. For the bug report:
- `snapTolerance` is the larger of a millionth of the mesh's size and 4 steps of a float. Points up to that far **below** the plane count as cut off.
- Smallest example: one mesh with a small box at x = 40,000 and a post of 0.3 × 0.3 m whose foot is 2 cm below the plane. The area is 0 in place of 0.09.
- The reverse: a post whose head is 2 cm below the plane gives 0.09 in place of 0.
- Tall bodies cancel out on average. Bodies smaller than about twice the tolerance lose: 400 balls of 6 cm radius give 1.685 in place of 1.796.
- The tolerance is up to 1 cm for a mesh of 10 km and 4 cm for one of 40 km. Up to 10 km the balls lose nothing.
- The power line at z = 3: 56.00 today, 60.51 with the tolerance capped at 4 mm, 61.73 at 0.1 mm, 61.79 as copies.

## 7. Goals and tests
| Goal | Result [run] |
|---|---|
| 2,000 bodies in 7 s | 6.4 and 6.8 s with order and axis, 4.9 s with groups. Without the first picture's drawing. |
| 16,000 overlapping copies in 3 s | 0.7 to 2.2 s, but only with finding 2 |
| Power line in 800 ms | 991 to 1,045 ms today, 688 to 732 with order, axis and table, 621 to 651 with groups too |
| Nothing more than 5% slower | A plate and two plates are 30% faster. A sphere's first cut was 36 to 38 ms before and 39 to 40 after: measure it again. |

Faults that would pass the plan's tests:
- a sweep that is fast in one direction only, or in `splitCrossings` only;
- a slow order of points, since no test has a large outline around many small ones;
- "first" that depends on a far copy: needs the same overlap with and without one;
- an overlap of three copies from two objects, counted twice for the pair;
- time or memory without bound for copies in nearly one spot;
- too much memory at the limit, since the timing program cuts all copies alike;
- mirrored copies, attached copies, and an object with both a mesh and a list, if areas are checked only on crates.

## What wasn't checked
- Changes 3 and 4 were read and reasoned about, not built.
- The random scenes used a stand-in for the test of what lies outside. The real one was covered only by the existing tests.
- Meshes of 10,000 triangles at the limit, other graphics cards, and a machine that is otherwise idle.
- That UberTopo's objects reach finding 8 through an empty mesh of their own [inferred].
