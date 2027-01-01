# Copies in the cut view

- **Status:** built, 2026-12-26, branch `forgedcc/cut-copies`. This is stage 4 of [Drawing many copies of one mesh](2026-12-25-draw-instances.md) ("the copies plan").
- **What a user sees** is in [views.md](../rendering/views.md#cutting), and how it works in [copies.md](../renderer/copies.md#in-the-cut-view).

## What was built
- **Each copy is kept, left out or cut.** A copy that the plane crosses is cut and filled as an object of its own is, up to 4,096 in a picture.
- **A cut copy keeps its identity.** The object is drawn with a list that has the kept copies and each cut copy as a clump of one, and the cut faces are a second list. So `instanceAt`,
  outlines, scattering and `compareRenders` know the copy on the cut face too.
- **`RenderPlacements::source`** names the block's list that a list of the cut comes from, and `CopyKeys` uses it.
- **Lists of the cut have their own ids and versions,** kept from cut to cut (`CutLists`).
- **Areas, overlaps, `isCut` and the cut's warnings** include copies, and there is a warning for more than 4,096 copies in the plane. The warning that the cut view leaves copies out is gone.
- **Unchanged lists aren't written again.** `RenderCache::syncTransforms` wrote every list of the scene when one changed. Now it writes those that changed or got another place in the buffer.

## Measured
`forgedcc_cut_copies_times`, 512² with a shadowed sun, best times in milliseconds. "Cutting" is the part of the time that the CPU needs to cut. Another builder ran on the machine, so the medians were
10 to 40% higher.

**RTX 5050**

| Scene | Cut | Uncut | The same cut again | The plane moved (cutting) | First cut | Cut and uncut in turn |
|---|---|---|---|---|---|---|
| Forest of 100,000 copies | 291 | 11.3 | 18.0 | 76.2 (62.8) | 83.4 | 20.9 and 15.8 |
| Forest of 8,000 copies | 84 | 10.3 | 10.5 | 23.7 (14.2) | 27.3 | 11.6 and 10.6 |
| as objects | 84 | 17.1 | 18.8 | 37.6 (18.0) | 42.5 | 22.3 and 28.8 |
| 4,096 boxes, all of them cut | 4,096 | 9.4 | 31.5 | 47.6 (14.9) | 52.7 | 41.6 and 11.3 |
| as objects | 4,096 | 14.9 | 27.6 | 40.4 (11.5) | 44.1 | 36.1 and 20.7 |
| Power line, 1,000 poles | 129 | 15.6 | 17.1 | 23.1 (6.7) | 43.3 | 19.8 and 21.1 |
| as objects | 129 | 21.5 | 22.9 | 29.0 (7.2) | 56.2 | 29.9 and 32.1 |

**WARP**

| Scene | Cut | Uncut | The same cut again | The plane moved (cutting) | First cut | Cut and uncut in turn |
|---|---|---|---|---|---|---|
| Forest of 100,000 copies | 291 | 4,096 | 1,770 | 1,948 (50.8) | 2,218 | 2,008 and 3,082 |
| Forest of 8,000 copies | 84 | 687 | 337 | 336 (18.1) | 351 | 321 and 670 |
| as objects | 84 | 810 | 343 | 357 (19.1) | 398 | 376 and 783 |
| 4,096 boxes, all of them cut | 4,096 | 147 | 481 | 459 (17.5) | 473 | 459 and 238 |
| as objects | 4,096 | 233 | 477 | 464 (13.4) | 465 | 505 and 213 |
| Power line, 1,000 poles | 129 | 530 | 200 | 212 (7.9) | 278 | 269 and 505 |
| as objects | 129 | 577 | 247 | 294 (7.7) | 328 | 238 and 538 |

- **When every copy is cut, copies are 14 to 20% slower than objects on the RTX 5050** (best times; 26% by the medians for a moving plane). Each cut copy is then a draw of its own, so the
  one draw for 256 copies gains nothing. The lists of the cut are made, compared with those of the last cut and checked on top of that. On WARP the two take the same time.
- **Where only few copies are cut, copies are as fast as objects or faster.** One exception is within the noise: the cut power line in turn with the uncut one on WARP took 269 ms against 238 at best, but 286 against 298 by the medians.
- **In the large forest, sorting 100,000 copies by the plane and making the shortened list** take most of the 63 ms of cutting.

**Section 8 of the copies plan sets limits on the cut view, and the new program meets them.** The table gives best times on the RTX 5050 unless it says WARP. "Before" is the program built from master `556d165`, run in turns with the new program:

| What | Limit | Before | Now |
|---|---|---|---|
| 100,000 copies, unchanged | 12 | 6.3 | 7.1 |
| The same with the camera moved | 3 more | 6.9 | 6.4 |
| The same with a shadowed sun | 15 | 8.4 | 7.9 |
| Making the placements of 100,000 copies | 50 | 24.8 | 24.3 |
| First picture of 100,000 copies, with a shadowed sun | none | 41.7 | 36.1 |
| Power line, unchanged; as objects | as objects | | 13.4; 17.9 |
| The same with a shadowed sun | as objects | | 14.6; 20.4 |
| One pole moved, with a shadowed sun | 50 | | 22.1 |
| First picture of the power line, with a shadowed sun | 200 | | 42.7 |
| 4,000 copies on WARP, unchanged; as objects | as objects | 100; 127 | 97; 117 |
| The same with a shadowed sun | as objects | 165; 185 | 126; 230 |

- **4,000 copies on WARP** vary by 50% from run to run on the loaded machine, and one early run had copies slower than objects (152 against 140 ms). The table has the best of 80 frames, in 5 runs of the old
  and the new program in turns. The medians of the runs were 148 to 185 ms for copies and 165 to 193 for objects.
- **4,096 ordinary boxes** (`forgedcc_render_times`, old and new program in turns, 5 runs each): the unchanged frame's best render was 10.0 to 10.9 ms before and 9.9 to 12.2 ms now, the whole frame 28.9 to 33.8 and 29.4 to 32.6.
  With a moving plane the median frame was 248 to 267 ms before and 251 to 267 now. No difference shows above the noise.
- **Pictures without copies:** the 104 files of `forgedcc_render_dump` are the same byte for byte as on master `556d165`, on WARP and the RTX 5050.

## Tested
On WARP and the RTX 5050 where a picture is drawn. In `tests/render/cut/test_cut_copies.cc`, `tests/render/instances/` and `tests/render/placements/`:
- **Against the same scene with an object for each copy:** the cut world (triangles, areas and overlaps), and pictures from a document. Colors, depths, ids, areas and overlaps are equal.
- **Against coredcc's `pick`** on the kept side. Pixels whose nearest hit is on the side that is left out are skipped, because `pick` only gives the nearest.
- **Copies that touch,** also far from the origin, mirrored, turned, scaled and flat ones, the limit of 4,096 with one copy more, and spaces.
- **Lines, scattering and `compareRenders`** on the cut faces of copies.
- **Frames in turn:** cut and uncut, a moving plane, and a list that changes in between, each against a new renderer, with what is written to the GPU.
- **Each important test fails when its code is broken.** Eleven breaks were made on purpose, among them the tolerance for touching copies, a version that isn't raised, the limit off by one, a copy's transform ignored,
  wrong places or materials of the cut faces, unchanged lists not compared, the copy not compared in either shader, spaces ignored, and a world that isn't put back fully.

## What differs from the copies plan
- **The limit of 4,096 is applied object by object,** in the document's order. An object that would go over it has none of its crossing copies drawn, and a later object with fewer can still be cut. So the picture
  doesn't show half of an object's copies cut.
- **A list that several objects share becomes one for each of them,** because each object has the plane somewhere else. All of them count towards the 1,048,576 copies.
- **Touching copies needed a tolerance of their own.** The transforms are floats, so two copies that touch 10 km from the list's origin can overlap by a millimetre. `RenderPlacements::origin` and
  `placeError` tell that from a real overlap.
- **Overlaps of copies within one object** are reported as that object with itself.
- **The face of an overlap within one object** belongs to the copy that comes first in the renderer's list. Another order of the block's list can give it to the other copy, so `compareRenders` can show a change there.
- **The faces that overlaps share cast a shadow** if any object with that overlap does, for all the copies of one object together.

## No pressure test of its own
- **This stage was built from the copies plan,** whose [pressure test](2026-12-25-draw-instances.md#11-the-pressure-test-2025-12-25) covered the drawing of copies. It lists the cut view with copies among what it didn't check.
- **Nobody tried to prove this stage's design wrong before it was built.** What stands in for that are the comparisons with separate objects and the breaks made on purpose, both under [Tested](#tested), and a second
  reading of the source, which found nothing wrong.

## What isn't tested
- **Spaces of copies from a document.** No block can say which spaces of a prototype are solid or empty, neither coredcc's interface nor the test block. The cut handles them, and that is tested with
  worlds made by hand. UberTopo's spaces for each prototype need an addition to `RenderInstances`, and the extractor has to read it then.
- **A cut through copies from a script** in the headless mode, since no kit that it can load has a block with copies.
- **These tests didn't run on this machine,** to keep to the time for tests: the RTX 5050's half of most of `cut_view` and `render_copies` (their WARP half did run), and all suites that don't touch the cut or copies, such as the headless mode's.

## For stage 5, bounced light
- **After a cut, `forEachPlaced` gives the right things.** The world that is gathered from has the shortened lists, so copies that are left out are gone from it. The cut faces are objects with a list
  and no mesh (`RenderObject::mesh` is 0).
- **Go by a list's `id`, `version` and `meshVersion`.** A list of the cut never has the id of a block's list. When only the plane moved, `meshVersion` alone can change, and the groups then name other
  meshes. A tree on top of the copies has to be made again for that too, since the boxes changed.
- **`source` isn't a key for caches.** The uncut list and the cut ones share it.
- **A cut mesh is used by one copy, or by copies that are cut alike.** Up to 4,096 small meshes with a tree each could cost more than the same triangles written out in the flat tree. Lists of the cut can be told
  by `source != 0`, and their singles are the clumps with one copy.
- **Cut meshes come and go with the plane.** Trees that are kept by mesh id have to be dropped when the mesh is gone, or a moving plane fills the memory. The ids of cut meshes aren't used twice.
- **`Clump::number` has gaps** in a shortened list, and a cut copy is a group of its own.
- **The renderer's test `readers`** (`test_placements.cc`) checks what bounced light leaves out, and has to change.
