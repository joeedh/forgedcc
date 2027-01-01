# The cut view leaves rooms open

Status: **draft 3, built** (2026-12-20, branch `open-rooms`). The owner said to go on with it on 2026-12-20, once UberTopo had
its part (`6f8becc`). The prototype changed draft 2's method ("What the prototype changed"), and a
second pressure test found faults that are corrected ("Second pressure test").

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

**Users will see no difference until steps 1 and 2 are done.** Apart from those two steps, no code that creates geometry in a document sets a mark:
- UberTopo's `dcc/` doesn't mention occupancy, and its commands make an object, set a property or drag.
- forgedcc's `addBox` and `addSolid` state nothing. They are test helpers.
- UberTopo's Booleans state marks, but a document can't hold a CSG tree or its result.

**Marks that come by themselves** need modeling commands that state what they make, and CSG trees in documents. Both are in
the strategy already (§7, and §14's Track B, steps 2 and 4). The extractor reads complexes of `double` only, so a Boolean's
`Lattice` result also needs a conversion or a second source. None of that is in this plan.

## For ubertopo-1
**Done** in UberTopo `6f8becc` (2026-12-20), with the marks readable as a face's `occupancyFront` and `occupancyBack`.

The owner agreed on 2026-12-20 to ask for this. The following is a request. The names in it are only examples, and you (ubertopo-1) decide the design.

**1. A command that says whether a space is solid or empty,** for a script or an agent on a document's complex.
- It takes a space (see 2) and one of solid, empty or unknown. Unknown takes a mark back.
- One undo step, also the first time, when the column is added. `EditSession::record` is private, so today a command outside
  `dcc/` can't own the column's barrier.
- The outside can't be marked. It is refused with a message that says so.
- If the regions are out of date, the command either rebuilds them in the same undo step or refuses and says what to do.

**2. A way to name a space.** Scripts see a complex's `faces`, and no regions.
- The first way names a space **by a face and a side**, such as "the space in front of this face" or "the space behind this face". This fits what a script has:
  `forgedcc::render`'s `faceAt(x, y)` gives the face under a pixel as `<data>.faces["<id>"] : ubertopo.Face`. The region is
  looked up when the command runs, so nothing has to stay valid across edits.
- For a face seen in a room, the room is in front of it. Front is the side its normal points to.

**3. Reading it back,** if it is cheap to add: the mark of the space on each side of a face, as read-only properties or from a
query. An agent could then check what it did, or ask before it marks.

This request does **not ask for** primitives, modeling commands or Booleans in documents to set marks. They belong to the modeling
vocabulary, and the cut will use their marks without a change.

**What forgedcc does with it:** it reads `topo::occupancy()` for the two regions of each face (`.f.region`) when it extracts a
mesh. It needs the complex's version to move when a mark changes, which it does today.

### Second request: mark a space by a point in it
The owner agreed on 2026-12-20 to ask for this too. It is a request again: the names are examples, and the design is yours.

**Why:** a face is hard to find for just the rooms that need a mark.
- The cut wrongly fills a room whose faces look out of it. Back faces aren't drawn, so from inside the room a camera sees
  through them, and `faceAt` gives a face of something behind. In our first test that marked the neighbouring room, and
  nothing said so.
- The way round it is a camera inside the wall in front of the room, and then the space *behind* the face it sees.
- A point in the room is easy to give: a script knows the room's size, or has a position from a render.

**What is asked:**
- The same marking as `setOccupancy`, with a complex and a point in place of a face and a side. One more command, or another
  input of the one there is.
- The point is in the complex's own coordinates or in the world's, through an object. The command's description should
  say which of the two coordinate systems it expects. A script mostly has world positions.
- Refused, with nothing changed: a point in the outside, and one on a face or too near to one to tell.
- Solids that cross: a point can lie in several spaces at once. Refusing it, with a message that says so, is enough.
- If it is cheap, the answer says which space was marked, for example by its volume or one of its faces, so that a script can
  check it.

**For your information, not a request:** `region_nesting_impl.h` asks one corner of a shell which solid holds it, among those
whose bounds do. A room that only crosses an L-shaped solid can so become a hole in the L ("Known limits"). The test `nested`
in `tests/render/cut/test_cut_spaces.cc` has such a model.

## The method
1. **Extractor:** `RenderMesh` gets `sides`, two numbers a vertex: the space behind its face and the one in front. `spaces`
   says by number what is known of each: Solid, Empty or Unknown. Only the cut reads them.
   - A space is a UberTopo region, and 0 is the outside. Both arrays are empty when the complex has no marks.
   - Moving a vertex leaves the regions out of date. They are then built on a copy. If that fails, the mesh says so
     (`spacesLost`), and the cut warns.
   - `RenderMesh::validate` checks their sizes and numbers.
2. The cut records, for **each wall of the section, the spaces on the wall's two sides.** A wall that has the same space on both sides gives the cut no information.
   - A triangle split at T-junctions gives its spaces to every piece.
   - A repeated triangle that is dropped leaves its spaces with the one kept, turned round if it is wound the other way.
   - Triangles that were peeled off as open count too, for the spaces only. So a room without its ceiling is still right
     where the cut doesn't pass the gap.
3. **Each space is counted by itself** from cell to cell, as `balanced` is: up on going from its outside to its inside.
   - A space's boundary is closed, so the count doesn't depend on the way into a cell.
4. **A cell is filled** when a solid space counts above 0 there, or when an unknown one does and today's rule fills it.
5. **If a space isn't closed** along the section, the cut passes a missing wall. That space is left out, and cells that no
   other space holds are judged by the faces, with a warning.
6. The cut still gives **the warning about a mesh that isn't closed** when open triangles don't lie between two spaces (a box
   without its lid is an example). The cut also gives the warning when a space isn't closed and nothing is filled. It gives no warning when a cell is empty only because of the marks.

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
| `.f.region` is right whenever the regions aren't dirty | Not for solids that cross ("Known limits") |
| Rounding rarely makes a marked model's walls fail to close | Never in 30,000 planes, up to 4 million units from the origin (second pressure test) |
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
- **A room that crosses a solid can be taken to be inside it.** UberTopo asks one corner of the room, among the solids whose
  bounds hold it. If the solid is an L round that corner, the room is filled although it is marked, without a warning. A beam
  through a room gives the same counts and must be filled, so the cut can't tell. Solids joined by a Boolean don't cross.
- **Solid wins.** An empty box that crosses a solid's wall, instead of being cut out of it, doesn't open the wall.
- **Marking by a face takes care,** with `setOccupancy`. A room that the faces alone fill has faces that look out of the
  room. A camera inside the room looks through them, and `faceAt` can name another room's face. Marking by a point in the
  room (`setOccupancyAt`, "Marking by a point") avoids this.
- A face that can't be triangulated is left out. Its room then isn't closed and can be filled, as today.
- The ground under an open terrain sheet is part of the outside, so it isn't filled.

## Marking by a point (2026-12-20)
UberTopo built the second request as `ubertopo.complex.setOccupancyAt` (UberTopo `6598c83`, its plan
`docs/plans/2026-12-20-occupancy-at-point.md`). The owner approved using it here on 2026-12-20.

ubertopo-1 gave this description of `ubertopo.complex.setOccupancyAt`:
- Inputs: `object` (a scene object whose data is a complex), `point` (world coordinates, through the object's world matrix
  at the scene's time), `value` (`UNKNOWN`, `SOLID`, `EMPTY`).
- Outputs: `face` and `side`, the same form `setOccupancy` takes, so a script can check which space it marked.
- One undo step. Each refusal changes nothing. It refuses a point that is outside, on a face, too near one (about
  2^-40 of the coordinates' size), claimed by more than one space, or beside a face without triangles.
- In a wrongly nested model (the test `nested`), a point in both the L and the room marks the room, without a refusal.

**What forgedcc changes:**
1. forgedcc changes the UberTopo pin from `0993fae` to `6598c83`. The coredcc pin stays at `d4f718a`, the commit that UberTopo's `UBERTOPO_COREDCC_TAG` names.
2. **No renderer code.** The cut reads the marks, whichever command made them.
3. **Tests,** in `tests/render/cut_view/test_cut_rooms.cc`, on the same house (a block of 6 × 4 × 4, rooms 1 to 3 and
   4 to 5 in x, 1 to 3 in y and z, every face looking out of its own box), each in a fresh document, since marking a room
   that already has the mark changes nothing and adds no undo step. The cut is at y = 2, so the section is x by z:
   - The first room marked `EMPTY` by its middle, (2, 2, 2): the area goes from 24 to 20 and the room is open. The outputs
     are the `BACK` of the room's −x face, and `occupancyBack` reads `EMPTY`.
   - The second room by (4.5, 2, 2): the area goes to 18 (the room is 1 by 2 in the section), and its own pixel is open.
   - Refused, each with its message and the area unchanged: outside, (−1, 2, 2); on a face, at an edge (1, 2, 2) and
     inside a triangle (1, 1.5, 2.5); not finite, through `inf`. (NaN is refused by coredcc before the command runs.)
   - Undone twice: back to 24; redone. Saved and loaded: still 18.
   - The house placed away from the origin (its object at (10, −3, 1)), in its own document: (12, −1, 3) marks the first
     room, with the cut at y = −1.
   - A corner moved, so UberTopo's regions are out of date: only the second room marked then, about 22 within 0.1.
4. **The guide** (`docs/rendering.md`, "Cutting"): marking by a point first, by a face second. The care needed to find a
   face from inside the wall moves to the second.
5. **Known limits:** "Finding the room's face takes care" becomes a note on `setOccupancy` only.

**Claims this depends on:**
- forgedcc's solids are made by `ubertopo.complex.newObject`, so their frame origin is in the object's matrix
  (`host/box.cc`).
- The extractor sees a mark made by `setOccupancyAt` exactly as one made by `setOccupancy`, including after undo, with no
  stale cache.
- The middle of a room is in exactly one space, also in the house whose faces all look out of their own boxes.

**Pressure test** (a fresh agent, reading only, 2026-12-20):
- Survived: the frame origin is in the matrix (`box.cc` makes objects through `newObject`); (2, 2, 2) is in the first room
  only, its answer the `BACK` of the −x face; the refusals of (−1, 2, 2) and (1, 2, 2); the extractor sees the mark through
  `Complex::version()`, since both commands share `apply_occupancy`; a moved corner; save and load.
- Broke, and changed above: the second room leaves 18, not 16; the moved house isn't cut at y = 2; NaN never reaches the
  command; marking in the document of the face test would change nothing, so undo would undo something else.
- Added: a point inside a triangle, since (1, 2, 2) is on an edge; the second room's own pixel; refusals checked by message.

**Result** (branch `occupancy-at`): built as planned. `rooms_by_point` passes with clang and MSVC, and the full suite passed
with clang (871 of 871).

## Second pressure test
A fresh agent attacked the prototype with programs of its own, 2026-12-20. The counts held at 937,819 points of 3,909 models of
closed boxes, turned, mirrored and far off, and for 600 pairs of objects. No crash. It broke what is round them:

| Fault | Now |
|---|---|
| Moving one vertex switched all marks off, silently: 12 became 16 | the regions are built on a copy |
| A room with a missing face was filled, often without a warning | right where the cut doesn't pass the gap, else a warning |
| One missing face undid the marks of all rooms of the object | only that space is left out |
| A solid with a missing face went unreported when anything else was filled | a warning |
| A room crossed by an L was filled | a known limit. A sum over the spaces was tried, and it opened beams through rooms |
| An empty box across a wall doesn't open it | a known limit |
| The test of crossing solids never reached the wrong nesting | the test `nested`, with an L |

Each has a test in `test_cut_spaces.cc` or `test_cut_rooms.cc`.

After the fixes: the full suite passed (850 of 850) on the branch rebased onto master with C4b stage 1, the MSVC build has no
warnings, and the 62 reference pictures are unchanged on WARP and hardware.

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
