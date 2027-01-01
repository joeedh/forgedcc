# Repeated bodies as copies in forgedcc: outcome

Stage 4 of UberTopo's plan
[Repeated bodies as copies](https://github.com/joeedh/UberTopo/blob/master/docs/plans/2026-12-26-bodies-as-copies.md), draft 4. Built on 2026-12-27 on the branch
`procedural-bodies-as-copies`. How it works now: [Bodies of a generated block](../renderer/copies.md#bodies-of-a-generated-block).

## What was built
1. **The pin:** UberTopo `6db6e4f` ([record](../tasklist/pins/from-2026-12-24.md)). It also brings UberTopo#32, faces that are flat except for rounding. Nothing in forgedcc
   needed a change for it.
2. **Counts:** `updateGenerated` and `document.summary` give `bodyCopies` and `kindsWithRooms` beside `wires`.
3. **Faces:** the pixels of a body that is a copy have the face that they would have in the object's mesh (`host/render/name_pixels.h`), in `faceAt`,
   sheets and `pickKey`.
4. **Comparing renders:** `compareRenders` doesn't compare the keys of bodies. `RenderResult::instanceIsBody` says which keys these are. Keys of wires and of
   ordinary copies are compared as before.
5. **Patterns:** noise, box images and bumps run through bodies in the object's space. Wires and ordinary copies keep that of their own mesh.
6. **The cut view** cuts up to 20,480 copies in place of 16,384.
7. Every document has the setting turned on.
8. The guides.

## Different from the plan
- The cut view's limit is 20,480 copies, although the plan said 65,536. With 65,536 turned bodies the first cut picture takes 21 s and 5.9 GB on WARP, and with 65,536 overlapping ones 82 s
  there and 79 s on the graphics card. 20,480 is the highest number measured that stays under 10 s on both adapters. The table is in
  [copies.md](../renderer/copies.md#in-the-cut-view). Bodies that overlap their neighbours take longer than 10 s also at 20,480: 15 to 23 s.
- **A switch for tests,** `forgedcc::listGeneratedBodies`, is a binding, so that C++ and node tests compare both ways in one binary.
- **Which copies are bodies is stored for each group** of the render world (`Group::objectSpace`), not for the whole list, because one list has wires and bodies.
- **No table of face numbers is kept between frames,** so none can go stale. Each body in a picture is asked for once.
- `docs/headless.md` was split; its table of methods is [headless/methods.md](../headless/methods.md).

## The stop rule
An ordinary picture of the power line (1,050 poles, 1024 × 1024) on WARP, 8 rounds with the setting off and on in turn, each the median of 7 pictures:

- off 332.5 ms, on 358 ms: **7.7 % slower**, so the setting stays on (the rule was 25 %);
- the rounds took 323 to 345 ms off, and 346 to 508 ms on. Six of the eight on were at most 373 ms; other work on the machine ran at the time.

## Times
Whole pictures in ms, off / on, at 1024 × 1024. Medians of 4 rounds for the line and of 3 for the posts, off and on in turn. The line has 4,192 wires and 3,147
insulators that become copies. The posts are 2,000 bodies in a row, which all do.

| | Line, WARP | Line, graphics card | 2,000 posts, WARP | 2,000 posts, graphics card |
|---|---|---|---|---|
| Next picture | 331 / 356 | 54 / 33 | 111 / 115 | 22 / 13 |
| After an edit | 709 / 572 | 480 / 268 | 189 / 133 | 100 / 30 |
| 16 samples | 2,686 / 3,202 | 81 / 47 | 692 / 781 | 31 / 18 |
| Cut, first | 1,433 / 1,049 | 1,217 / 707 | 1,143 / 364 | 941 / 86 |
| Cut, again | 363 / 380 | 107 / 91 | 205 / 313 | 66 / 49 |
| Bounced light | 337 / 354 | 66 / 44 | 122 / 122 | 32 / 19 |
| Bounced light, after an edit | 1,031 / 571 | 875 / 275 | 444 / 224 | 345 / 111 |
| Outlines and cavity | 494 / 538 | 63 / 42 | 150 / 142 | 30 / 14 |
| Memory of the process at the end, MB | 1,274 / 1,012 | 1,090 / 804 | 647 / 568 | 624 / 495 |

- **How exact this is:** two more scenes, bollards and a street, have no bodies that become copies, so off and on draw the same there. Their times still
  differed by up to about 20 % (a street with 16 samples on WARP: 1,025 and 819 ms), because the machine had other work. Smaller differences in the table say little.
- **Slower on WARP:** 16 samples of the line took 19 % longer, and cutting the 2,000 posts again 53 % longer. The plan knew of both kinds.
- On the graphics card, every measured case is faster with the setting on. The first cut of the posts takes a tenth of the time.

## Pictures compared
- **Wires and ordinary copies are unchanged byte for byte,** on both adapters: the render dump's 104 files, 39 pictures of three documents with wires (plain, cut,
  outlines, bounced light, and four patterns), and those of `forgedcc_cut_copies_pictures` (a store, a forest, lights), against the renderer before.
- **Off against on,** the kept power line at 1200 × 900 with one camera: 46 of 1,080,000 pixels differ for the whole line, 49 close to a pole, and 10 in a cut
  through the insulators. They are the edges of faces and of shadows.
- **Shadows:** a turned body's box is larger as a copy, so the sun's map is fitted a little differently. In one close picture 1,895 of 102,400 pixels changed for
  that reason alone. Without shadows none did.
- **Patterns:** 0 of 1,769 pixels of posts differ by more than 6 of 255.

## Tests
- **New:** `scene_generated_bodies` (both adapters), and `tests/node/bodies.test.ts` in `forgedcc_procedural`.
- **Faults put in once, each caught by a test:** a wrong place in the addition of face numbers; a table of numbers kept over a new version (made for the
  test, since the code keeps none); bodies' keys compared; wires' keys not compared; the flag missing in the cut's lists; the object's space for wires too;
  the normals of patterns in the wrong space; the limit off by one.
- **Changed because the setting is on:** `test_wires.cc` compares wires with the insulators in the mesh, as the shadows would differ otherwise. `test_cut.cc`
  and `test_faces.cc` take the expected triangles from the mesh with all bodies.
- **Passed at the end:** `scene_generated`, `scene_instances`, `cut_instances`, `render_instances`, `which_copy`, `compare`, `render_placements`, `render_copies`,
  `render_cut`, `cut_view`, `relief`, `network_nodes`, `host_generated`, `forgedcc_procedural`, `forgedcc_script_geometry`, `forgedcc_smoke`, `forgedcc_headless`
  and `forgedcc_mcp`. Some of the first eight ran after the step that touched them, and not again after the last one.

## Not checked
- These tests didn't run, because the hour's test time was used up (about 11 to 12 minutes in the fullest hour, more than the 10 that are allowed):
  `render_bounced`, `render_scatter`, `render_soft`, `render_sun`, the other `network_` tests, and `forgedcc_plugins`. The render dump covers part of the shader change.
- `forgedcc_mcp` ran before the last changes to the guides that it quotes.
- MSVC, which only CI compiles.
- Bodies with rooms inside: UberTopo keeps them in the mesh, and forgedcc only counts them.
