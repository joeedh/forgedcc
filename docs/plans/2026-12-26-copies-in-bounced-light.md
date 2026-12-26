# Copies in bounced light

- **Status:** draft 1, 2026-12-26. Not pressure-tested and nothing is measured. It is stage 5 of [Drawing many copies of one mesh](2026-12-25-draw-instances.md)
  ("the copies plan"), which the owner split off from stage 4 on 2026-12-26.
- **What it is for:** copies block light and give it, also in a scene with a large forest. Today bounced light leaves them out, and a warning says so.
- **Written by** `forge-planner`, from the design of `forgedcc-gi-planner`, who read the code at `9fa248f` and ran nothing.

## 1. Decided by the owner (2026-12-26)
- **Copies share their mesh in bounced light.** The copies plan wanted to place each copy in the ray tree, and the limit of 8 million triangles would then have counted
  every copy.
- **A prototype comes first, and is measured.** If shared meshes are much slower, the owner sees the numbers before anything else is built.
- **Poles of generated buildings wait for this.** Until then they stay in their block's own mesh, so that they don't disappear from bounced light.

## 2. The design
- **One ray tree for each mesh that copies use,** in the mesh's own space, and a small tree on top with a box for each copy. A ray that meets a copy's box is taken into the
  mesh's space and asks that mesh's tree.
- **Ordinary objects stay in the flat tree of today,** so pictures without copies stay the same byte for byte. A query asks both and takes the nearer hit.
- **coredcc needs no change,** from reading: `GeometryBvh` takes any `GeometrySource`, and `Bvh::traverse` is public. Not tried.
- **Trees are kept.** A mesh's tree stays while its id and version stay. Only the top tree is made again when the list or the object's matrix changes.
- **The limit of 8 million triangles** counts a copied mesh once, and flat copies in full.

## 3. What to take care of
- **Distances:** the direction isn't normalised after it is taken into the mesh's space. The distance along the ray then means the same in both trees, and the ray's limits and its offset
  stay right.
- **Flat copies** have no inverse transform. They could be written out in the flat tree.
- **Ties** go to the lowest primitive today. Between copies, and between the two trees, there has to be a fixed rule too, so that the same input gives the same bytes with any number
  of threads.
- **A hit needs the copy as well as the triangle.** `SurfaceHit::triangle`, `row()`, `inMesh()`, `normal()` and `smoothNormal()` take a triangle's number in one flat tree.
- **Every query has to know both trees:** `closest`, `closestFront`, `blocked`, `open`, and `Scene::empty`, which walks the nodes itself and may say true only when that is certain.
- **Mirrored copies** turn front and back: `mirrors(o.world) != group.mirrored`, as `cache/units.cc` does. The sign of the combined matrix is often wrong for flat copies.
- **Glowing copies:** `Scene::glowing` lists each glowing triangle of each copy. It needs a limit of its own, with a warning.
- **One shared loop over what is placed,** on `forEachPlaced`, for `RayTree::build`, `RayTree::current`, `visibleTriangles` and `Scene`'s constructor. `materialOfTriangle` needs the group too.

**What says that the scene changed** (`hashOf`, `RayTree::current`)
- Both versions of the placements, the groups' meshes by id and version, and the materials in `placementMaterials`. Without the materials, a copy whose color changed would keep the old light.
- They are compared for each group, and not for each copy.
- `hashOf` skips an object that has only copies today, before it adds the object's matrix and whether it casts shadows.

**With the cut view:** light is gathered from the world after the cut, and the sky lights a room that a cut opens (decided by the owner). So copies that the cut leaves out have to be gone from what
rays meet. A list that the cut shortens needs an id or a version of its own, or the tree of the uncut scene would be used.
Both are built, and [what this plan needs to know about them](2026-12-26-copies-in-the-cut-view.md#for-stage-5-bounced-light) is written down there.

## 4. Order of work
1. **A prototype,** which isn't merged: the power line of the copies plan and a dense forest whose boxes overlap, each against the same copies written out in full, where they fit. Times to make
   the trees, to gather, and to gather again after one copy moved.
2. **The owner sees the numbers** if shared meshes are much slower.
3. **A pressure test** of this plan by a fresh agent, with the prototype's results.
4. **The build,** in one pull request.

## 5. Tests
- Gathered light with copies against the same scene with an object for each: turned, mirrored and flat copies, two materials, and a glowing one.
- A changed material of a copy, and a changed mesh with the same list, each gather again.
- A cut and an uncut view in turn.
- The limit, and the limit of glowing triangles.
- The same bytes with one thread and with many, also where copies touch.
- A large generated tile (about 390,000 triangles for 2 km, from `forgedcc-procedural`), once a pinned UberTopo has it: how long a cut and bounced light take.
- The checks in `test_copies.cc` and `test_scene_instances.cc` that bounced light leaves copies out change.
