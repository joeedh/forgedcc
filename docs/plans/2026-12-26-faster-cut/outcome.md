# A faster cut view: outcome

## Part A (2026-12-27)
Built as planned, in one commit for each item, and three that correct them.

**What was built**
- `insertionOrder()` in `arrange.cc`: points go into the triangulation in random rounds, in Morton order inside a round.
- `FaceBuilder` numbers a face's corners in a small hash table.
- `sweep.h`: both sweeps go along the axis where the boxes are narrower relative to their extent. Points where outlines cross are still made in the order along x,
  so that the axis changes no result.
- `CutResult::pairs` is gone. Overlaps are added up by object while going through the cells.
- An object's own mesh without triangles counts as hidden, so the warning "The cut leaves nothing to draw" comes also beside copies.

**Different from the plan**
- I made the first round about 16 points instead of 1,000. A sphere's outline of 674 points then takes 2 ms in place of 10, and nothing measured got slower.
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
- **An old bug:** that face, of area 17.8 in scene 314 of the 400, stays open, as `arrange()` gives up on it. Part B fixes it.

**Tests**
- New: `forgedcc_cut_arrange_tests` (`outlines`, `order`, `frame`, `corners`, `sweeps`, `crossings`), and the case `empty` in `test_cut_copies.cc`. `left_out` in
  `test_scene_instances.cc` checks the warning.
- On the final code `render_cut`, all 46 of `cut_view`, `cut_instances` and the cuts of `scene_generated` pass. The rest of `scene_generated` and
  `scene_instances_left_out` passed before the last two commits.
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

## Part B (2026-12-27)
Built as planned, on the branch `procedural-cut-areas`, one commit for each item. Before them, scene 314 is fixed.

**Scene 314**
- **Cause:** the rounds of splitting ran out. A crossing's point is rounded, so the halves bend a little and can cross their neighbours again. The scene needs 5
  rounds, and 4 were allowed. The smallest example has 4 segments and needs 6. It is in the test `rounds`.
- **Fix:** 16 rounds. After the fourth, a segment is also split at points that are nearer than 1e-12 of the scene's reach. Without that, 90 boxes on a turned grid got
  2.4 million points. What 4 rounds arranged stays exactly as it was.
- 60,000 random sets of segments all end, after 8 rounds at most.

**The goals**

| | Goal | Now |
|---|---|---|
| 2,000 boxes in nearly one spot, moved by 1.2 mm each / turned about one point | 5 s, with the warning | 0.1–0.2 / 0.3 s |
| 16,384 turned spheres of 1,024 triangles, whole picture | under 5 GB | 2.6 GB (graphics card), 3.1 GB (WARP) |
| Scenes without overlaps, median of 5 runs in turn with part A | at most 5% slower | first cut 2% faster to 1% slower; plane moved, or the same cut again, up to 5% slower |

- The spheres reach the limit of 8 million triangles: 9,937 are cut, and the rest is left out with the warning.
- 16,384 real copies that overlap in a row, a grid or a diagonal take 0.9 to 1.8 s, and 1.1 s in exactly one place.
- The machine was fully loaded with other work, so differences of a few percent aren't certain.

The following bounds apply to one spot, and `copies.md` has all of them.
- About half a million crossings, chosen by measuring. A grid of 16,384 has 65,000, and 16,384 turned boxes lying 4 deep have 325,000 and take 4 to 7 s. Lying 10 deep they are over it.
- Boxes 1.2 mm apart are compared up to about 460, in 6 s. Between 480 and 720 the cut gives up only after 5 to 15 s, since the entries in cells are counted late.
- They hold for objects too, not only for copies. 300 objects, moved by 1.2 mm each, still have their overlaps, 400 don't. Both take 18 s.

**Different from the plan**
- Triangles of objects' own meshes don't count towards the limit, and the piece that reaches it is still cut.
- An object with copies left out has no line in `cutAreas()` at all, in place of a 0. Its overlaps are listed, and can be too small.
- The warning about overlaps that aren't known now says that areas count shared parts more than once, and to hide some of what lies in one spot.
- `test_cut_spaces.cc` promised sums too. The pressure test's list didn't have it.

**Are the results the same?**
- The 20 pictures are the same byte for byte.
- 400 random scenes, two cuts each, against part A with scene 314 fixed: 218 are the same to the last bit. In the other 182 only areas, overlaps with copies and the
  split of shared faces changed, where copies of one object share a part. No area or overlap got larger, and no flag, kept mesh or pair changed.

**Faults put in on purpose**, each seen by a test:

| Fault | Seen by |
|---|---|
| "First" by the order of the cut | `first` |
| A cell counted twice for a pair, three copies from two objects | `once` |
| The limit off by one | `limit` |
| No bound for walls, for entries in cells, or for pairs | `dense` |
| No bound at all | `dense`: stopped by hand above 8 GB |
| An area for an object with copies left out: in the cut / in the picture's list | `limit`, `triangles` / `left_out` |

**Tests:** new are `rounds`, `once`, `first`, `triangles` and `dense`, about 8 s together. `render_cut`, `cut_view`, `cut_instances`, `scene_instances`,
`scene_generated`, `forgedcc_headless` and `forgedcc_mcp` pass.

I did not check the other tests, MSVC (CI runs both) or the memory of the graphics card itself. No test covers the bound of 1 billion pairs in cells, because reaching the bound takes 24 s.
