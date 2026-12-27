# A faster cut view: outcome

## Part A (2026-12-27)
Built as planned, in one commit for each item, and three that correct them. Part B is not built, so the limit is still 4,096 copies.

**What was built**
- `insertionOrder()` in `arrange.cc`: points go into the triangulation in random rounds, in Morton order inside a round.
- `FaceBuilder` numbers a face's corners in a small hash table.
- `sweep.h`: both sweeps go along the axis where the boxes are narrower relative to their extent. Points where outlines cross are still made in the order along x,
  so that the axis changes no result.
- `CutResult::pairs` is gone. Overlaps are added up by object while going through the cells.
- An object's own mesh without triangles counts as hidden, so the warning "The cut leaves nothing to draw" comes also beside copies.

**Different from the plan**
- The first round has about 16 points, not 1,000. A sphere's outline of 674 points then takes 2 ms in place of 10, and nothing measured got slower.
- One more fix: the frame of overlapping faces started at the first corner of the first filled face, which depends on the order of its triangles. It now starts at
  the first segment. Without this the new order changed the last digits of overlaps.
- The guard against slow orders counts in the test, from the exported order, how many triangles each point replaces. UberTopo is unchanged.

**Times**, first cut, median of 3 runs with old and new in turn, on a machine that others used too:

| | Before | After | Goal |
|---|---|---|---|
| 2,000 bodies in a row along x / y | 9.3 / 53.3 s | 6.3 / 6.8 s | 7 s |
| 16,000 overlapping boxes (*), row along x / y | 32.2 / 4.3 s | 0.85 / 0.86 s | 3 s |
| – grid / diagonal / one long box | 5.9 / 14.3 / 61.3 s | 2.3 / 1.2 / 1.3 s | 3 s |
| Power line, 1,050 poles, z = 3, whole picture | 984 ms | 648 ms | 800 ms |
| – z = 9 | 1,562 ms | 1,240 ms | |
| Terrain with 2,000 poles, triangulation alone | 3.97 s | 0.10 s | 0.2 s |
| One sphere (**) | 38.8 ms | 31.5 ms | at most 5% slower |
| A plate / two plates (**) | 649 / 2,469 ms | 414 / 1,746 ms | the same |
| 100 / 3,000 boxes apart (**) | 4.4 / 127 ms | 4.4 / 128 ms | the same |

- (*) As objects that share a mesh, because of the limit. In a throwaway build with a higher limit, before the last two commits, 16,000 real copies took 0.9 to 1.9 s.
- (**) Median of 6 runs.

**Are the results the same?**
- 20 pictures of cuts (10 with the graphics card, 10 with WARP) are the same byte for byte.
- 400 random scenes, two cuts each, against the old code: the same pieces, flags and pairs of overlapping objects. The objects' own areas agree within 1e-12.
- What differs is rounding where faces overlap, from the frame's new start alone:
  - an overlap's area changed by at most 1e-8 of it;
  - in 9 scenes slivers under 0.01 mm wide come or go. The narrowest real piece there has 0.2 mm.
- **Found on the way:** the first version of the sweep did change a result. In one scene a face was filled that the old code leaves open. The case `crossings` guards
  against it now.
- **An old bug, not fixed:** that face, of area 17.8 in scene 314 of the 400, stays open with the flag `crossing`: `arrange()` gives up on it. Whether the rounds of
  splitting run out or the triangulation fails wasn't looked into.

**Tests**
- New: `forgedcc_cut_arrange_tests` (`outlines`, `order`, `frame`, `corners`, `sweeps`, `crossings`), and the case `empty` in `test_cut_copies.cc`. `left_out` in
  `test_scene_instances.cc` checks the warning.
- 127 tests passed before the last two commits: `render_cut`, `cut_view`, `cut_instances`, `scene_generated` and `scene_instances_left_out`. On the final code 66 of
  these ran and passed: `render_cut`, `cut_instances`, the cuts of `scene_generated`, and six of `cut_view` on WARP (`result`, `rays`, `gaps`, `rooms`, `uvs`, `linked`).
- Faults put in on purpose, each seen by a test:

| Fault | Seen by |
|---|---|
| The old order of points | `order`: 53 and 17 triangles for each point, limit 8 |
| The frame's old start | `frame` |
| A fixed axis, in either sweep | `sweeps` |
| Crossings in the order of the sweep | `crossings` |
| A corner table that mixes up two corners | `corners`, after a fix: at first its numbers differed only in the upper bits, and the fault passed |
| An empty mesh counted as drawn (no warning) | `empty`, `errors`, `left_out` |

**Not checked**
- The other tests of forgedcc, and MSVC. CI does both.
- Memory.
- The old code with 16,000 real copies, only with 4,000. The areas and overlaps were the same there.
