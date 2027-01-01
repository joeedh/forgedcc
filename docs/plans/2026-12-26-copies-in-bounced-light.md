# Copies in bounced light

- **Status:** draft 3, pressure-tested (section 8) and approved by the owner with both recommendations of section 8, and built (section 9), 2026-12-26. It is stage 5 of [Drawing many copies of one mesh](2026-12-25-draw-instances.md)
  ("the copies plan"), which the owner split off from stage 4 on 2026-12-26.
- **What it is for:** copies block light and give it, also in a scene with a large forest. Before it, bounced light left them out, and a warning said so.
- **Measured:** [the prototype and its numbers](2026-12-26-copies-in-bounced-light-prototype.md) ("the results"). Its code is on the branch `forgedcc/bounced-copies-prototype`, which isn't merged.
- **Written by** `forge-planner`, from the design of `forgedcc-gi-planner`, who read the code at `9fa248f`.

## 1. Decided by the owner (2026-12-26)
- **Copies always share their mesh in bounced light.** The owner saw the prototype's numbers first:
  - Copies that stand apart cost nothing extra. A forest where the boxes of 4 trees overlap takes 1.6 times as long to gather, and one where 16 overlap 2.5 times. Seen from among the trees it is 3.3 times.
  - In these scenes that is at most about 1.5 s more for a picture.
  - For 4 million triangles the trees take 14 ms and 0.9 MB in place of 2.2 s and 282 MB. After one copy moved, sharing is as fast or faster in every scene.
  - Copies aren't written out in full when a scene stays still. That would be faster there, but it needs both ways in the program, and the light would change slightly at each switch.
- **Poles of generated buildings wait for this.** Until then they stay in their block's own mesh, so that they don't disappear from bounced light.
- **Over 1 million glowing triangles in copies,** rays don't aim at copies any more, and a copy that a ray meets by chance still gives its light. A warning says so.
- **A cut picture may lose its bounced light when the uncut one has it,** because the cut copies' meshes pass 8 million triangles. In that case the warning says that the cut caused the loss.

## 2. The design
- **One ray tree for each mesh that copies use,** in the mesh's own space, and a **top tree** with a box for each copy. A ray that meets a copy's box is taken into the mesh's space and asks that mesh's tree.
- **Ordinary objects stay in the flat tree of today.** Every query asks both. Pictures without copies stay the same byte for byte.
- **Near copies come first.** Any other order took 27% longer.
- **Tighter boxes:** a copy's box is put around the placed boxes of 32 nodes of its mesh's tree, not around the mesh's box. That saves 3 to 13% in the forests and costs about 1 ms for 4,000 copies.
- **A ray hit records two things:** which copy was hit (or no copy), and which triangle of that copy's mesh. One running number for all triangles would not fit in 32 bits.
- **Ties** go to the flat tree first, then to the lower copy, then to the lower triangle. So the bytes don't depend on the number of threads.
- **coredcc needs no change.**

### What is kept from picture to picture
| Kept | Until |
|---|---|
| A mesh's tree | its id or version changes, or neither of the last two scenes uses it |
| The top tree | a list's id, `version` or `meshVersion`, an object's matrix, whether it is visible, or the scene's centre changes |
| The flat tree | as today, or the scene's centre changes |

- **The last two top trees are kept,** just as the last two flat trees are, so that rendering two views alternately doesn't rebuild the top trees. The two top trees share the trees of the meshes.
  - A new top tree takes the meshes' trees from both kept ones, found by the mesh's id and version, before the older one is dropped. A mesh's tree goes when neither kept top tree uses it.
  - A picture without copies drops nothing, so that hiding all copies and showing them again is cheap.
- **Whether an object casts shadows** is read when a ray meets it. It changes no tree, but it changes the light (`hashOf`, below).
- **The bounds that give the scene's centre** include the copies. A copy that moves at the scene's edge would move the centre, and the flat tree would be made again each time.
  - So in a scene with copies (`hasCopies`: a visible object with a list), the centre is rounded to a grid. The grid is 1/16 of the scene's diagonal, after that is rounded up to a power of two (with `frexp`, not a logarithm).
    The centre then depends on the scene alone, not on what was drawn before, and it changes seldom.
  - It comes from `world.sceneBounds()`, the bounds before a cut, so that a moving plane doesn't move it.
  - A scene without copies keeps the exact centre of `world.bounds()`, and so its bytes. Hiding the last copy makes the flat tree again once, and the noise in the light changes.
  - `RayTree::current` compares the centre. Today it doesn't notice such a change.
- **The rays' offset isn't rounded.** It stays 5e-7 of the diagonal of `world.bounds()` and is worked out for each picture, because no tree has it in it. Rounded up it can be twice as large, and rays then start
  behind a board that lies close to the ground (section 8).
- Each change to a list rebuilds the whole top tree, which takes about 13 ms for 4,000 copies, and 125 to 145 ms for 100,000. Moving single boxes is left for later.

### Limits and warnings
- **8 million triangles,** with a copied mesh counted once. Over it there is no bounced light, with today's warning.
  - **A cut can go over it when the uncut scene doesn't,** because each cut copy's mesh counts in full: a level cut through 1,200 trees of 20,000 triangles has 8.8 million. With a cut the warning says that this is why (decided by the owner).
- **1,048,576 copies, counted for each object that draws them.** Over it there is no bounced light, with a warning that names the number. `kMaxCopies` isn't enough: it counts a list once, and any number of objects may share one.
  One million copies take 1.1 s and about 290 MB for the top tree, twice that when two are kept, and 670 MB more at the peak while a tree is made.
- **Copies with a flat transform** (scaled to 0 along an axis) are left out of bounced light, and a warning says how many. An ordinary flat object does block light, so the guide says that a flat copy differs.
  - The test is the cut view's, `cut::flattens`, moved to where both can use it. `Mat4d::inverted` isn't a test: it fails only when a number is exactly 0, which it isn't when a parent turned or tilted the copy.
- **Glowing copies:** `Scene::glowing` lists each glowing triangle of each copy, about 120 bytes each, and is made again for each picture that is gathered (300 ms and 216 MB for 1.2 million). The limit is 1 million glowing triangles in copies.
  - Over it rays don't aim at copies, and a copy met by chance counts in full, with a warning (decided by the owner). That is right on average, with more noise.
  - The weight between aimed and other rays (`glowChance`) must be left out for a copy that isn't in the list. The prototype has it, and loses 3 to 6% of the light when an ordinary object glows too.
- **How the warnings are given:** not through `Gathered::warning`, which `BouncedLight::update` turns into an error that loses the light. And not only when light is gathered: `update` returns early when the light is kept,
  so the warning would go after the first picture. The counts of flat copies and glowing triangles are kept beside the hash and reported with every picture.

### What says that the scene changed
`hashOf` in `bounced_light.cc` says whether the light on the GPU is still right. It skips an object that has only copies, before it adds the object's matrix. It has to add:
- the object's matrix, whether it casts shadows, and its list's `id`, `version` and `meshVersion`, also for an object that has a mesh of its own as well;
- in a scene with copies, the centre: with a cut it depends on what the cut left out, which nothing else here says. Without it the same scene could give two pictures, depending on what was drawn before;
- for each group, its mesh's id and version and the materials of its parts, by their values. Without them, a copy whose color changed would keep the old light.

It goes by groups, not by copies, so 100,000 copies cost nothing here. (A cut copy is a group of its own, so there can be 4,096 more.)

### With the cut view
Light is gathered from the world after the cut, and the sky lights a room that a cut opens (decided by the owner).
[What this plan needs to know](2026-12-26-copies-in-the-cut-view.md#for-stage-5-bounced-light) is written there.
- A shortened list never has the id of the uncut one, and `meshVersion` alone can change when the plane moves. Both are in the table above. `source` must not be a key.
- **Each cut copy has a mesh of its own** (there can be up to 4,096 cut copies), and each of those meshes gets its own tree, like any other mesh. The results include a scene with that many separate meshes: about 3,000 wires, each with its own mesh, whose trees took 76 ms in all
  against 325 ms in the flat tree.
- **The flat tree is made again when the plane moves** if the plane cuts or leaves out an ordinary object, which gets another mesh. That is nearly always so for a plane through the ground. The copies' trees don't depend on it,
  but it means that a cut through a large ordinary object costs as much as today.
- **Trees of meshes that are gone** are dropped by the rule in the table, or a moving plane would fill the memory. With cut meshes of 8 million triangles in all, one set of trees is about 550 MB (70 bytes a triangle), and two are kept, as with the flat tree today.
- **Moving the cut plane rebuilds the trees of all cut copies.** That takes 0.24 s for 4,000 trees of 1,000 triangles cut at once, and 1.3 s for 1,000 trees of 20,000 triangles.

## 3. What to take care of
- **Distances:** the direction isn't normalised after it is taken into the mesh's space, so the distance along the ray means the same everywhere.
- **Mirrored copies need no special handling.** The side of a triangle that a ray meets is the same in both spaces, and the inverse transform gives the right normal.
- **A light's weight:** see "Glowing copies" in section 2.
- **The five queries `closest`, `closestFront`, `blocked`, `open` and `empty`** must each search both the flat tree and the top tree. `empty` may return true only when it is certain. For a copy it tests the box as a slanted one in the mesh's space.
- **Everything that takes a triangle's number** takes the pair: `surface`, `object`, `normal`, `smoothNormal`, and the points and hits that are kept.
- **Don't merge the prototype's code unchanged.** The prototype has options, counters and a copy of `RayQuery`'s constructor that knows the order of its members. The build keeps none of them. Where `GeometryBvh`'s own queries are as fast,
  it uses those.

## 4. Order of work
1. **A prototype:** done, 2026-12-26.
2. **The owner sees the numbers:** done, 2026-12-26.
3. **A pressure test** of this plan by a fresh agent: done, 2026-12-26 (section 8).
4. **The owner approved the plan** and both recommendations of section 8: done, 2026-12-26.
5. **The build,** in one pull request, with the guides (`docs/renderer/bounced-light.md`, `docs/renderer/copies.md`, `docs/rendering/bounced-light.md`). The warning that copies are left out goes.
6. `forgedcc-procedural` is told, so that poles can become copies.

## 5. Tests
- **Copies against an object for each,** with turned, mirrored and unevenly scaled copies, two materials, a glowing one, and one left out of shadows. The bytes can't be the same: a flat tree rounds each corner in the world.
  - **Both scenes need the same centre,** or the cells lie elsewhere and the noise is another. A scene of objects alone has the exact centre. So both get the same small copy, out of the picture, which rounds the centre in both.
  - **Ray by ray, which is the sharp test:** 1 million random rays with `closest`, `closestFront`, `blocked` and `empty`, comparing whether they hit, where (within 20 offsets), the side, both normals and the material.
    At most 10 rays may differ in any one of these. A correct build had 0 to 2, and each of 7 mistakes that rays can show had more than 700 in one of them.
  - **The light, for what rays don't show** (the lights' weights): 256 rays a point, and all the light within 0.3%. A correct build had at most 0.09% in four scenes with glowing copies, and glow that counts twice 0.87%.
  - **No limit for single points in this scene.** In a correct build 95% of the points were within 14.5% only, because the list of glowing triangles has another order and other random numbers. Without a glowing copy it was still 1.9%.
    The forest of the results keeps draft 2's limits (0.1% for all light, 0.5% at 95% of the points), once both have the same centre.
- **Copies against path tracing.** `reference.h` makes its own `Scene` without copies and asks for a surface by the triangle alone. So it traces the same scene with an object for each copy, and the points are compared by their place in the world,
  since the two centres can differ.
- **Glowing copies over their limit,** with an ordinary glowing object beside them, against the scene under the limit: the same light on average, and the warning.
- **Scenes without copies:** the same bytes as before, in the 8 scenes of `forgedcc_gather_times` and in `forgedcc_render_dump`.
- **What gathers again:** a changed material of a copy, a changed mesh with the same list, a moved copy, a moved object that has only copies. And what doesn't: nothing changed, and two views in turn.
  Also: an object with a mesh and copies, a changed `castsShadows` (the light is gathered again, and no tree made), and an object moved in the half that a cut leaves out, where drawing in either order gives the same bytes.
- **The flat tree stays** when a copy moves at the scene's edge, and when a plane moves that cuts copies only.
- **Render a cut view and an uncut view alternately,** and move a cut plane 100 times and check that memory doesn't grow.
- **The limits:** triangles, also over the limit only because of a cut, copies through several objects that share a list, glowing triangles, and flat copies, some of them turned and some flattened by their parent. Each has its warning,
  in the first picture and in a second one that keeps the light.
- **One thread and many** give the same bytes, also where copies touch.
- **Tests that now expect copies to be left out** change: `readers` in `test_placements.cc`, `guards` in `test_copies.cc` and `left_out` in `test_scene_instances.cc`.
- **Times, by hand:** the main table of the results again. No row may be more than 10% slower than the prototype (commit `a475b8f`, before the pressure test's switches), with both programs run in turns on the same day.
- **Later,** when a pinned UberTopo has it: a generated tile of 2 km (323,000 to 773,000 triangles, from `forgedcc-procedural`).

## 6. Left out
- **Opening large copies,** so that each has several boxes in the top tree: 21% faster in the worst scene and nothing with 20,000 triangles in a mesh, for five times the time to make the top tree.
- **Getting a ray ready faster:** 1 to 7%, and it needs a change in coredcc.
- **Moving a copy's box in the top tree** without making it again.
- **Writing copies out in full** when a scene stays still (section 1).

## 7. What changed from draft 1
- **Wrong in draft 1:** that only the top tree is made again when a copy moves (the scene's centre moves too), and that mirrored copies turn front and back in a shared mesh.
- **New:** near copies first, tighter boxes, the pair for a hit, the rounded centre, two top trees, the limit for glowing triangles, and tests that allow small differences.
- **Changed:** copies with a flat transform are left out with a warning. Draft 1 wanted to write them out in the flat tree.

**From draft 2 to draft 3,** by the pressure test:
- **Wrong in draft 2:**
  - that copies need no limit, and that a million take 200 MB;
  - that the light would be counted wrongly if only the aiming at glowing copies were left out;
  - that a moving plane leaves the flat tree alone;
  - that the offset has to be rounded;
  - that a correct build passes the limits of the test against objects.
- **New:** the centre from the uncut scene, and in `hashOf`; a limit for copies, counted for each object; the test for flat copies; how warnings reach the picture; the ray by ray test.

## 8. Pressure test
By a fresh agent, 2026-12-26, against the prototype's code. The numbers are from `forgedcc_pressure_copies` (`tests/render/placements/pressure_copies.cc`, in a commit of its own on this branch, with switches in the prototype).
Its scene "mixed" has 380 copies, turned, a third of them mirrored, scaled unevenly, with two materials, 40 lamps and 40 copies that cast no shadow.

### For the owner
Both recommendations were accepted on 2026-12-26.
1. **What happens with more than 1 million glowing triangles in copies?** Either way there is a warning.
   - **Recommended:** rays no longer aim at copies, but a copy that a ray meets by chance still gives its light. The light is right on average. The noise grows for few, small and bright lamps, and little for many weak ones.
   - **Draft 2:** copies stop glowing. One lamp too many then darkens the whole picture: by 9% with 40 weak lamps in the test scene, and by 25% with 6 bright ones.
   - Measured at 256 rays a point: found by chance, all the light was within 0.2% in three of four scenes and 0.7% in the noisiest. At the usual 32 rays, 6 bright lamps had half of the points off by more than 5%, against 0.8% when they are aimed at.
2. **May a cut picture lose its bounced light when the uncut one has it?** It happens when the cut copies' meshes have more than 8 million triangles in all.
   - **Recommended:** yes, and show a warning that names the cut as the cause. It takes about 1,100 copies of 20,000 triangles in the plane, and that many trees already take over 1.3 s for each place of the plane.
   - The other way is a higher limit with a cut, which costs memory: about 70 MB for each million triangles, twice.

### What broke, and the change
| Claim of draft 2 | What is true | How bad | Change |
|---|---|---|---|
| The number of copies needs no limit | Several objects can share a list, and `kMaxCopies` counts it once. 3 objects with a list of 1 million were valid: 2.9 s, 880 MB kept, 2.3 GB at the peak. The GPU's limit of 524,288 clumps allows about 128 million, by the code | Memory runs out, crash | A limit, counted for each object |
| A million copies take 200 MB | 204 MB are counted, 290 MB used, and 670 MB more than before at the peak. The time was better than claimed (1.1 s, not 1.5) | Memory | Numbers corrected |
| All light within 0.1% and 95% of the points within 0.5% | With the plan's own centres, 95% of the points are within 49 to 62% only, in the forest and with a correct build: one scene has the rounded centre, the other the exact one. In the mixed scene it fails with equal centres too (14.5%) | The test can't be passed | Section 5, ray by ray |
| The same limits find mistakes | A missing copy in 200, backs seen by the camera, and `empty` that forgets the copies change all the light by less than a correct build's own difference | Mistakes stay | Section 5, ray by ray |
| Leaving out only the aiming counts the light wrongly | Not when copies met by chance count in full: all light +0.06%, +0.7%, -0.002% and -0.16% in four scenes. With the prototype's weight it is wrong: -2.7% and -6.1% | Wrong light in the prototype | Section 2, question 1 |
| The rounded offset is harmless | It can be twice as large. In a scene of 1,100 m, with a board 0.6 or 0.9 mm above the ground, rays from the ground started inside the board. With the exact offset they didn't | Light leaks, rare | The offset stays exact |
| The flat tree isn't made again when the plane moves | It was made for each of 30 planes through a forest, because the ground was cut. It stays only when the plane cuts copies alone | Slow, as today | Text, and the uncut bounds |
| Flat copies have no inverse | Every flat transform that a second turn had tilted had one (50,000 of 50,000), with numbers up to 1e14 | The count and the warning are wrong | `cut::flattens` |
| A warning says how many (flat, glowing) | `update` makes an error of a warning from gathering, and says nothing when the light is kept | No light, or no warning | Section 2 |
| `hashOf` with lists and materials is enough | With a cut, the centre depends on objects that the cut left out. By reading | Light depends on what was drawn before | The centre goes in |
| `reference.h` works as for other scenes | It makes a scene without copies. By reading | The test can't be written | Section 5 |
| Two top trees need no more care | The prototype takes meshes' trees only from the tree that it replaces, and finds them by id alone. By reading | Trees made again each time | Section 2 |

### What survived
- **Pictures without copies keep their bytes:** a program built before the prototype's first commit and one built now gave the same hash in all 8 scenes of `forgedcc_gather_times`. The 23 tests `render_gather` pass.
- **The rounded centre keeps the precision.** 0 to 2 of 2 million rays differed from the scene of objects, at the origin and 1,100 m away, with the rounded and with the exact offset. By numbers: a place is at most 0.61 of the diagonal from the centre,
  which a float has to 4e-8 of the diagonal, and the offset is 5e-7.
- **A rounded centre stays:** a speck at the edge that moved by 5 cm changed the light by 3 to 8% at one point in 20 with the exact centre, and nothing with the rounded one.
- **When a copy crosses a border of the grid,** the light changes a little: 0.15% for the median point at 256 and 512 pixels, but 6% at 128, likely because its cells are too large for the grid. All the light stays within 0.1%. A copy that goes to and fro over a border
  uses the two kept flat trees.
- **Odd parents:** mirrored in one axis and in three, tilted and sheared, times 1e6 and 1e-6, 1,000 times along one axis, 1e-4 along one, and 10,000 km away. At most 1 of 1 million rays differed. Copies of 1e-6 under a parent of 1e6 had none.
- **Copies flattened** to as little as 1e-5 of their thickness gave the same results in the copied and written-out scenes. Below that both ways still block the same rays, but which side is met first is chance.
- **An object with both a mesh and copies** gives the same bytes as two objects. **Objects left out of shadows** block nothing, in both ways.
- **The bytes don't depend on the threads:** 1, 3, 8 and 12 threads, also with every copy twice at the same place, where every hit is a tie.
- **Mirrored copies need nothing, and distances need no care:** in the ray by ray numbers above. With the normal turned for mirrored copies, 67,300 of 539,244 hits were wrong.
- **Many meshes:** 4,096 copies with a mesh of 1,000 triangles each took 0.55 s for all trees, against 2.1 s in the flat tree, and 1.5 times as long to gather.
- **The numbers that the owner saw:** 1.58 (1.6) at overlap 4 and 2.56 (2.5) at overlap 16, measured again, medians of 5.
- **Dropping trees:** 30 places of the plane left no trees behind (at most 71 at once), and the memory stayed at about 30 MB.
- **`hashOf` by groups:** by reading. A list's `version` and `meshVersion` grow with every change, and ids and versions of cut lists and cut meshes are never used twice.

### Not checked
- The pressure test did not run the two kept top trees, the new `hashOf`, the warnings or the limits, because they had no code yet. It read those parts of the design against the code that they change.
- **Drawn pictures.** All numbers are from gathering, without the GPU.
- **Path tracing of copies.** The scene of objects was the measure, and it has its own tests against path tracing.
- **More than 3 million copies,** and the peak of memory with two top trees of a million.
- **From among the trees** (3.3 times), near copies first (27%) and the tighter boxes (3 to 13%): the prototype's numbers, not measured again.
- **A generated tile of 2 km.** Another program built on the machine all the time, so times are medians and can be off by a tenth.

## 9. What came out
Built on 2026-12-26 on the branch `forgedcc/bounced-copies`. How it works is in [the guide](../renderer/bounced-light.md#copies).

### What was built
- **All of section 2:** the meshes' trees and the tree on top (`gather/copies.h`), the pair for a hit (`TriangleRef` in `tree.h`), the rounded centre from the uncut scene, the exact offset,
  two kept trees on top that share the meshes' trees, the limits, the warnings with every picture, `hashOf`, and the cut view.
- **All of section 5** except the generated tile of 2 km, which waits for UberTopo: `tests/render/gather/copies/` without a GPU, `tests/render/bounced/test_copies.cc` in the renderer.
- **The build includes none of the prototype's options or counters.**

### Pictures without copies
They kept their bytes: 104 files of `forgedcc_render_dump` on WARP and 104 on the graphics card, and the light of the 8 scenes of `forgedcc_gather_times`.

### Copies against objects
| Test | Limit | Result |
|---|---|---|
| Ray by ray, 1 million rays with 540,668 hits, 203,975 of them on copies | 10 that differ | 0 |
| The same under odd parents (tilted, mirrored, 1e6 times, far away) | 10 | at most 1 |
| All the light, 256 rays a point, two scenes with glowing copies | 0.3% | 0.08% and 0.19% |
| All the light in the forest | 0.1% | 0.001% |
| Light found by chance, over the limit of glowing triangles | 1% | 0.06% |
| Path tracing: all the light, copies against objects | 0.5% | 0.15% |

### Mistakes made on purpose
Each was put into the code by hand, and taken out again.

| Mistake | Ray by ray | All the light |
|---|---|---|
| The normal turned for mirrored copies | fails: 68,314 normals | fails: 17% |
| Every triangle has the material of its mesh's first part | fails: 38,126 | fails: 4% |
| 1 copy in 200 missing | fails: 846 for the camera, 218 for `blocked` | passes |
| Copies left out of shadows block light | fails: 3,966 for `blocked` | fails: 1.8% |
| The camera sees backs | fails: 57,304 | passes |
| `empty` forgets the copies | fails: 14,966 | passes |
| Smooth normals by the direction's matrix | fails: 202,783 | fails: 3% |
| Glow in copies counts twice | passes | fails: 2.6% |
| Over the limit, glow weighed as if it were aimed at | | `chance` fails: 5% |
| `hashOf` without the centre | | `copies_centre` in the renderer fails |

So both tests are needed: rays don't show how lights are weighted, and all the light doesn't show a missing copy, the backs or `empty`.

### Times against the prototype
Both programs in turns on the same day, 3 times each with 2 rounds, medians, 8 threads. Forests are pictures of 256 × 256, the others of 1024 × 1024. Each cell is prototype / new. Other programs built and drew on the machine meanwhile.

| Scene | Copies × triangles | Gathering, ms | Ratio | ns a ray | Ratio | Rays, ratio | Making the trees, ms | All after one copy moved, ms |
|---|---|---|---|---|---|---|---|---|
| Apart | 100,000 × 50 | 562 / 548 | 0.98 | 212 / 206 | 0.97 | 1.00 | 118 / 107 | 660 / 659 |
| Apart | 4,000 × 1,000 | 527 / 513 | 0.97 | 195 / 191 | 0.98 | 0.99 | 13 / 13 | 511 / 514 |
| Apart | 300 × 20,000 | 362 / 357 | 0.99 | 182 / 180 | 0.99 | 1.00 | 25 / 24 | 359 / 366 |
| Power line, 1,000 poles in parts | 1000 poles | 169 / 169 | 1.00 | 378 / 377 | 1.00 | 1.00 | 94 / 74 | 227 / 186 |
| Power line, whole poles | 1000 poles | 162 / 166 | 1.02 | 362 / 369 | 1.02 | 1.01 | 69 / 72 | 179 / 174 |
| Forest, overlap 1 | 4,000 × 1,000 | 516 / 586 | 1.14 | 617 / 618 | 1.00 | 1.13 | 13 / 13 | 527 / 607 |
| Forest, overlap 4 | 100,000 × 50 | 958 / 1018 | 1.06 | 621 / 619 | 1.00 | 1.07 | 131 / 127 | 1084 / 1157 |
| Forest, overlap 4 | 500 × 1,000 | 975 / 992 | 1.02 | 849 / 794 | 0.94 | 1.09 | 3 / 3 | 953 / 1007 |
| Forest, overlap 4 | 4,000 × 1,000 | 1106 / 1204 | 1.09 | 844 / 826 | 0.98 | 1.11 | 14 / 13 | 1113 / 1214 |
| Forest, overlap 4 | 7,900 × 1,000 | 1149 / 1271 | 1.11 | 841 / 837 | 1.00 | 1.11 | 18 / 17 | 1147 / 1260 |
| Forest, overlap 4 | 300 × 20,000 | 1357 / 1443 | 1.06 | 1382 / 1351 | 0.98 | 1.09 | 24 / 29 | 1404 / 1454 |
| The same from among the trees | 4,000 × 1,000 | 701 / 694 | 0.99 | 966 / 954 | 0.99 | 1.00 | 12 / 13 | 673 / 699 |
| Forest, overlap 16 | 100,000 × 50 | 2155 / 2183 | 1.01 | 1062 / 1075 | 1.01 | 1.00 | 136 / 130 | 2323 / 2272 |
| Forest, overlap 16 | 4,000 × 1,000 | 2349 / 2198 | 0.94 | 1167 / 1173 | 1.01 | 0.93 | 14 / 13 | 2460 / 2212 |
| Forest, overlap 16 | 300 × 20,000 | 2064 / 1917 | 0.93 | 1993 / 1957 | 0.98 | 0.95 | 29 / 30 | 1999 / 1990 |
| The same from among the trees | 4,000 × 1,000 | 1319 / 1276 | 0.97 | 1907 / 1819 | 0.95 | 1.01 | 13 / 12 | 1283 / 1349 |

- **Two rows are more than 10% slower:** the forest at overlap 1 (14%) and that of 7,900 trees (11%). Measured again, 5 times each, they were 21% and 13%, and the forest of 100,000 × 50 was at 10% in place of 6%.
- **A ray isn't slower.** The time for one is within 6% in every row of the table. In the forests at overlap 1 and 4, seen from above, the new program casts 7 to 13% more rays.
- **The new program casts more rays** because the prototype used the exact scene centre, and the new program uses the rounded centre. The centre says where the cells lie, and that says how many rays look for walls between leaves.
  - With the exact centre in the new code, a temporary switch, two of these forests took 453 and 964 ms against the prototype's 500 and 977. The one of 100,000 × 50 took 889 against 808, with 10% more for each ray, which no other measurement showed.
  - No centre is better in general. Moved up or down in 11 steps, the rays for walls were between 448,000 and 600,000 at overlap 1 (exact centre: 468,000) and between 1.36 and 1.71 million at overlap 16 (exact: 1.61).
    A grid moved by a third of a step was tried, and was better in one scene and worse in the next.
  - So the plan's centre stays. The other way is the exact centre, which makes all trees again whenever a copy moves at the scene's edge.

### What differs from the plan
- **Two rows of the times table exceed the 10% limit,** as described above.
- Section 2 expected only a change in noise from the rounded centre, but we also measured a change of up to 13% in the number of rays, in either direction.
- **Path tracing is judged against the scene of objects:** that scene is itself 2.8% brighter in all than the paths and 3.7% off at the median at 32 rays a point. Copies may be at most 0.5 points further off, and at most 5% at the median.
- **A flat copy in the same list** as others changes roundings for those others. The test has the flat copies in a list of their own.

### Not checked
- More than 3 million copies, a generated tile of 2 km, and the memory at the peak with two trees on top of a million copies.
- How long a picture with a forest takes in a session, beyond one: 478 trees seen from within at 1600 × 900 took 4.0 s to gather, and 889 closer ones 6.7 s.
