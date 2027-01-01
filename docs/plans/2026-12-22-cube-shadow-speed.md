# Point light shadows: fewer draws, faster tests

- **Item:** number 8 of `2026-12-22-open-items.md` (forgedcc#57), given to forgedcc-2 by forge-planner. The owner
  approved it on 2026-12-22.
- **State:** draft 2, after a pressure test on 2026-12-22 ("Pressure test"). The owner approved it (forgedcc#58).
  **Part 1 built** (2026-12-22, branch `cube-tests-speed`; "Outcome").
  **Part 2 built** (2026-12-22, branch `cube-draws`; "Outcome"). **The plan is done.**
- **Read at:** forgedcc `4d72216` (master), UberTopo `0c1de7d`, coredcc `868c6cf`.
- **Where the code goes:** forgedcc only: `tests/render/` and `source/forgedcc/render/` (`cache.*`, `passes/`).

## What it is
Two parts, each a PR of its own:
1. **Faster cube tests.** The `render_cube_*` cases judge each pixel against rays in C++, and every ray is tested
   against every triangle. Make that checking code faster without judging anything differently.
2. **Fewer draws per cube face.** Each face of a point light's cube draws every group of casters whose bounds it
   sees, all 16 members of it. Draw only the members the face sees.

## What was measured (2026-12-22)
All on this machine, under the usual load of other sessions, with `forgedcc_render_tests` built at `4d72216` plus
scratch timers (not committed).

**Where a cube case spends its time:** a cube test case spends its time in the test's checking code, not on the GPU.
- `cube_faces` on WARP: 132 s wall, 150 s of CPU, almost all on one thread. forgedcc-1 measured 37 to 58 s on a
  quieter machine.
- `cube_above` on WARP: the first frame 5.9 s (making the pipelines), the second 16 ms; checking each view 0.9 s.
- **Why the checking costs so much:** a judged pixel tests a 13 × 13 grid of points around it. Each point casts 4 rays
  (`onFace`, the two of `crosses`, and `blocked`), and each ray loops over every triangle. With a stride of 3 that is
  about 20,000 judged pixels a view, so 20,000 × 169 × 4 ≈ 13.5 million rays, times 84 triangles in `cube_faces`.
- The grid keeps going after its points disagree, although the pixel is then skipped.

**Draws:** a scratch case `cube_many`, close to experiment 3 of the implementation plan: a floor, 100 boxes in blocks
of 16, lights above them, 512² faces, 512² picture, 1 sample, best of 15 frames, two runs each.

| Lights | Groups drawn a frame | Casters drawn | Each caster culled alone | All casters × 6 faces |
|---|---|---|---|---|
| 1 | 25 | 313 | 125 | 606 |
| 4 | 97 | 1,192 | 485 | 2,424 |
| 16 | 349 | 4,096 | 1,857 | 9,696 |

| Frame on WARP | Groups of 16 (today) | Groups of 1 (scratch build) |
|---|---|---|
| No shadowed light | 37 to 38 ms | 38 to 40 ms |
| 1 light | 34 to 42 ms | 34 to 40 ms |
| 4 lights | 101 to 115 ms | 92 to 93 ms |
| 16 lights | 382 to 407 ms | 322 to 331 ms |

- Culling each caster alone draws 40% to 45% of today's casters, and saves 15% to 20% of the frame at 16 lights.
- At one light it saves nothing measurable.
- On the RTX 5050 the 16 lights' frame takes 12.5 ms either way, so the GPU isn't the problem there.
- Most of what 16 lights cost is therefore not wasted draws. Most of the cost comes from drawing the 96 cube faces and
  from the shadow taps in the main pass. That cost is outside this item ("Not in this plan").

## Part 1: faster cube tests
The tests must judge exactly what they judge now. **The check:** every case prints, for each run, its counts (deep in
light, in shadow, on seams, wrong, worst, lowest angle, too bright, the rib's pixels). After the change, these lines
must be the same, character for character, on both adapters.

### 1a. Skip objects a ray can't reach
- `Scene` (`tests/render/scene.h`) gets each object's range of triangles and its world bounds, padded by 1e-9 of
  the larger of the scene's size and the ray origin's distance from it. **The padding is required:** without it the
  pressure test's box test missed 0.7% of real hits.
- `trace`, and `blocked`, `crosses` and `onFace` in `test_cubes.cc`, test a ray against an object's box first (the slab
  test, over `[0, len]` for a segment), and its triangles only when the box is hit.
  - t0 starts at 0, so a ray that starts inside a box keeps it.
  - A direction component that is exactly 0 (`onFace` casts along an axis) is handled apart: the box is kept when the
    origin lies within that slab. The reject is written so that a NaN keeps the box.
- **Why it changes no result:** a triangle is skipped only when the ray can't touch its box, so it can't hit the
  triangle either. The padding covers rounding at the box's faces. The surviving triangles go through the same
  `intersect`, in the same order, so the nearest hit is the same one, ties included.
- `trace` is shared by the other render tests (AO, faces, lines, soft shadows, sky), which get faster too.
  `test_renderer.cc` has loops of its own (`occluder`, `onFace`) and doesn't.

### 1b. Stop the grid once it disagrees
- In `runOne`, leave the 13 × 13 loop as soon as `closed > 0 && open > 0`. Such a pixel is skipped today after the
  full grid. The loop's work after `closed` and `open` are both above 0
  changes none of the test's counts.

### 1c. Two threads, if needed
- If a case still takes over 20 s on WARP here, `runOne` splits the rows between 2 threads. The pressure test expects
  this for `cube_faces` (1a alone is about 3 times faster).
- Each thread keeps its own tally and its own wrong pixels. The wrong-pixel lines are buffered, merged in row order,
  and cut to the first 8, so the output is the same.
- The threads are compared with a 1-thread run, in case a worker thread's floating-point mode (flush to zero) differs
  from the main thread's. No test uses threads yet; check how they are started without exceptions.
- **Why 2:** ctest runs 4 tests at once (`CMakePresets.json`), and other repositories build here.

### Expected
- 1a: a ray tests about 12 boxes, and the triangles of the one or two it reaches, instead of 84 triangles. Half of
  every box's triangles are back faces, which `intersect` rejects early, so a box costs about what a triangle does.
  About 3 times faster in `cube_faces` and `cube_room` (84 triangles, 12 objects each).
- **Target:** each cube case under 20 s on WARP here.
- **Timeouts stay at 600 s** until CI's MSVC runner, where both adapters are WARP and the cases took over 180 s, has
  times for the new code. Then they come down in a later commit.

### Tests
- **Before:** each cube case's times (not only `cube_faces` and `cube_above`), and its output twice on each adapter, to
  show the output is stable from run to run.
- The counts are compared before and after: all 6 cube cases, on WARP and the hardware adapter.
- The pictures too, byte for byte, from the PPMs the cases write under `FORGEDCC_TEST_OUT`.
- `ctest -L render` runs all of them, since `trace` is shared. Their output is compared the same way.
- Times before and after, in this plan's "Outcome".

## Part 2: fewer draws per cube face
### What changes
- **Each cast item keeps its world bounds.** `RenderCache::CastItem` gets a `Bounds3d`, set where the groups are
  synced (`cache.cc`, where `g.bounds = members.bounds`). The groups already compute every caster's bounds.
  The bounds are kept out of the group's signature, or a moved object would encode bundles again.
- **`drawCasts` for a cube face** (`passes/lists.cc`):
  - A group outside the face is skipped, as today.
  - A group whose members the face all sees (each member's bounds through `boundsInView`) is drawn by its bundle, as
    today. A group of one, such as a floor, always is.
  - Otherwise it is drawn without its bundle: the pass sets the cast pipeline and its two groups, and draws only the
    members the face sees, with the mesh's indices and `firstInstance` = the member's slot, as the bundle does.
  - The direct draws come before the face's one `ExecuteBundles`, which resets the pass's state.
- **Bundles are encoded exactly as today:** when a group's version changed and a face sees it, even if every face then
  draws it directly. So `bundlesEncoded` doesn't change in any test. The cost is a bundle that may go unused.
- **The sun's map is unchanged.** The sun's map draws one view. The fit of that view already contains every caster, so this change leaves the map alone.
- `castersDrawn` counts what is drawn.

### Why direct draws, and not groups of 1 or a bundle per face
- **Groups of 1** would reach the same frame times on WARP (the scratch build's, above). But groups of 1 give the sun's map and every face 101 bundles instead of 8,
  and they change the grouping rules that `cast_groups` and the rules tests pin down.
- **A bundle per face** is rejected because every light movement would force the bundle to be encoded again.
- **Direct draws** need no new state, and only a partly seen group pays for them. A group drawn this way costs one
  bounds test a member, and one draw call a member drawn.

### What it may break
- **The cube maps' depth values don't change.** Each face receives the same triangles as before, in a different
  order. The pass writes only depth and its depth test keeps the nearest fragment, so the order doesn't change any texel.
- **`render_rules_lights`, `render_soft_rules` and `render_soft_switch`** count bundles encoded, on the first frame and
  after a light or a panel moves. Encoding as today keeps them passing unchanged.
- **`render_rules_lights`** also asserts at least 3 × casters drawn with a sun and two cubes. Each caster is in some
  face of each cube, so that still holds.
- **The node smoke test** asserts `castersDrawn == 1` for one caster with the sun. Unchanged.
- **Direct draws cost CPU:** Dawn checks each one, about a microsecond, so a few ms for 1,857 draws.

### Expected
- `cube_many`: casters drawn fall from 313, 1,192 and 4,096 to 125, 485 and 1,857.
- 16 lights on WARP: from about 390 ms to about 330 ms, plus the direct draws' few ms. Fewer or no lights: unchanged.
- **A scene in which every group lies wholly inside one face gets no speed-up** from this change, and no extra cost.

### Tests
- `cube_many` becomes a real case, `render_cube_draws`. It checks the counts above exactly (`castersDrawn`) and doesn't
  judge pixels. It prints the frame's time without judging it either.
- **The maps' depth is unchanged:** the six cube cases' counts and pictures, byte for byte on both adapters, and the
  dump (`forgedcc_render_dump`) before and after. The cube pipeline is depth-only with `Greater`, so a texel keeps
  the nearest fragment whatever the order, and a culled member has no fragments.
- `render_rules_lights`, `render_soft_rules` and `render_soft_switch` pass unchanged.

## Not in this plan
- **Keeping a light's cube between frames,** when neither the light nor anything it sees moved. For a still scene this
  saves every face's draws, and repeated renders (`inspect`, agents' loops) are mostly still scenes. It needs its own
  rules for when a cube is stale, so it should be its own item.
- **The main pass's taps for 16 lights,** which cost more than the draws.
- **Fewer pixels judged** (a stride of 6 instead of 3) would also be faster, but it judges less. Part 1 avoids that.

## Pressure test
A fresh subagent tried to falsify draft 1 on 2026-12-22, with the plan and the code but not the author's reasoning.
It read the code and ran two scratch programs (an adversarial slab test and a cost model), and no GPU tests.

**Survived:**
- Skipping objects by box can't change `trace`, `blocked`, `crosses` or `onFace`: they keep the first nearest hit in
  index order, and only triangles with no hit are skipped. No cube scene has the sphere.
- Stopping the grid when it disagrees changes no count.
- Threads can give the same output (with the wrong-pixel lines buffered).
- 84 triangles and 12 objects in `cube_faces` and `cube_room`.
- Each caster's bounds are there at sync (`cache.cc`, the signature lambda).
- `castersDrawn` becomes exactly the per-caster count: 125, 485, 1,857.
- The cube faces' depth doesn't depend on draw order or on dropping members outside the face.
- `render_rules_lights`' "at least 3 × casters" and the node smoke test still hold.

**Broke, and what changed:**
- **The box test needs its padding.** Without it, 3,579 of 519,050 adversarial hits were lost. Draft 2 requires the
  padding, a zero direction component and NaN handled apart, and t0 = 0.
- **Draft 1 named the wrong test and the wrong fix for bundles.** The cube counts are in `render_rules_lights`, not
  `render_rules_cast`, and `render_soft_rules` has them too. Under draft 1 the floor's cube bundle would never be encoded,
  and a moved light could encode one for the first time. Draft 2 encodes bundles exactly as today.
- **"Wholly inside" needed a new function,** and a floor, a group of one, would always lose its bundle. Draft 2 uses
  the bundle when the face sees every member.
- **3 to 5 times was optimistic:** about 3 times, so `cube_faces` likely needs the 2 threads.
- **Lowering the timeouts to 180 s was wrong:** times from this machine don't justify it. CI's MSVC runner already
  took over 180 s.

**Added:** baselines run twice, pictures compared byte for byte, the dump before and after, the direct draws before
`ExecuteBundles`, and the bounds kept out of the group's signature.

## Outcome
### Part 1 (2026-12-22, branch `cube-tests-speed`)
- **Built as planned:** `Scene` keeps each object's box (`ObjectBox`, `reaches`); `trace`, `blocked`, `crosses` and
  `onFace` test it before the triangles; the grid stops when its points disagree; `runOne` judges every other row on a
  second thread and prints the first 8 wrong pixels in the picture's order.
- **The box padding differs from the plan:** the boxes are padded by 1e-6 of the scale, not 1e-9. A larger pad is no less exact
  (only triangles a ray can't touch are skipped) and leaves more room for rounding.
- `onFace` tests boxes only up to 2 lifts along its ray: a hit farther than that is never counted.
- **The same results:** the 6 cube cases' output, character for character, and their 76 pictures, byte for byte, on
  WARP and the RTX 5050, against master (`7a6cb50`). The two threads were compared the same way, against master's one.
- **The other users of `trace`, the same:** `main`, `prepass`, `shadow`, `ibl_image`, `msaa`, `aces`, the 5 `lines_*`
  cases, `post_plain`, `spot_edge` and the 8 `soft_*` cases of `test_soft.cc`, on both adapters: the same output (but a
  printed time) and pictures.
- **Times** (seconds, four cases at once under the other sessions' load; the soft cases didn't change):

| Case | WARP before | WARP after | RTX 5050 before | RTX 5050 after |
|---|---|---|---|---|
| `cube_room` | 138 | 21.5 | 142 | 19.6 |
| `cube_faces` | 92 | 17.7 | 92.5 | 15.9 |
| `cube_graze` | 34.6 | 13.3 | 33.3 | 11.9 |
| `cube_small` | 29.4 | 10.8 | 28.6 | 11.3 |
| `cube_far` | 18.3 | 10.1 | 17.0 | 9.3 |
| `cube_above` | 9.2 | 8.6 | 8.0 | 7.8 |

- The box test alone (one thread) gave 25.7 s and 34.3 s for `cube_faces` and `cube_room` on WARP: 3.6 and 4 times.
- **Timeouts stay at 600 s** until CI's MSVC runner has times for this code (`tests/CMakeLists.txt` says so).

### Part 2 (2026-12-22, branch `cube-draws`)
- **Built as planned:** `CastItem::bounds`, set at sync and kept out of the signature; `drawCasts` for a cube face
  executes a group's bundle when the face sees every member, and otherwise draws the members it sees directly, before
  the face's `ExecuteBundles`. Bundles are encoded as before. The sun's map is unchanged.
- **`render_cube_draws`** (`tests/render/test_cube_draws.cc`): 100 boxes in blocks of 16 and a floor draw exactly 125,
  485 and 1,857 casters under 1, 4 and 16 lights (313, 1,192 and 4,096 before), and none with 16 unshadowed lights;
  on the first frame and the fifth.
- **Frame times** for `render_cube_draws` are printed by the test without being judged. Each time is the best of 5 runs. The
  "before" times are the best of 15 runs, from "What was measured".

| Lights | WARP before | WARP after | RTX 5050 after |
|---|---|---|---|
| None shadowed | 37-38 ms | 39-44 ms | 6.6 ms |
| 1 | 34-42 ms | 37-44 ms | 8.5 ms |
| 4 | 101-115 ms | 75-83 ms | 9.7 ms |
| 16 | 382-407 ms | 300-314 ms | 11.6 ms |

- **The maps' depth is unchanged:** the dump's 104 files the same on both adapters, before and after; with part 1's
  tests built in, the 6 cube cases' output and 76 pictures the same as master's on both adapters.
- `render_rules_lights`, `render_rules_cast`, `render_soft_rules` and `render_soft_switch` pass unchanged, on both.
