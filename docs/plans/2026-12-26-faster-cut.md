# A faster cut view for many outlines and copies

Status: **draft 2** (2026-12-26), after a [pressure test](2026-12-26-faster-cut/pressure-test.md) of draft 1. Both parts are built (2026-12-27, [outcome](2026-12-26-faster-cut/outcome.md)).

This is stage 1 of UberTopo's plan `docs/plans/2026-12-26-bodies-as-copies.md`, which the owner approved on 2026-12-26 (UberTopo's PD-040). It helps every scene with many separate
outlines or many copies in the cutting plane. It needs no change in UberTopo or coredcc.

Marks: [run] measured or tried, [read] seen in the code, [inferred] follows from those, **not checked**.

## What draft 2 changed
- **The slow triangulation has a cause that can be fixed:** the order in which points are inserted. Triangulating separate outlines on their own, draft 1's main change, gains nothing for a terrain with poles in it,
  and isn't built.
- **What still grew with the square of the number** is an array that each cut face fills. A small table replaces it.
- Two loops, not one, depend on the choice of axis.
- In this plan, "the first copy" means the one that the document's list names first. The order that the cut uses today can change when a copy far away is added.
- Triangles count toward **the limit** too, and copies that nearly all stand in one spot have a bound of their own.
- The work is in two parts, each with a pull request of its own. The first changes no result.

## Part A: faster, with the same results
1. **The order of points** (`mortonOrder` in `arrange.cc`): random rounds, each about twice as large as the one before, starting with about 1,000 points, and in Morton order inside a round.
   The random numbers come from a fixed hash of a point's number, so that results repeat. A terrain with 2,000 poles: 4,022 → 99 ms [run].
2. **A small hash table for each face** in `FaceBuilder::corner` (`section.cc`), in place of an array as long as all points of the group.
3. **The axis for sorting** in `splitCrossings` and in `facesThatMeet`: the one along which the boxes are narrower relative to their extent.
4. **`CutResult::pairs` goes.** Only the cut's own tests read it, and it can have millions of entries.
5. **The warning "The cut leaves nothing to draw"** also when an object has copies and a mesh of its own without triangles. Such a mesh counts as hidden.

**Goals** (first cut):

| | Today | Goal |
|---|---|---|
| 2,000 bodies of 1,020 triangles in one mesh, in a row along either axis | 9.8 and 55.6 s | 7 s |
| 16,000 overlapping copies: a row, a grid, a diagonal, one long copy across all | 33.8 s for a row | 3 s |
| Power line of 1,050 poles, z = 3 | about 1,000 ms | 800 ms |
| Terrain with 2,000 poles, the triangulation alone | 4.0 s | 0.2 s |
| Today's timing programs, and one sphere | | not more than 5% slower |

The first row's times are of `WorldCut` alone. In a whole picture, with other bodies, it was 20.9 s.

## Part B: areas, and what happens with too many copies
1. **Each cell of the plane counts once for an object, and once for a pair of objects.**
   - Today three crates that overlap give 12.27 m² as copies in place of 8, and an overlap with another object 4.55 m² in place of 3.4 [run].
   - A shared cell belongs to the first copy, which also draws it. An object's own mesh comes before its copies. Otherwise the place in the document's list decides, also between two cuts.
   - This also changes the area of each copy, and which copy `instanceAt` answers in an overlap. Ids and colors stay.
   - Copies marked as attached, such as wires, still report no overlap. The object's area counts the part they share once.
   - The texts and tests that promise sums today are listed in the [pressure test](2026-12-26-faster-cut/pressure-test.md#4-each-cell-once).
2. **The limit:** 16,384 copies or 8 million triangles of cut pieces in a scene, whichever comes first. Pieces that are cut alike and shared count once.
   - Above it, the first copies in the document's order are cut, and the rest is left out. The warning gives their number.
   - The object then has no area, as today, since a number that is too small would look right.
3. **A bound for copies in nearly one spot.** 500 boxes, each moved by 1.2 mm, take 194 s today, and 2,000 end the process [run]. Crossings and entries in cells get a bound, and above it the
   answer is `overlapsUnknown`, with the warning that exists. The areas are then sums.

**Goals:** 2,000 boxes in nearly one spot end within 5 s with that warning. 16,384 spheres of about 1,000 triangles, each turned, stay under 5 GB. Scenes without overlaps are as fast as after part A.

## What must stay the same
- Part A: all pictures, ids, areas and overlaps. Only the order of triangles in a cut face may change.
- Part B: everything in scenes without overlapping copies and under the limit.
- No result depends on addresses or on the order of a hash table.

## Tests
- **Part A:**
  - Random outlines (clusters, nested, touching at points and along edges, crossed, far apart) with the new order against a plain order: the same owners and the same filled parts.
  - A guard against slow orders that doesn't use a clock: the number of triangles replaced for each point, for a large outline around many small ones.
  - The same guard for the sweeps: the number of compared boxes for rows along both axes and a diagonal.
  - The warning, with an empty mesh of its own.
- **Part B:**
  - Three overlapping crates as copies, a block through them, three copies from two objects, mirrored copies, attached copies, an object with a mesh and a list: exact areas.
  - The same overlap with and without a copy 10 km away: the same first copy.
  - Test one copy above the limit, first in one object and then in the second of two. The limit by triangles, with a small limit set by the test.
  - Copies in nearly one spot end with `overlapsUnknown`.
- Areas are compared with exact values where copies overlap, otherwise with an object for each body. Never with one large mesh (see below).
- `forgedcc_cut_copies_times` gets a case with turned copies.
- Permanent tests: under 1 minute in total.

## Known, and left
- Copies in nearly one spot can take up to about 15 s before part B's bound stops them ([outcome](2026-12-26-faster-cut/outcome.md)).
- A large face is compared with each copy whose box meets it. A ring of 80,000 triangles around 16,000 copies takes 7.1 s though nothing overlaps [run].
- **Large meshes lose or gain area.** A point nearer to the plane than the mesh's tolerance counts as cut off, and the tolerance grows with the mesh's size: up to 1 cm for 10 km, and 4 cm for 40 km.
  The [pressure test](2026-12-26-faster-cut/pressure-test.md#6-loss-of-area-in-large-meshes) has the smallest example. It is a bug of its own.
- Drawing the pieces of cut copies together isn't planned. It pays only with the software renderer and for small pieces.
