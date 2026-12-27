# A faster cut view for many outlines and copies

Status: draft 1 (2026-12-26), not yet pressure-tested.

This is stage 1 of UberTopo's plan `docs/plans/2026-12-26-bodies-as-copies.md` (approved by the owner on 2026-12-26, UberTopo's PD-040), with the measurements
behind it. It helps every scene with many separate outlines or many copies in the cutting plane. It needs no change in UberTopo or coredcc.

Marks: [run] measured with a throwaway prototype, [read] seen in the code, [inferred] follows from those, **not checked**.

## What is slow or wrong today
- **One triangulation covers all outlines of a face.** For one object of 2,000 separate bodies with 1,020 triangles each it takes 16.6 of 20.5 s [run].
- **The overlap step compares too much.** It always sorts boxes along the same axis of the plane, so a row of copies across that axis compares each with each other one.
  16,000 overlapping copies take 31.5 s [run].
- **Areas count a shared cell more than once.** Three crates that overlap gave 12.27 m² as copies in place of 8, and an overlap with another object 4.55 m² in place of 3.4 [run].
- **Above 4,096 copies in the plane** the copies of the object that would go over the limit disappear, all of them.
- **A scene that has only copies** gets no warning when the cut leaves nothing to draw.

## Changes
1. **Outlines that don't touch are triangulated each on its own** (`arrange.cc`). Borders that are connected, or whose boxes meet, are one group.
   - **Doubt to settle first:** outlines inside a large one, such as poles standing in the outline of a terrain, fall into one group. Then nothing is gained.
     Why does one large triangulation take so long? If it has a cause that can be fixed, that is better than groups, or needed as well.
2. **`splitCrossings` sorts along the longer side** of what it is given. That took 16,000 overlapping copies from 31.5 to 2.9 s [run].
   - Of those, 2.0 s are for building the faces, and still grow with the square of the number. Find out why, and fix it.
3. **Each cell counts once for an object, and once for a pair of objects.** In the result for each copy, a shared cell belongs to the first copy, which also draws it.
   If the cells can't be made (`overlapsUnknown`), the sum stays, with the warning that exists.
4. **The limit goes from 4,096 to 16,384 copies.** Above it, the first ones in the order of the scene are cut, and only the rest is left out. The warning says how many.
5. **The warning "The cut leaves nothing to draw"** also for scenes that have only copies.
6. **A bug report, not a fix:** the cut of a very large mesh loses area. A power line of 1,050 poles has 56.0 m² at z = 3 in place of 61.8. Likely cause: points nearer to the
   plane than the mesh's tolerance count as cut off, and the tolerance grows with the mesh's size, to 4 cm here [inferred].

## What must stay the same
- Pictures, ids, areas and overlaps of all scenes without overlapping copies.
- The results don't depend on the order of a hash table, or on addresses.

## Tests
- Random outlines in clusters, nested, touching at a point and along an edge, and far apart, against today's single triangulation: the same area for each owner and the same filled parts.
- Overlapping rows along both axes and diagonally.
- Three overlapping crates as copies, and a block through them: exact areas.
- One copy above the limit, and two objects of which the second goes over it.
- Areas are compared with exact values or with an object for each body, not with one large mesh (see 6).
- Permanent tests: under 1 minute in total.

## Goals
| | Today | Goal |
|---|---|---|
| First cut, 2,000 bodies of 1,020 triangles in one mesh | 20.9 s | 7 s |
| First cut, 16,000 overlapping copies | 31.5 s | 3 s |
| First cut, power line at z = 3 | 960 ms | 800 ms |
| Any scene of today's tests and timing programs | | not more than 5% slower |

## Not planned
- Drawing the pieces of cut copies together. It pays only with the software renderer and for small pieces (stage 1b in UberTopo's plan).
- A smaller tolerance for large meshes.
