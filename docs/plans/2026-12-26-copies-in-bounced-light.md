# Copies in bounced light

- **Status:** draft 2, 2026-12-26, with the prototype's results. Not pressure-tested yet, and not approved. It is stage 5 of [Drawing many copies of one mesh](2026-12-25-draw-instances.md)
  ("the copies plan"), which the owner split off from stage 4 on 2026-12-26.
- **What it is for:** copies block light and give it, also in a scene with a large forest. Today bounced light leaves them out, and a warning says so.
- **Measured:** [the prototype and its numbers](2026-12-26-copies-in-bounced-light-prototype.md) ("the results"). Its code is on the branch `forgedcc/bounced-copies-prototype`, which isn't merged.
- **Written by** `forge-planner`, from the design of `forgedcc-gi-planner`, who read the code at `9fa248f`.

## 1. Decided by the owner (2026-12-26)
- **Copies always share their mesh in bounced light.** The owner saw the prototype's numbers first:
  - Copies that stand apart cost nothing extra. A forest where the boxes of 4 trees overlap takes 1.6 times as long to gather, and one where 16 overlap 2.5 times. Seen from among the trees it is 3.3 times.
  - In these scenes that is at most about 1.5 s more for a picture.
  - For 4 million triangles the trees take 14 ms and 0.9 MB in place of 2.2 s and 282 MB. After one copy moved, sharing is as fast or faster in every scene.
  - Copies aren't written out in full when a scene stays still. That would be faster there, but it needs both ways in the program, and the light would change slightly at each switch.
- **Poles of generated buildings wait for this.** Until then they stay in their block's own mesh, so that they don't disappear from bounced light.

## 2. The design
- **One ray tree for each mesh that copies use,** in the mesh's own space, and a **top tree** with a box for each copy. A ray that meets a copy's box is taken into the mesh's space and asks that mesh's tree.
- **Ordinary objects stay in the flat tree of today.** Every query asks both. Pictures without copies stay the same byte for byte.
- **Near copies come first.** Any other order took 27% longer.
- **Tighter boxes:** a copy's box is put around the placed boxes of 32 nodes of its mesh's tree, not around the mesh's box. That saves 3 to 13% in the forests and costs about 1 ms for 4,000 copies.
- **A hit is a pair:** the copy, or none, and the triangle in its mesh. One running number for all triangles would not fit in 32 bits.
- **Ties** go to the flat tree first, then to the lower copy, then to the lower triangle. So the bytes don't depend on the number of threads.
- **coredcc needs no change.**

### What is kept from picture to picture
| Kept | Until |
|---|---|
| A mesh's tree | its id or version changes, or neither of the last two scenes uses it |
| The top tree | a list's id, `version` or `meshVersion`, an object's matrix, whether it is visible or casts shadows, or the scene's centre changes |
| The flat tree | as today, or the scene's centre changes |

- **The last two top trees are kept,** as the last two flat trees are, so that two views in turn don't make them again. They share the trees of the meshes.
- **The scene's centre and the rays' offset** come from `world.bounds()`, which has the copies in it. A copy that moves at the scene's edge would move the centre, and the flat tree would be made again each time.
  - So in a scene with copies, the longest diagonal is rounded up to a power of two, and the centre to a grid of 1/16 of that. Both then depend on the scene alone, not on what was drawn before, and they change seldom.
  - A scene without copies keeps the exact centre, and so its bytes.
  - `RayTree::current` compares both. Today it doesn't notice such a change.
- **Any change to a list makes the whole top tree again:** about 13 ms for 4,000 copies, and 125 to 145 ms for 100,000. Moving single boxes is left for later.

### Limits and warnings
- **8 million triangles,** with a copied mesh counted once. Over it there is no bounced light, with today's warning.
- **The number of copies** needs no limit of its own: a scene has at most 1,048,576 (`kMaxCopies`). By the results that would be about 200 MB and 1.5 s for the top tree. Not measured.
- **Copies with a flat transform** (scaled to 0 along an axis) have no inverse. They are left out of bounced light, and a warning says how many.
- **Glowing copies:** `Scene::glowing` lists each glowing triangle, about 120 bytes each, and is made again for each picture. The limit is 1 million glowing triangles in copies, counted for each copy.
  Over it no copy glows in bounced light, neither when it is aimed at nor when a ray meets it by chance, and a warning says so. Leaving out only the aiming would count the light wrongly.

### What says that the scene changed
`hashOf` in `bounced_light.cc` says whether the light on the GPU is still right. It skips an object that has only copies, before it adds the object's matrix. It has to add:
- the object's matrix, whether it casts shadows, and its list's `id`, `version` and `meshVersion`;
- for each group, its mesh's id and version and the materials of its parts, by their values. Without them, a copy whose color changed would keep the old light.

It goes by groups, not by copies, so 100,000 copies cost nothing here.

### With the cut view
Light is gathered from the world after the cut, and the sky lights a room that a cut opens (decided by the owner).
[What this plan needs to know](2026-12-26-copies-in-the-cut-view.md#for-stage-5-bounced-light) is written there.
- A shortened list never has the id of the uncut one, and `meshVersion` alone can change when the plane moves. Both are in the table above. `source` must not be a key.
- **A cut copy has a mesh of its own,** up to 4,096 of them, and each gets a tree of its own like any mesh. The results have a scene like that: about 3,000 wires, each with its own mesh, whose trees took 76 ms in all
  against 325 ms in the flat tree. The flat tree then isn't made again when the plane moves.
- **Trees of meshes that are gone** are dropped by the rule in the table, or a moving plane would fill the memory.

## 3. What to take care of
- **Distances:** the direction isn't normalised after it is taken into the mesh's space, so the distance along the ray means the same everywhere.
- **Mirrored copies need nothing.** The side of a triangle that a ray meets is the same in both spaces, and the inverse transform gives the right normal.
- **All five queries** have to know both trees: `closest`, `closestFront`, `blocked`, `open` and `empty`. `empty` may say true only when that is certain. For a copy it tests the box as a slanted one in the mesh's space.
- **Everything that takes a triangle's number** takes the pair: `surface`, `object`, `normal`, `smoothNormal`, and the points and hits that are kept.
- **The prototype isn't to be merged as it is.** It has options, counters and a copy of `RayQuery`'s constructor that knows the order of its members. The build keeps none of them. Where `GeometryBvh`'s own queries are as fast,
  it uses those.

## 4. Order of work
1. **A prototype:** done, 2026-12-26.
2. **The owner sees the numbers:** done, 2026-12-26.
3. **A pressure test** of this plan by a fresh agent.
4. **The owner approves the plan.**
5. **The build,** in one pull request, with the guides (`docs/renderer/bounced-light.md`, `docs/renderer/copies.md`, `docs/rendering/bounced-light.md`). The warning that copies are left out goes.
6. `forgedcc-procedural` is told, so that poles can become copies.

## 5. Tests
- **Copies against an object for each,** with turned, mirrored and unevenly scaled copies, two materials, a glowing one, and one left out of shadows. The bytes can't be the same: a flat tree rounds each corner in the world. All the light may
  differ by 0.1%, and 95% of the points by 0.5%. The results had 0.03% and 0.16%.
- **Copies against path tracing** (`reference.h`), as the other scenes have it.
- **Scenes without copies:** the same bytes as before, in the 8 scenes of `forgedcc_gather_times` and in `forgedcc_render_dump`.
- **What gathers again:** a changed material of a copy, a changed mesh with the same list, a moved copy, a moved object that has only copies. And what doesn't: nothing changed, and two views in turn.
- **The flat tree stays** when a copy moves at the scene's edge.
- **A cut and an uncut view in turn,** and a plane that moves 100 times without the memory growing.
- **The limits:** triangles, glowing triangles and flat copies, each with its warning.
- **One thread and many** give the same bytes, also where copies touch.
- **Tests that now expect copies to be left out** change: `readers` in `test_placements.cc`, `guards` in `test_copies.cc` and `left_out` in `test_scene_instances.cc`.
- **Times, by hand:** the main table of the results again. No row may be more than 10% slower than the prototype.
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
