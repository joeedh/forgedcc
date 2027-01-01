# Sun shadows on large objects

- **Status:** draft 2, pressure-tested on 2026-12-26 by an agent that didn't write it ("Pressure test"). The owner approved it on
  2026-12-26 with both recommendations ("Decisions of the owner"). **All three stages are built** (2026-12-26): stages 1 and 2 on
  the branch `forgedcc/sun-shadows` ("What was built"), stage 3 on `forgedcc/sun-shadows-many` ("Stage 3"). The plan is done.
- **Branch:** `forgedcc/sun-shadows-prototype` has a prototype with every fix behind a switch that is off, and the
  experiment, `forgedcc_experiment_sun` (`tests/render/sun/`, run by hand). It isn't meant to be merged.
- **Today's code:** `docs/renderer/shadows.md`, `source/forgedcc/render/shadow.h`, `passes/shadow.cc`, `sunVisibility` in
  `shaders/lighting.slang`, the bias in `pipeline/pipelines.cc`.

## The problem

- A generated tile of terrain and roads, 2 km wide and one object, shows dark patches on lanes and ground when the sun is
  low. They go away without the sun's shadows.
- The sun has one shadow map of 2048 × 2048 texels. It covers the whole box of every object that is partly in view. On this
  tile a texel is 1.4 m wide, however close the camera is.
- The same large texels also lose real shadows. The road's edge stands above the grass and should shade it. That shadow is
  missing completely.

## Summary

- **Cause of the dark patches:** the depth bias (the small shift that keeps a surface from shading itself) comes from the
  wrong surface. It fits the triangle drawn into the map, not the one that looks the map up. Large texels make the mistake
  large enough to see.
- **Cause of the missing shadows:** the texels are too large. No bias brings those shadows back.
- **Recommended fix:** where today's texels are coarse, draw four maps by distance from the camera into the quarters of
  today's one map. Each quarter, 1024 × 1024 texels, is fitted to what the camera sees at its distance.
- I measured the result on the tile, with the camera at the bend and the sun at 10°. The share of wrongly dark pixels falls from 15.4% to 0.1%, and the share of wrongly lit pixels falls from 5.8% to
  0.05%.
- **Existing pictures:** all 104 files of `forgedcc_render_dump` stay the same to the byte. A user's own scene can change
  where its ground is much larger than what the camera sees.
- **Cost:** no more memory on the graphics card. About 1 ms on the CPU for each picture of the tile and 8 ms with 10,000
  objects, and about 14 ms once after each edit of a mesh of 340,000 triangles. Up to four times as much shadow drawing.

## How it was measured

- **Scene, made in code:** smooth hills with a curved road strip, as one object of 340,800 triangles, 2 km wide. Also a bumpy
  one (787,200 triangles), and the middle 500 m cut out of the same triangles (25,200).
- **The original wasn't used.** Its generator reached master while this ran. The scene in code already showed the same
  regular row of patches along the lanes, and here the exact height of the ground is known.
- I used three camera **views**. The first is at a bend, 4 m above the road, looking to the horizon. The second looks from 60 m above the road. The third shows the whole tile.
- **Truth:** rays through the triangles, and also marched over the exact height field.
- The tables below give each number as a percentage of the ground pixels that face the sun. The columns are:
  - *dark*: lit by the rays, but dark in the picture. *Leak*: the reverse. Both leave out 3 pixels around true edges.
  - *mean*: the average error of the sun's visibility.
  - *visible*: pixels whose color is off by more than 5 of 255.
- **Machine:** RTX 5050 Laptop, 900 × 900 pixels.
- **Measured twice:** the pressure test ran the tables of the cause and of the fixes again and got the same numbers.

## The proven cause

Three causes were possible. At the bend, sun at 10°:

| Test | dark | leak | What it shows |
| --- | --- | --- | --- |
| Today, 2048 | 15.35 | 5.75 | |
| Rays, triangles against the exact ground | 0.00 | 0.00 | (c) explains nothing |
| Triangles halved, 2048 | 19.40 | 5.78 | finer triangles don't help, so again not (c) |
| Map of 4096 | 13.87 | 5.75 | |
| Map of 8192 | 9.06 | 5.75 | (a) alone is a slow cure |
| Map of 16384 | 4.26 | 5.67 | |
| 2048, slope bias −6 in place of −3 | 3.77 | 5.75 | |
| 2048, slope bias −10 | 0.22 | 5.75 | (b): the bias alone clears the patches |
| 2048, lookup moved along the receiver's normal | 0.00 | 5.75 | (b): so does a bias from the right surface |
| 500 m tile, 2048 (texel 0.38 m) | 9.83 | 6.24 | a smaller tile has them too |

- **(b) The depth bias causes all of the dark patches.**
  - The rasterizer takes the bias from the slope of the triangle it draws into the map.
  - The filter reads up to 2 texels to each side, almost 3 m here. There it finds a neighbour that faces the sun more, such as
    the other lane or the shoulder. That neighbour has a small bias.
  - The receiver faces the sun less and needed a larger one, so it counts as shaded.
  - The experiment reads the drawn map and gives each wrongly dark pixel a reason. On the 2 km tile 96 to 100% of them are this
    one. On the 500 m tile the bias explains 79% of the wrongly dark pixels. The other 21% come from real relief that is smaller than one texel of the map.
  - No pixel was dark because of its own triangle's bias.
- **(a) The texel size: how deep and wide the patches are, and all of the missing shadows.**
  - The error grows with the texel, so larger maps shrink the patches. At 5° a map of 4096 is worse than 2048 (40% dark against
    23%), because the patches change place. So map size alone can't be relied on.
  - No bias changes the leak. Only smaller texels do.
- **(c) The flat triangles, shaded with smooth normals, cause none of the errors.** I traced rays at sun heights of 5°, 10° and 20°. Fewer than 1 pixel in 10,000 was
  shaded by the triangles but lit on the exact ground. On bumpy ground it is 0.02%.

## The fixes compared

At the bend, sun at 10° (dark, leak, mean, visible), then the moving camera and thin casters.

| Fix | dark | leak | mean | visible | change per step | 0.15 m poles | memory, MB |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Today | 15.35 | 5.75 | 8.74 | 11.01 | 0 | 33% | 16 |
| One map of 8192 | 9.06 | 5.75 | 8.07 | 14.55 | 0 | 35% | 256 |
| Normal offset, 2 texels | 0.00 | 5.75 | 6.86 | 6.86 | 0 | 21% | 16 |
| One map, boxes clipped to the view, sides apart | 3.24 | 4.59 | 2.20 | 7.90 | 0.596 | 6% | 16 |
| 2 maps, draft 1's ends | 0.48 | 0.47 | 0.51 | 1.69 | 0.026 | 73% | 32 |
| 4 maps, draft 1's ends (draft 1's choice) | 0.10 | 0.05 | 0.29 | 0.94 | 0.019 | 90% | 64 |
| 4 maps, not held steady | 0.10 | 0.05 | 0.29 | 0.94 | 0.136 | 91% | 64 |
| 4 maps, clipped by groups of 64 triangles | 0.00 | 0.00 | 0.14 | 0.45 | 0.002 | 90% | 64 |
| 4 of 1024, draft 1's ends | 0.60 | 0.54 | 0.58 | 1.89 | 0.029 | 82% | 16 |
| **4 of 1024, even ratios** | **0.09** | **0.05** | **0.27** | **0.88** | **0.011** | **87%** | **16** |
| 4 of 1536, even ratios | 0.03 | 0.02 | 0.17 | 0.55 | 0.004 | 91% | 36 |
| 3 of 2048, even ratios | 0.02 | 0.00 | 0.18 | 0.60 | 0.010 | 84% | 64 |
| 4 of 2048, even ratios | 0.02 | 0.00 | 0.13 | 0.44 | 0.005 | 94% | 64 |

- **Even ratios:** each map ends at the same multiple of the distance where it starts. Here that is at 21, 76, 279 and 1024 m.
  Draft 1 mixed in 15% of even distances, and its first map had to reach 57 m.
- **Every row with several maps** is clipped by the objects' boxes, has two sides fitted apart, and is held steady unless it
  says otherwise. 3 maps take the memory of 4, because the texture has 2 × 2 parts.
- **Change per step:** the mean change of the sun's visibility, in %, at fixed places on the ground while the camera moves
  0.1 m. It should be 0.
- **0.15 m poles:** how dark their shadows on the ground are, where rays give 100%. Today's 33% is a wide grey smear, not a
  thin shadow. Poles outside the view keep their shadows: 92% with 4 of 1024.

What follows from it:

- **The distances at which the maps end affect quality more than the maps' resolution does.** At the bend, four maps of 1024 whose end distances grow by even ratios give the same quality as draft 1's four maps of 2048.
- **From above, one clipped map would do.** Towards the horizon it can't: the farthest ground in view decides the texel. Several
  maps are needed there.
- **Holding the maps steady matters.** The texel's size comes from a fixed list, the map's edges lie on whole texels counted
  from the world's origin, and the maps' ends are rounded. That costs almost no quality.
- **A normal offset alone does not fix the errors.** At the bend the offset removes the dark patches. But with the camera 30 m above the 2 km tile, 25% of the pixels stay wrongly dark with the sun at 10°, and 28% at 5°. The offset also never restores missing shadows.
- **Other sun heights with 4 of 1024** (dark, leak): 5°: 0.33, 0.13, where today has 22.78, 13.57. 20°: 0.02, 0.01, where
  today has 0.53, 0.59.
- **Accumulated frames** (16 samples, with poles): visible errors fall from 37.1% to 2.3% with a sun 0.53° wide, and from 14.9%
  to 1.3% with one 5° wide.

## What it costs

Medians of 33 frames in turns, on hardware. Two other agents used the machine, so differences under about 3 ms a frame mean
nothing. The times of the fit alone are steadier.

| Scene | Frame today, ms | Frame, 4 quarters, ms | Fit today, ms | Fit, 4 quarters, ms |
| --- | --- | --- | --- | --- |
| Tile, 340,800 triangles | 12.8 | 10.5 | 0.005 | 0.94 |
| Bumpy tile, 787,200 triangles | 17.3 | 18.5 | 0.005 | 1.7 |
| 10,000 boxes | 24.9 | 32.5 | 2.6 | 10.8 |
| 16 boxes, where the switch stays off | 6.9 | 8.5 | 0.010 | 0.037 |

- **WARP** (draft 1's times, not measured again): 213 ms to 238 on the tile, 538 to 787 for 10,000 boxes.
- **When a mesh is edited,** the renderer has to rebuild the triangle groups that it uses to find the nearest surface. The table gives the times:

  | Triangles | Groups as in draft 1 | In the mesh's own order | A whole frame after the edit: today, and in the mesh's order |
  | --- | --- | --- | --- |
  | 340,800 | 55 ms | 11 ms | 14 and 29 ms |
  | 2,665,476 | 451 ms | 88 ms | 41 and 131 ms |

  - Draft 1 sorted the triangles by place first. Without the sort, later fits take 0.9 ms in place of 0.6.
  - That is still the largest cost of this plan for somebody who drags a vertex of a terrain. Stage 1 lowers it (below).
- **Memory:** 16 MB, as today. The process makes only one such texture, however many documents are open.
  - Draft 1's 64 MB texture was made again, and all bundles of the prepass and the main pass encoded again, each time that a
    picture with the new fit followed one without it. Sheets, two documents drawn in turns, and a camera flying in all did that.
  - With quarters nothing is made or encoded again.
- **Many copies cost little:** with 100,000 trees as copies in 394 clumps the fit takes 0.8 ms (today 0.1), with 400,000 trees
  1.9 ms (today 0.4). The frames take as long as today.
- **Many objects cost the most:** the fit goes over 10,000 boxes for each map. The switch alone costs 5.6 ms there, even if it
  then stays off. Stages 1 and 3 are about that.
- **Accumulated frames with a wide sun** repeat the fit for each sample: 64 samples of 10,000 boxes would add about 0.5 s.

## The switch, and which pictures change

- **The rule:** take a texel of today's fit, and divide its width by the sine of the sun's height. That is how long it is on
  level ground. Use the new fit when that is longer than 6 pixels at the nearest surface in view, counted for a picture 1024
  pixels high.
- **Draft 1's rule** compared the texel's own width with 8 pixels. It ignored the sun's height, though low suns are the problem.

  | View, sun at 5° | Draft 1's value | New value | Today's visible errors | With 4 of 1024 |
  | --- | --- | --- | --- | --- |
  | 2 km tile, from 300 m | 6 (off) | 68 (on) | 11.6% | 2.1% |
  | 2 km tile, from 1000 m | 1.8 (off) | 20 (on) | 9.1% | 2.7% |
  | 500 m tile, from 100 m | 5.1 (off) | 58 (on) | 11.4% | 3.4% |
  | 500 m tile, from 300 m | 1.6 (off) | 18 (on) | 7.5% | 2.6% |

- **Why 6:** in 90 views (sun at 3° to 60°; tiles of 100 m to 1 km from near and far, a room, a box on a plane) the views it
  leaves alone have at most 1.2% visible errors today. Draft 1's rule left up to 22%.
- **Existing scenes stay below it.** The dump's reach 3.6 and those of the render tests that ran reach 5.8, except the ones
  under "Pressure test". The margin is small on purpose. A limit of 5 fails `test_rules_cast.cc`, and one of 3 changes 22 files
  of the dump.
- **What `forgedcc_render_dump` says,** 104 files compared:

  | Fix | Files that differ |
  | --- | --- |
  | Prototype with every switch off | 0 |
  | **4 quarters with the new switch** (hardware and WARP) | **0** |
  | 4 quarters always (hardware) | 26 |
  | Normal offset on today's map (draft 1's number) | 22 |

- **Users' own scenes can change.** A room on 40 m of ground gives 13 to 230, by the sun's height, so the switch comes on
  there. Today's picture has 0.3 to 6.8% visible errors in it, the new one at most 0.8%. The new picture is better, but it
  still differs from today's picture.
- **It doesn't come on in a room by itself with a high sun.** With a low sun, or a wall 10 cm from the camera, it does. That
  costs time and does no harm.
- **The renderer has to search triangles to find the nearest surface.** The bounding box of a room or a tile contains the camera, so the box gives no distance to the surface. A
  clump of copies is taken by its box, so a camera among copies always turns the switch on.
- **The flip** while a camera flies towards the ground: 0.2 to 1.6% of the pixels change by more than 5 of 255 with the sun at
  10° or more, and 3.4 to 5.5% at 5°. At most 0.25% change by more than 25. On a flight from 1500 m down to 5 m it flipped
  once (counted with draft 1's rule).

## The environment's shadows

- They use the same fit (`fitShadowAlong`), one map for each sample.
- They show no patches worth fixing: 0.09% dark with 32 samples, because each sample errs somewhere else. 0.74% leak.
- A clipped map helps a little (mean error 1.33 to 0.85) and would change 6 of the dump's files.
- **Recommendation:** leave them as they are. The prototype keeps a switch for them.

## Recommended fix, in stages

1. **Four maps in the quarters of today's map, where texels are coarse.** About 700 lines of source, in one pull request with stage 2.
   - `shadow.h`: the prototype's fit with boxes, two sides fitted apart, steady texels, 4 maps at even ratios, and the switch
     at 6 pixels on level ground. The prototype's other choices (groups, triangles, the offset, other counts) stay out.
   - The size of the texture doesn't change. One pass for each quarter.
   - For each point, the shadow lookup uses the first map that contains the point. A map contains a point only if the point lies within both the map's area and the map's depth range. Without that check the prototype shaded what lies
     below a near map's depths: 17 to 31% of a view from above a tower's roof turned dark.
   - Find the nearest surface cheaply, in this order:
     - First by the objects' boxes. If the texel is fine even there, no triangle is looked at. The prototype doesn't do this yet.
     - Then by groups of 64 triangles in the mesh's own order, kept with the mesh in `RenderCache`, and only for meshes whose
       box is nearer than what was found.
     - After an edit in place, only the groups with moved triangles need new boxes, if the edit says which they are.
   - Keep today's fit, which is cheap, for a frame that draws no map (`FrameSettings::picture` off).
   - The fit and the switch can go first as a commit of their own, with their tests, which need no GPU.
2. **A setting for it:** automatic (the switch), always, or never. An animation can then avoid the flip.
3. **Many objects.** Collect receivers and casters once for all maps and samples, and draw into a map only the groups of casters
   that touch it.
4. **Documents:** `docs/renderer/shadows.md`, `docs/rendering.md`, and the note on this limit in
   `docs/plans/2026-12-01-c2-offscreen-pbr.md`.

### Where it meets master

- Pull requests 123 (normal maps) and 127 (bump) changed `lighting.slang`, `mesh.slang`, `nodes.slang` and both
  `CMakeLists.txt`, but not `sunVisibility` or any file of the fit.
- I merged master (at 1ac2b12) into the prototype, and **the merged code compiles.** Its render dump is unchanged, both with the switch on and with it off.
  Only `docs/tasklist.md` and the UberTopo pin conflicted. The merge was built with this branch's pin, 379e96a, because
  master's, 5dad843, wasn't on this machine. Stage 1 should start from master.
- The recommended fix uses no normal in the lookup. If the offset is added later, it must use the mesh's own normal
  (`i.normal` in `mesh_interface.slang`), never the one bent by a normal map.

## How it is tested

- **Without a GPU:** every point of a receiver in view lies inside the map that the lookup picks, across and in depth; casters
  outside the view are within the map's depth; a camera step of 0.1 m keeps the texels in place; the switch stays off for the
  dump's worlds and goes on for a small copy of the tile, with the sun at 5° also from far above.
- **Against rays, on WARP and hardware:** the 500 m tile at the bend, and the tower from above its roof, with limits on dark
  and leak.
- **Unchanged:** the dump's 104 files, on both adapters.
- **What is drawn:** `test_rules_cast.cc` gets the passes of 4 maps, and a row for the switch: it encodes no bundle.
- **By hand:** `forgedcc_experiment_sun`. `FORGEDCC_SUN_FIT` turns the prototype's fit on for the dump and for every test.

## Pressure test

### What broke

| Claim of draft 1 | What is true | How bad | Change |
| --- | --- | --- | --- |
| 8 pixels separates scenes with patches from the others | With the sun at 5° or less, views with 7 to 22% visible errors stay below it | High: the reported marks stay | The sun's height is part of the rule, and the limit is 6 |
| The lookup is right | Points below a near map's depths counted as shaded: 17 to 31% of a view from above a tower | High: a new error that today doesn't have | A check of the depth, in the prototype already |
| 4 maps of 2048 are needed for the quality | 4 of 1024 at even ratios match them at the bend. From above they have up to three times the visible errors, still fewer than today | High, for the cost | Quarters of today's map |
| Draft 1's ends of the maps suit every scene | On a plane of 10 km a small box got a blurry blob: 8.0% visible errors, against 7.3% today. With even ratios 0.7% | Medium | Even ratios |
| The texture is made the first time that a picture needs it | It was made again at each change between the fits, with all bundles | Medium | No second size of texture |
| Under 1 ms on the CPU | Only from the second frame on. After an edit 55 ms for 340,800 triangles, 451 ms for 2.7 million | Medium: it is felt while editing | Groups without the sort, and boxes first |
| No existing picture changes | True for the dump. Rooms and small objects on a larger ground do change | Low: they get better | Said plainly |
| The normal offset clears the patches | The offset clears the patches at the bend only. With the camera 30 m above the tile, 25 to 28% of the pixels stay dark | Low | The plan does not recommend the offset by itself |

### What survived

- The pressure test confirmed **the cause** of the errors: it reproduced every row of the table of causes with the same numbers.
- **The improvement:** near a wall, on a plane up to 100 km wide, in a city as one mesh and as many, below towers 200 m high that
  stand 3 km behind the camera (sun at 2°, 3° and 5°), and behind a ridge that hides the sun. It also holds for fields
  of view from 1° to 166° and for pictures 256 to 4096 pixels high.
- **The picture's height** doesn't move the switch, by design.
- **Orthographic cameras** work: 45% dark today, 0.6% with the quarters. One clipped map does as well there.
- **Steady over long ways:** over 300 m of road and a whole turn, 0.03% mean change of the light a step. At most 0.5% of the
  places jump in one step. The maps' ends moved in 27 of 150 and 65 of 120 steps.
- **The borders between maps:** 1.7 to 2.6% of the pixels along a border differ by more than 0.25 between the two maps, on
  a tile with poles. In the city and at the ridge none do.
- A scene placed **10,000 km from the origin** gives the same picture as the scene placed at the origin.
- **Odd scenes** give the same picture as today and only finite numbers: no sun, a sun without shadows, nothing in view, an
  empty scene, boxes up to 10^18 m away. A world with numbers that aren't finite is refused before the fit.
- **With the new fit forced on,** 22 tests that draw a sun's shadow passed on hardware. They cover sheets, named views and hidden objects, the cut view,
  compared renders, scattering, copies, copies in the cut view, and copies left out of shadows. Three failed, for reasons that
  aren't errors in the picture:
  - `scene_shadows_off` counts one map where there are now four. Its pixels are right.
  - `cut_view_soft` allows 2 pixels to differ from a model made already cut, and 39 did, by 9 of 255 at most.
  - `render_copies_power_line` compares the maps' texels, and boxes around clumps give other depths than boxes around
    objects. 12 of 4638 pixels differ. **Its values reach 43, so the switch comes on there by itself and stage 1 has to change
    this test.**
- **The switch comes on by itself in three more tests,** `cut_view_rooms` (10.9) and `render_copies_match` and `_random`
  (9.3 and 10.5). They pass.

### What wasn't checked

- The original generated tile that the report came from. Everything ran on scenes made in code.
- Times on WARP, and any other graphics card.
- Bounced light together with the new fit. The two tests that ran drew few pictures with a sun's shadow: none in
  `accumulated`, 5 fits in `cut`.
- Normal maps together with several maps. The three relief tests that ran have no shadow from the sun.
- Pictures wider than 2048 pixels with `accumulate` above 1, because of a known error there.
- How much the boxes-first check and the new boxes after an edit save. Both are only described here.
- The rest of the test suite with the switch on. The tests above took 4 of the 6 minutes allowed.

## What was built
Stages 1 and 2 (2026-12-26). How it works is in [the renderer's shadows](../renderer/shadows.md#the-sun), and how to use it in
[lights and shadows](../rendering/lights.md#the-sun-on-wide-ground).
- **The fit** is `render/lights/sun_maps.h`, with `view_slice.h`, `triangle_groups.h` and `light_frame.h`. The passes and the lookup draw and read
  quarters of the same texture.
- The new **setting** `sunShadowSplit` takes the values "auto", "always" or "never". It is in the settings for scripts and a parameter of `render` in the headless mode
  and the MCP server. The result has `sunShadowMaps`: 0, 1 or 4.

### Measured
RTX 5050 Laptop, 900 × 900 pixels, the plan's tile of 2 km (`forgedcc_sun_times`).

| | One map | Split | The plan's prototype |
| --- | --- | --- | --- |
| Dark, leak at the bend, sun at 10° | 15.35, 5.75 | 0.09, 0.05 | 0.09, 0.05 |
| The same at 5° | 22.78, 13.57 | 0.33, 0.13 | 0.33, 0.13 |
| The same at 20° | 0.53, 0.59 | 0.02, 0.01 | 0.02, 0.01 |
| Dark from 60 m above, sun at 5° | 45.4 | 0.24 | |
| How dark the shadows of 0.15 m poles are, sun at 10° | 34% | 91% | 87% |
| Change per step of a moving camera | 0 | 0.011% | 0.011% |
| 10,000 trees as copies: dark, leak | 42.8, 35.9 | 0.33, 0.03 | |
| Fit, tile of 340,800 triangles | 0.001 ms | 0.22 ms | 0.94 ms |
| Fit, bumpy tile | 0.001 ms | 0.47 ms | 1.7 ms |
| Fit, 10,000 boxes | 2.7 ms | 11.2 ms | 10.8 ms |
| Fit, 16 boxes, not split | | 0.004 ms | 0.037 ms |
| After an edit that doesn't say what moved, 340,800 triangles | | 6.1 ms | 11 ms |
| After an edit that says it | | 0.04 ms | |
| Whole frame, tile | 10.7 ms | 11.1 ms | |
| Whole frame, 10,000 boxes | 20.8 ms | 30.8 ms | |

- **Unchanged pictures:** none of the dump's 104 files differ, on WARP and on hardware.
- **Mistakes planted on purpose,** each caught by a test and taken out again: the check in depth left out of the lookup, the sun's height left out of the switch,
  texels of any size, texels' edges not held, no margin for the samples' shifts, casters outside the view forgotten, an edit forgotten in the groups,
  each quarter clearing the whole map, and one set of maps for all samples of a wide sun.

### What the plan hadn't checked
- **The generated tile:** a tile of 2 km with a road, made by the example in UberTopo's `procedural-terrain.md`, with posts and a building beside
  it, sun at 5° and 10°, drawn through the headless mode. With one map the posts have no shadows, only a few grey smears across the road,
  and the hill's shadow ends in streaks. Split, each post has a thin, dark shadow, the hill's shadow has a clean edge, and the smears are gone.
  - One flaw remains. At 5° the shadow of the road's raised edge has a jagged end on the grass, and the shadow widens abruptly where two maps
    meet. The sun only grazes the ground there. With one map that shadow is missing.
- **Normal maps:** pebbles and brick with their normal maps on ground of 800 m, sun at 5°, 10° and 25°. The posts' shadows, missing with one map,
  are there and have the same edges as without the normal map. No marks were seen.

### What differs from the plan
- **An edit in a document makes all groups of the mesh again,** because no edit there says which triangles moved yet. The renderer uses it when a
  mesh says so (`RenderMesh::changedVertices` and `changedIndices`).
- **Slices are a little wider with accumulated samples,** whose pictures are shifted by less than a pixel. The plan didn't mention the shifts.
- **A sun with an angle** finds the slices once for all samples, not once for each. Stage 3 planned that.
- The lookup treats **a point that lies in none of the maps as lit.** The renderer makes no map for a slice that has no receiver.
- **Three tests that compare copies with an object for each** set the split now: `render_copies_power_line`, `render_copies_shadows` and
  `scene_generated_wires`, whose power line came to master later. The switch comes on there by itself, and a clump's box gives the four maps other sizes
  than objects' boxes do. So with one map they compare as strictly as before, and with the split only colors.
- **`scene_shadows_off`** needed no change: the switch stays off there.
- **Left for later:** blending where two maps meet would hide the step. It costs a second lookup near the borders, and wasn't planned.

## Stage 3: many objects

Branch `forgedcc/sun-shadows-many` (2026-12-26). **No picture changes:** the maps' matrices stay the same to the byte.

### Where the time goes
Medians in ms, RTX 5050 Laptop, 900 × 900 pixels, 10,000 boxes. One map, then split.

| Part of a frame | One map | Split |
| --- | --- | --- |
| Whole frame | 19.7 | 29.9 |
| Fit on the CPU | 2.4 | 8.9 |
| Encoding the maps' passes | 0.2 | 0.4 |
| Submitting | 2.6 | 2.9 |
| Waiting for the GPU | 6.8 | 10.1 |
| **16 samples of a sun 5° wide:** whole frame | 107 | 85 |
| Its fits after the first | 40 | 6.8 |

- **The fit goes through the world three times:** twice for the one map, once for the slices. Each time it looks up the mesh and works out the box in the
  world again. Once costs 0.6.
- **The one map's fit turns eight corners** of each box towards the sun: 0.5 for 10,000 boxes. The quarters add up the least and largest
  products instead: 0.07, with the same numbers for all 10,000.
- **Cutting boxes to the slices costs 2.1 for only 481 boxes.** Each of up to 72 cuts a box copies a polygon of 400 bytes, mostly to cut nothing off.
- **A wide sun with one map** collects everything again for each sample. That is the slowest case, and the environment's shadows do the same.
- **Copies** are fast already: 99,856 in 393 clumps take 0.1 with one map and 0.5 split.

### What is built
1. **Boxes are collected once a frame** (`lights/fit_boxes.h`), relative to the camera's origin, with whether each casts, is a clump and is in view.
   The one map, the slices, the quarters and every sample of a wide sun or of the environment read that list. It is made again in each frame,
   so no edit can leave it out of date. A frame that needs no fit doesn't make it.
2. The fit of the single map and the fit of the four quarters **rotate boxes with the same method.** Rounding never changes the order of two numbers, so the least sum equals the sum of the least products, bit for bit.
3. **`ViewSlice::cut` no longer copies the points when the cut removes nothing.** The points and their order stay the same.
4. The fit now tests **whether a box lies entirely in view** only once, and the search for the farthest surface reuses the result.

| Expected | Now | After |
| --- | --- | --- |
| Fit, one map | 2.7 | 1.2 |
| Fit, split | 11.3 | 3.5 |
| Whole frame, split | 30 | 22 |
| Wide sun, one map: the fits after the first | 40 | 3 |
| Wide sun, split: the same | 6.8 | 6.5 |

### What is not built
- **Drawing into a map only the groups that touch it: it is there already.** `drawCasts` asks `boundsInView` for each group with the quarter's own matrix.
  Of 10,000 boxes the four maps draw 11,888 casters together, where one map draws 9,904.
- **Leaving out single casters of a group that touches a map: tried, no gain.** 11,888 casters become 9,809, but the bundles are then replaced by single draws.
  Encoding takes 0.7 more, submitting 0.3 less, and the wait for the GPU didn't get shorter beyond the noise. With 99,856 copies of a mesh
  of 960 triangles, where 556 clumps become 153, it didn't either.
- **Keeping the list between frames.** It would save about 1 and would need to know of every edit, move and hidden object.
- **Taking the boxes from `RenderCache`,** which works them out too. It would save 0.5 and tie the fit to the GPU's cache.
- This stage does not reduce **the extra 3.3 that the GPU takes**, which comes from drawing four passes in place of one.

### Pressure test of stage 3
By a fresh agent, before anything was built. The agent wrote its own prototype of the design and compared about 63,000 of the prototype's fits with today's code, byte by
byte. The inputs included boxes 10^7 and 10^18 m away, flat boxes, zeros of both signs and a sun along the axes. **No fit differed.**

- **Survived:** the least and largest sums (40 million boxes), the cut that returns early, asking once whether a box is all in view, that nothing changes the world or
  the camera between the first fit and the last sample, that no other code uses the fits, and that groups are already left out by each quarter's matrix.
- **Broke, and what changed:**
  - *The bounds of all receivers can be worked out from the relative boxes.* In 226 of 400 worlds they had other last bits. They are now added up from the
    world's boxes while collecting.
  - *One "in view" is enough.* The slices are 1/128 wider than the picture. A box 3 cm beside the picture made the one map's texel 2.3 times as large.
    So the list holds the one map's answer, and the slices ask for theirs. That box is now a test.
  - *The sun's fit makes the list.* With the sun off and the environment's shadows on, it returns early, and the samples would read an empty or old list. So the
    renderer makes the list for either, as a local of the frame. Nothing is left of it when the frame ends or fails.
  - *3.5 ms for the split fit* looked too good. The prototype took 6.2, and 5.3 at best.
- The agent ran none of its checks on the GPU.

### Results of stage 3
Medians in ms, RTX 5050 Laptop, old and new program in turns. Whole frames vary by several ms from one run to the next, because other programs ran too.

| | Before | After |
| --- | --- | --- |
| Fit, 10,000 boxes: one map, split | 2.7, 12.2 | 1.1, 5.1 |
| Fit, 99,856 copies: one map, split | 0.10, 0.46 | 0.05, 0.23 |
| Fit, tile and bumpy tile, split | 0.20, 0.46 | 0.17, 0.42 |
| Whole frame, 10,000 boxes: one map, split | 25.2, 32.2 | 21.3, 25.1 |
| Whole frame, split: 10,000 copies, 99,856 copies, tile | 8.5, 11.0, 11.6 | 8.0, 10.9, 10.9 |
| 16 samples of a sun 5° wide, 10,000 boxes: one map, split | 107, 91 | 70, 91 |
| The same, split: 10,000 copies, 99,856 copies, tile | 15.5, 25.5, 18.0 | 14.8, 25.2, 16.0 |

- I expected the split fit to take 3.5, but **it takes 5.1.** I did not measure again where the extra time goes.
- **A wide sun that is split gains nothing with 10,000 boxes:** its slices were found once for all samples already.
- **The environment's shadows** read the same list. Their time wasn't measured.
- **Unchanged pictures:** the dump's 104 files are the same to the byte on WARP and on hardware. So are 296 files of the sun tests' worlds:
  pictures, maps and matrices with the split at "auto" and "always", with samples of a wide sun, and after a move and an edit. `render_sun_same` compares about 4,500 fits with a plain copy of the old code.
- **Mistakes planted on purpose,** each caught by a test and taken out again: a group left out of a quarter, the list kept from an earlier frame, no list when
  only the environment casts, casters outside the view left out, one "in view" for both uses, and a cut that asks only a polygon's first point.

## Left out

- Marks from flat triangles near the terminator: not found here.
- Point lights' cubes, which have their own bias.
- Keeping a map between frames when nothing moved.
- Shadow edges of a fixed softness. Each map blurs over its own texels, so far edges are softer than near ones.
- **Found on the way:** with `accumulate` above 1 and `outputs.display` off, `outputs.hdr` holds only one sample's share.
  The experiment asks for `display` to get around it. It needs a look of its own.

## Decisions of the owner

Both were approved as recommended on 2026-12-26: pictures may change by themselves, and the map stays at 16 MB.

1. **May pictures of existing scenes change where the ground is large?** Recommended: yes.
   - *Yes:* a room or a small object on a large ground gets sharper, truer shadows without being asked. Those pictures no longer
     match older ones exactly. It costs a few milliseconds and no memory. Stage 2 adds a way to turn it off.
   - *No, only when asked:* the renderer would change no picture by itself, so the marks on the tile would stay until somebody finds the setting.
2. **Stay with today's 16 MB, or spend 64 MB for finer shadows?** Recommended: stay with 16 MB.
   - *16 MB:* nearly all of the marks go. Thin shadows, such as those of poles, are 87% as dark as they should be.
   - *64 MB:* half as many small errors, and thin shadows at 94%. It needs a second texture beside today's, or existing pictures
     change, so a process that has once drawn such a view holds 80 MB. This can still be added later.
   - *Speed:* no difference was measured between the two.
