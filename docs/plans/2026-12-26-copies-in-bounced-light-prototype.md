# Copies in bounced light: the prototype and its numbers

- **What this is:** step 1 of [Copies in bounced light](2026-12-26-copies-in-bounced-light.md) ("the plan"), measured on 2026-12-26. The code is on the
  branch `forgedcc/bounced-copies-prototype` and isn't merged.
- **The question:** how much slower is gathering when copies share their mesh than when the same copies are written out in full in today's flat tree, and what
  does sharing save?

## 1. The answer
- **It depends on how many copies' boxes overlap at a place.** Copies that stand apart cost nothing extra. A forest where 4 boxes overlap takes about 1.6 times
  as long to gather, and one where 16 overlap about 2.5 times as long. Seen from among the trees, the densest forest took 3.3 times as long.
- **Sharing nearly removes the time to make trees and the memory.** 4 million triangles take 2.2 s and 282 MB in the flat tree, and 14 ms and 0.9 MB with shared
  meshes.
- **After a copy moved, shared meshes were faster in every scene but the smallest,** also in the dense forests, because the flat tree has to be made again.
- **If nothing moves, a dense forest renders faster with the flat tree.** The renderer keeps the tree from one picture to the next, so you only wait the 2 to 4 s to make it once.
- **100 million triangles in copies work.** Written out in full they would need about 7 GB (70 bytes for a triangle, from the scenes that fit).

## 2. The main table
Medians of 5 rounds. "Shared" is with the tighter boxes of section 5 (`tight32`). Overlap is how many copies' boxes are over a place of the floor on average.

| Scene | Copies × triangles | Making the trees, ms: full / shared | Gathering, ms: full / shared | Ratio | ns a ray: full / shared | All after one copy moved, ms: full / shared | Trees, MB: full / shared |
|---|---|---|---|---|---|---|---|
| Apart | 100,000 × 50 | 2904 / 120 | 601 / 588 | 0.98 | 227 / 221 | 3445 / 698 | 363 / 20.4 |
| Apart | 4,000 × 1,000 | 2097 / 13 | 498 / 522 | 1.05 | 185 / 193 | 2593 / 528 | 277 / 0.9 |
| Apart | 300 × 20,000 | 3040 / 25 | 366 / 346 | 0.95 | 185 / 173 | 3338 / 350 | 417 / 1.4 |
| Power line, 1,000 poles in parts | 8,996 in the list | 325 / 76 | 337 / 411 | 1.22 | 296 / 361 | 667 / 434 | 35.3 / 26.1 |
| Power line, whole poles | 4,996 in the list | 361 / 73 | 334 / 401 | 1.20 | 296 / 354 | 686 / 422 | 37.0 / 25.3 |
| Forest, overlap 1 | 4,000 × 1,000 | 2216 / 13 | 519 / 525 | 1.01 | 621 / 628 | 2755 / 538 | 282 / 0.9 |
| Forest, overlap 4 | 100,000 × 50 | 2863 / 135 | 667 / 989 | 1.48 | 432 / 640 | 3601 / 1125 | 385 / 20.4 |
| Forest, overlap 4 | 500 × 1,000 | 327 / 3 | 576 / 928 | 1.61 | 501 / 807 | 915 / 938 | 35 / 0.2 |
| Forest, overlap 4 | 4,000 × 1,000 | 2179 / 14 | 720 / 1123 | 1.56 | 550 / 857 | 2972 / 1134 | 282 / 0.9 |
| Forest, overlap 4 | 7,900 × 1,000 | 4519 / 18 | 739 / 1174 | 1.59 | 541 / 859 | 5250 / 1188 | 556 / 1.7 |
| Forest, overlap 4 | 300 × 20,000 | 3511 / 30 | 922 / 1445 | 1.57 | 940 / 1472 | 4466 / 1444 | 420 / 1.4 |
| The same from among the trees | 4,000 × 1,000 | 2388 / 14 | 436 / 741 | 1.70 | 601 / 1021 | 2827 / 754 | 282 / 0.9 |
| Forest, overlap 16 | 100,000 × 50 | 2930 / 141 | 960 / 2244 | 2.34 | 473 / 1106 | 3896 / 2385 | 384 / 20.4 |
| Forest, overlap 16 | 4,000 × 1,000 | 2399 / 13 | 954 / 2439 | 2.56 | 474 / 1212 | 3245 / 2457 | 282 / 0.9 |
| Forest, overlap 16 | 300 × 20,000 | 3559 / 30 | 843 / 2095 | 2.49 | 815 / 2023 | 4411 / 2106 | 420 / 1.4 |
| The same from among the trees | 4,000 × 1,000 | 2321 / 14 | 412 / 1376 | 3.34 | 594 / 1990 | 2668 / 1390 | 282 / 0.9 |

- The forests are pictures of 256 × 256, the others of 1024 × 1024, all with 8 threads. "ns a ray" is the time that passed for all threads together.
- **In most rows, the best time is within 3% of the median,** and the best times give the same ratios as the medians. The exceptions are the times to make small top trees.
- **In 512 × 512** the ratios of the forests were about the same (1.61 at overlap 4 and 2.37 at overlap 16), measured while 6 to 8 other cores were busy.

**Beyond the limit of 8 million triangles,** with shared meshes only:

| Scene | Copies × triangles | In full, M triangles | Making the trees, ms | Gathering, ms | ns a ray | All after one copy moved, ms | Trees, MB |
|---|---|---|---|---|---|---|---|
| Apart (1024 × 1024) | 100,000 × 1,000 | 99 | 141 | 622 | 231 | 752 | 20.5 |
| Forest, overlap 4 | 100,000 × 1,000 | 100 | 143 | 1189 | 882 | 1331 | 20.5 |
| Forest, overlap 4 | 5,000 × 20,000 | 100 | 39 | 2109 | 1586 | 2123 | 2.3 |
| Forest, overlap 16 | 100,000 × 1,000 | 100 | 148 | 2537 | 1225 | 2674 | 20.5 |

- **25 times as many copies cost almost nothing more for a ray** (857 and 882 ns at overlap 4).

## 3. Where the time goes
Counted for each ray in a build of its own, 4,000 copies of 1,000 triangles. A copy is "entered" when the ray meets its box, and "met" when the ray also meets the
mesh's box in the mesh's space.

| Scene | Way | Boxes in the top tree | Copies entered | Copies met | Boxes in meshes | Triangles | Boxes and triangles in the flat tree |
|---|---|---|---|---|---|---|---|
| Apart | full | | | | | | 29 and 3 |
| Apart | shared, the plan's text | 24 | 0.6 | 0.3 | 6 | 3 | 1 and 0 |
| Forest, overlap 1 | full | | | | | | 78 and 28 |
| Forest, overlap 1 | shared, the plan's text | 36 | 2.8 | 2.0 | 53 | 28 | 1 and 0 |
| Forest, overlap 4 | full | | | | | | 75 and 28 |
| Forest, overlap 4 | shared, the plan's text | 51 | 6.2 | 3.8 | 89 | 41 | 1 and 0 |
| Forest, overlap 4 | with tighter boxes | 44 | 4.6 | 3.6 | 85 | 40 | 1 and 0 |
| Forest, overlap 16 | full | | | | | | 70 and 27 |
| Forest, overlap 16 | shared, the plan's text | 85 | 14.4 | 7.7 | 144 | 52 | 1 and 0 |
| Forest, overlap 16 | with tighter boxes | 68 | 9.8 | 7.1 | 133 | 51 | 1 and 0 |
| Overlap 16, among the trees | full | | | | | | 84 and 28 |
| Overlap 16, among the trees | shared, the plan's text | 129 | 29.8 | 18.1 | 226 | 54 | 1 and 0 |
| Overlap 16, among the trees | with tighter boxes | 106 | 22.7 | 17.3 | 213 | 53 | 1 and 0 |

- **The time follows the number of boxes and triangles tested.** At overlap 16 from among the trees that number is 3.7 times as large with shared meshes, and the time 3.8 times.
- **Most of the extra boxes are in meshes that the ray passes through without a hit.** The flat tree mixes the leaves of neighbouring copies in small boxes. With shared
  meshes each copy that the ray meets is searched from the top.
- **Taking a ray into a mesh's space is cheap** (7 to 10 ns). Making a `RayQuery` for it costs about 90 to 110 ns more, which is a small part of the whole:
  the ways that save it gained 1 to 7% (section 5).
- **No single phase is to blame.** At overlap 16 the camera's rays, the first hits, the test for walls and the paths each took 2.5 to 3.8 times as long. The test for
  walls is the largest part from above (675 of 954 ms in full), because a cell between leaves has many hits that don't see each other.

## 4. The prototype and how it was checked
**It gathers** from ordinary objects in the flat tree and from copies through one tree for each mesh and a tree of boxes on top. All five queries ask both:
`closest`, `closestFront`, `blocked`, `open` and `empty`. Copies are moved, turned, tilted, scaled unevenly, and every third one is mirrored.

**Scenes without copies are unchanged.** The old and the new program took turns for 5 rounds in the 8 scenes of `forgedcc_gather_times`. All bytes are the same, and the
medians are within 1.5%, except the shortest scene (69 and 71 ms).

**The same scene in both ways,** 2 million random rays and then the light:

| Scene | Rays that hit in one way only | Hits more than 0.1 mm apart | Points with exactly the same light | Light off, at 95% of the points / at most | All light |
|---|---|---|---|---|---|
| Forest, 400 × 1,000, overlap 4 | 1 | 12 | 2887 of 3512 | 0.16% / 31% | -0.029% |
| Forest, 400 × 1,000, overlap 16 | 2 | 7 | 3003 of 3282 | 0.00% / 4.6% | -0.001% |
| Power line, 40 poles, from inside | 0 | 10 | 5117 of 5117 | 0.00% / 0.00% | 0.000% |
| Apart, 400 × 1,000 | 0 | 1 | 12472 of 12636 | 0.00% / 0.57% | -0.000% |

- **For comparison, the flat tree against itself** with the ground shifted by less than a millimetre, so that all numbers round differently: forest overlap 4 0.09% / 4.7%, overlap 16 0.02% / 4.6%,
  power line 0.007% / 28%, apart 0.00% / 1.7%. So the differences are of the kind that rounding makes.
- **Where they come from:** the flat tree rounds each corner in the world to 32 bits, and a shared mesh keeps its own corners. A ray that grazes an edge can then hit another leaf. The 31% in the
  forest is likely one such point: there the camera's ray hit surfaces 0.58 m apart. I didn't trace it further.
- **`empty` never erred on the dangerous side:** no ray was blocked in 200,000 boxes that `empty` called empty. The side of the triangle and the material's color never differed.
- **We checked five ways of sharing.** Each gave the same bytes with one thread as with 8. All ways of sharing give the same light as each other, bit for bit.

## 5. Improvements that were tried
Gathering in the forest, 4,000 × 1,000, medians in ms.

| Way | Overlap 4 | Overlap 16 | Overlap 16, among the trees | What it costs |
|---|---|---|---|---|
| Full | 720 | 954 | 412 | |
| The plan's text, near copies first | 1210 | 2789 | 1557 | |
| Tighter boxes: around 32 placed nodes of the mesh's tree | 1123 | 2439 | 1376 | about 1 ms for 4,000 copies |
| The same with 128 nodes | | | 1303 | about 3 ms for 4,000 copies |
| The mesh's box tested first, and a quicker `RayQuery` | | | 1448 | a few lines in coredcc |
| That and 128 nodes | | | 1285 | both |
| The largest copies opened: 4 boxes for each copy, each standing for a part of the mesh's tree | | | 1236 | the top tree takes 5 times as long and twice the memory |

- **Visiting near copies first helps:** visiting them in any order took 27% longer at overlap 4 (3 rounds, 512 × 512). All other numbers here visit near copies first.
- **Tighter boxes gain the most for their cost:** they take 3 to 13% less time in the forests, need no more memory, and are little work to add.
- **Opening copies** gave the most in the worst scene (21%), and nothing with 20,000 triangles in a mesh. It needs a traversal of our own that starts at any node.
- **These improvements don't make shared meshes as fast as the flat tree.** Sharing itself causes the remaining difference.

## 6. When the flat tree would be the better choice
- **Trees that are kept:** at overlap 4 the flat tree costs 2.2 s more once and saves 0.4 s in each picture, so it pays from about the 6th picture. At overlap 16 it pays from the 2nd.
  Larger pictures send more rays, so there it pays sooner.
- The renderer can't build a flat tree for more than 8 million triangles. Whenever a copy moves, building the flat tree again takes 2 to 4.5 s.
- **Meshes used once,** such as the power line's wires: 3,000 wires in lengths of their own need 20.6 MB as trees of their own, and 26.4 MB in the flat tree. With the wires as ordinary objects, gathering
  took 1.15 instead of 1.22 times as long as in full, but making the trees 300 ms instead of 76, and as long again after a pole moved.

## 7. What the plan has to change
1. **Moving a copy can move the scene's centre.** The plan says that only the top tree is made again when a copy moves. But the flat tree stores each place relative to the centre of `world.bounds()`, and those bounds include the copies.
   So a copy that moves at the edge of the scene moves the centre, and then the flat tree has to be made again too. Today `RayTree::current` doesn't notice a moved centre, which does no harm yet. Either the centre must stop following the copies,
   or the flat tree must be checked against it. The prototype does the second.
2. **Mirrored copies need nothing in a shared mesh.** Which side of a triangle a ray meets is the same in the mesh's space and in the world, and the inverse transform gives the right normal.
   `mirrors(o.world) != group.mirrored` is needed only for a copy that is written out in the flat tree.
3. **Store the copy and the triangle of each hit separately.** One running number for all of them would not fit in 32 bits: 100,000 copies of 20,000 triangles are 2 billion.
4. **Tighter boxes and near copies first** belong in the design.
5. **The renderer rebuilds the whole top tree whenever anything in the list changes.** That takes about 13 ms for 4,000 copies, and 125 to 145 ms for 100,000. If a script moves one copy of many again and again, this is most of what is left.
6. **`Scene::empty`** has to test the box as a slanted one in the mesh's space. It says "not empty" a little more often than today, which costs a few rays and is safe.
7. **Tests against an object for each copy** can't ask for the same bytes. They need to allow a few points to differ, as in section 4.

**For the owner to decide:** whether 1.6 times (overlap 4) to 3.3 times (overlap 16) is acceptable in dense forests, or whether a list of copies that fits under the limit should be written out in full when it hasn't changed for some pictures.
The second gives the fastest pictures of a still scene, but it needs both ways in the program, and the light changes slightly when the way changes.

## 8. The plan's statements
**Section 2**

| Statement | Found |
|---|---|
| One tree for each mesh and a small tree on top | works |
| Pictures without copies stay the same byte for byte | true, in 8 scenes |
| coredcc needs no change | true. The prototype goes through the public nodes itself, because `GeometryBvh`'s own queries always start at the root and make a new `RayQuery` |
| A mesh's tree stays while its id and version stay | true: with 20,000 triangles in a mesh, 28 ms the first time and 1 ms after a copy moved |
| Only the top tree is made again when the list changes | **false** when the copy moves the scene's centre (section 7) |
| The limit counts a copied mesh once | built so, and 100 million triangles in copies were gathered |

**Section 3**

| Statement | Found |
|---|---|
| Distances mean the same when the direction isn't normalised | true |
| Flat copies have no inverse and could go in the flat tree | the first is true. The second wasn't tried: the prototype leaves them out |
| Ties need a fixed rule | true. Used: the flat tree first, then the lower copy, then the lower triangle |
| A hit needs the copy as well | true |
| Every query has to know both trees | true, all five |
| Mirrored copies turn front and back | **false** with shared meshes, true in the flat tree |
| Glowing copies need a list with a limit | not tried |
| One shared loop on `forEachPlaced` | not tried: the prototype goes through the clumps itself |
| `materialOfTriangle` needs the group | true: a copy keeps where its group's materials start |
| What `hashOf` has to compare | not tried, `hashOf` is unchanged |
| Comparing groups, not copies | true for the trees: the versions of the list are enough |
| A list that the cut shortens needs a version of its own | not tried. The prototype does keep its trees by the list's id and version, so it would use the uncut ones |

## 9. How it was measured
- **Machine:** Intel Core Ultra 9 386H, 16 cores, 32 GB, Windows 11. RelWithDebInfo, clang, 8 threads.
- **Each round** ran every way once, in the other order every second round: with new trees, again with the trees kept (this is the gathering time), and once more after one copy moved.
- **Other programs** kept 1 to 2 cores busy during the runs in sections 2, 3 and 5. The exceptions are the rows for 500 copies (5 cores), apart with 20,000 triangles (3), beyond the limit (3 to 4), and from among the trees at overlap 16 (3).
  An earlier series with 5 to 13 busy cores was repeated and isn't used, except where the text says so.
- **The forest:** trees 6 m wide and about 9 m high with leaves at random places, 3 m² of leaf over each m² of crown. The overlap was set by the distance between the trees.
- **I stopped the runs for overlap 64** after 5 rounds took more than 10 minutes, so this document has no numbers for it.
- **To run it again:** `forgedcc_gathered_copies_times`, whose options are at the top of `tests/render/placements/gathered_copies_times.cc`. The build that counts is `forgedcc_gathered_copies_times_counted`.

## 10. What was left out
- Glowing copies: they give no light to other surfaces.
- Copies with a flat transform: they are left out and counted. The scenes here have none.
- The cut view, the warnings (the renderer still says that copies are left out), and any limit beyond the number of triangles.
- `hashOf` in `bounced_light.cc`, so the renderer itself may keep old light when a copy changes.
- Keeping two sets of copies' trees, as the flat tree has for two views in turn.
- Moving the top tree's boxes without making it again.

## 11. Permanent tests
- **Ran, all passed:** `render_gather_*` (23), `render_placements_*` (5), `render_copies_*` (18) and `render_bounced_*` (40), in 6.5 minutes.
- **Didn't run,** because of the limit of 10 minutes in an hour: `scene_bounced*`, `scene_instances_*`, `cut_instances_*` and the rest.
- `render_copies_guards` passed although copies now are in bounced light: it looks for the warning, which the prototype still gives.
