# The cut view leaves rooms open

Status: **draft 3, built** (2026-12-20, branch `open-rooms`). The owner said to go on with it on 2026-12-20, once UberTopo had
its part (`6f8becc`). The prototype changed draft 2's method ("What the prototype changed"); a second pressure test is under
way.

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
| 1 | A command that marks a space, with undo | UberTopo | done in `6f8becc`: `ubertopo.complex.setOccupancy` |
| 2 | A way to say which space is meant | UberTopo | done: a face and a side |
| 3 | The pin at `6f8becc` | forgedcc | this plan |
| 4 | The marks in the render mesh | forgedcc | this plan |
| 5 | The cut reads them | forgedcc | this plan |

**Without 1 and 2 no user sees a difference.** Nothing else that makes geometry in a document states a mark:
- UberTopo's `dcc/` doesn't mention occupancy, and its commands make an object, set a property or drag.
- forgedcc's `addBox` and `addSolid` state nothing. They are test helpers.
- UberTopo's Booleans state marks, but a document can't hold a CSG tree or its result.

**Marks that come by themselves** need modeling commands that state what they make, and CSG trees in documents. Both are in
the strategy already (§7, and §14's Track B, steps 2 and 4). The extractor reads complexes of `double` only, so a Boolean's
`Lattice` result also needs a conversion or a second source. None of that is in this plan.

## For ubertopo-1
**Done** in UberTopo `6f8becc` (2026-12-20), with the marks readable as a face's `occupancyFront` and `occupancyBack`.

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
1. **Extractor:** `RenderMesh` gets `sides`, two numbers a vertex: the space behind its face and the one in front. `spaces`
   says by number what is known of each: Solid, Empty or Unknown. Only the cut reads them.
   - A space is a UberTopo region. Both arrays are empty when the complex has no marks, and while `regions_dirty` is set: the
     outside reads Empty even then.
   - `RenderMesh::validate` checks their sizes and numbers.
2. **Each wall of the section knows the spaces on its two sides.** Empty ones are dropped, as they never fill anything, and a
   wall with the same space on both sides says nothing.
   - A triangle split at T-junctions gives its spaces to every piece.
   - A repeated triangle that is dropped leaves its spaces with the one kept, turned round if it is wound the other way.
3. **Each space is counted by itself** from cell to cell, as `balanced` is: up on going from its outside to its inside.
   - A space's boundary is closed, so the count doesn't depend on the way into a cell.
4. **A cell is filled** when a solid space counts above 0 there, or when an unknown one does and today's rule fills it.
5. **If a space isn't closed** along the section, a wall was lost. The object is then judged by its faces alone, as now.
6. **The warning about a mesh that isn't closed:**
   - An open ring still warns.
   - "Open triangles are cut and nothing is filled" doesn't, when the faces alone would have filled a cell and the marks left
     it empty.

A mesh without `spaces` takes today's path. The rays to the outside are needed only where an unknown space decides.

### What the prototype changed
- **Draft 2 added all spaces up in one sum, which is wrong for solids that cross in one mesh.** UberTopo asks one corner
  whether one solid is inside the other. A bar with one end in a block can count as inside it, and then the sum is 0 where the
  bar sticks out. Counted each by itself, the block gives 0 or less there and the bar 1, so it is filled.
- **The cut looks up its kept meshes in tables now.** It searched lists, and the larger records made that slower: the same cut
  again of 3,000 meshes went from 12 to 20 ms. With the tables it takes 5.

## Claims tested
| Claim | Result |
|---|---|
| The counts give the right cells | 1,279 random Booleans at 460,440 points: none wrong (2 without the marks). 200 models of 2 to 6 crossing solids, some unmarked, at 96,000 points: none wrong |
| Meshes without marks take the same time | Yes, within the noise of 4 runs in turns; 3,000 meshes are faster (above) |
| Meshes without marks give what they gave | All earlier cut tests pass unchanged |
| `.f.region` is right whenever the regions aren't dirty | No counterexample in these tests |
| Rounding rarely makes a marked model's walls fail to close | Not counted. No point was wrong, but the faces alone are nearly always right in those models too, so a failure could have passed unseen |
| The same cell gets the same answer alone and in a group | Yes, for a marked block with an overlapping box, also turned and mirrored |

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
- **Finding the room's face takes care.** A room that the faces alone fill has faces that look out of the room. They aren't
  drawn from inside it: a camera there looks through them, and `faceAt` can name another room's face. From inside the wall in
  front of the room they are seen, and the room is behind them (`side='BACK'`).
  - Reading `occupancyFront` and `occupancyBack` after marking doesn't show a mix-up, but the cut does.
  - Marking by a point in the room would avoid this. It isn't asked for yet.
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
