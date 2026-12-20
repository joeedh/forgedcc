# The cut view leaves rooms open

Status: **draft 2** (2026-12-20). Draft 1 was pressure-tested by reading, and draft 2 is what came of it. Nothing is built.
Draft 2's method is new, so it needs a prototype and a second test before it is built. It waits for UberTopo's part ("For
ubertopo-1").

- **Read at:** forgedcc `179f9b9`, UberTopo `7d1fa3c`, coredcc `994f78e`.
- **Extends** [the cut view](2026-12-19-cut-view.md). "Step 3" and "step 4" there are its steps.

## The goal
- Today a cut fills a room inside thick walls as if it were solid: the faces of a room and of a block inside a block are the
  same.
- With this, a space marked empty stays open and one marked solid is filled. A space with no mark is judged by its faces, as
  now.
- UberTopo has the marks since `7d1fa3c` (`topo/occupancy.h`): Solid, Empty or Unknown for each region.

## What is missing
| # | What | Where | State |
|---|---|---|---|
| 1 | A command that marks a space, with undo | UberTopo | requested below |
| 2 | A way to say which space is meant | UberTopo | requested below |
| 3 | The pin at `7d1fa3c` or later | forgedcc | this plan |
| 4 | The marks in the render mesh | forgedcc | this plan |
| 5 | The cut reads them | forgedcc | this plan |

**Without 1 and 2 no user sees a difference.** Nothing that makes geometry in a document states a mark:
- UberTopo's `dcc/` doesn't mention occupancy, and its commands make an object, set a property or drag.
- forgedcc's `addBox` and `addSolid` state nothing. They are test helpers.
- UberTopo's Booleans state marks, but a document can't hold a CSG tree or its result.

**Marks that come by themselves** need modeling commands that state what they make, and CSG trees in documents. Both are in
the strategy already (§7, and §14's Track B, steps 2 and 4). The extractor reads complexes of `double` only, so a Boolean's
`Lattice` result also needs a conversion or a second source. None of that is in this plan.

## For ubertopo-1
The owner agreed on 2026-12-20 to ask for this. It is a request: the names are only examples, and the design is yours.

**1. A command that says whether a space is solid or empty,** for a script or an agent on a document's complex.
- It takes a space (see 2) and one of solid, empty or unknown. Unknown takes a mark back.
- One undo step, also the first time, when the column is added. `EditSession::record` is private, so today a command outside
  `dcc/` can't own the column's barrier.
- The outside can't be marked. It is refused with a message that says so.
- If the regions are out of date, the command either rebuilds them in the same undo step or refuses and says what to do.

**2. A way to name a space.** Scripts see a complex's `faces`, and no regions.
- **By a face and a side:** "the space in front of this face", or behind it. This fits what a script has:
  `forgedcc::render`'s `faceAt(x, y)` gives the face under a pixel as `<data>.faces["<id>"] : ubertopo.Face`. The region is
  looked up when the command runs, so nothing has to stay valid across edits.
- For a face seen in a room, the room is in front of it. Front is the side its normal points to.

**3. Reading it back,** if it is cheap to add: the mark of the space on each side of a face, as read-only properties or from a
query. An agent could then check what it did, or ask before it marks.

**Not asked for here:** marks by primitives, modeling commands and Booleans in documents. They belong to the modeling
vocabulary, and the cut will use their marks without a change.

**What forgedcc does with it:** it reads `topo::occupancy()` for the two regions of each face (`.f.region`) when it extracts a
mesh. It needs the complex's version to move when a mark changes, which it does today.

## The method
1. **Extractor:** `RenderMesh` gets `sides`, empty or one byte a vertex, as `faces` is: what is behind the face (2 bits) and
   in front of it (2 bits). Only the cut reads it.
   - Empty when the complex has no marks, and while `regions_dirty` is set: the outside reads Empty even then.
   - Cleared with the mesh's other arrays, and its size checked in `RenderMesh::validate`.
2. **Two numbers for each triangle:**
   - `solid` is 1 if Solid is behind it, less 1 if Solid is in front;
   - `unknown` is the same for Unknown.
3. **The numbers follow the triangles:**
   - A triangle split at T-junctions gives its numbers to every piece.
   - A repeated triangle that is dropped adds its numbers to the one kept, negated if it is wound the other way.
4. **Walls add them, and cells sum them,** as they do `balanced` now. They are negated where a wall's ends are swapped.
5. **A cell is filled** when `solid` is above 0, or when `unknown` is above 0 and today's rule fills it.
   - A region's boundary is closed, so the sum doesn't depend on the way into a cell.
   - Solids that cross in one mesh give 2 where they share, and 1 in the bore of a pipe through a block.
6. **If an object's numbers don't balance** at every point of its section, a wall was lost. It is then judged by its faces
   alone, as now.
7. **The warning about a mesh that isn't closed:**
   - An open ring still warns.
   - "Open triangles are cut and nothing is filled" doesn't, when the faces alone would have filled a cell and the marks left
     it empty.

A mesh without `sides` takes today's path. The rays to the outside are needed only where `unknown` isn't 0.

## Claims to test
- The sums give the right cells. They are reasoned, not tried.
- Meshes without marks give byte for byte what they give now, in the same time.
- `.f.region` is right whenever the regions aren't dirty.
- Rounding rarely makes walls of a marked model fail to balance.
- The same cell gets the same answer alone and in a group of overlapping objects.

## Tests
- A house with thick walls, with its rooms Empty: the rooms stay open and the walls are filled, with exact areas. The same
  without marks, and with one of two rooms marked.
- A pipe through a block, both Solid, in one mesh: the bore is filled.
- Rooms behind one-face walls; a solid inside a solid; a pillar in a room.
- A solid whose lid was removed: the warning still comes. A thin-walled house with a loose fin: no warning.
- A repeated triangle wound the other way; a wall so thin that its two sides fall together.
- Boolean results with and without `occupancy_rules`, against what the tree says.
- A room cut together with another object that overlaps its walls.
- A mesh extracted twice, marks changed in between, and dirty regions.
- From a document, through the new command: marked, drawn, undone, saved and loaded.

## Known limits
- A face that can't be triangulated is left out. Its room then isn't closed and can be filled, as today.
- The ground under an open terrain sheet is part of the outside, so it isn't filled.

## Pressure test
A fresh agent read draft 1 against the code, 2026-12-20. It built nothing.

| Claim of draft 1 | Result |
|---|---|
| A cell lies in one region, so its walls agree | **Broke:** not for solids that cross in one mesh, nor where a wall was lost |
| `.f.region` is right whenever `occupancy()` isn't Unknown | **Broke:** the outside reads Empty also while the regions are dirty |
| A repeated triangle has the same sides as the one kept | **Broke:** one wound the other way has them swapped |
| The version moves when a mark changes | Survived |
| Meshes without marks don't change | Plausible, to be measured |
| Behind is left of a segment and in front is right, also mirrored | Survived |
| The pin needs no other coredcc or litestl | Survived |

**What changed:**
- Draft 1 carried a statement from a wall into the cell behind it. The answer then depended on which wall was crossed first,
  and the bore of a pipe came out empty. The sums replace it.
- The rules for repeated triangles, dirty regions, unbalanced sections and the warning are new.
