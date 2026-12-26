# Sun shadows on large objects

- **Status:** draft 1, not pressure-tested.
- **Branch:** `forgedcc/sun-shadows-prototype` has a prototype with every fix behind a switch that is off, and the
  experiment, `forgedcc_experiment_sun` (`tests/render/sun/`, run by hand). Nothing is merged. Nobody has added this plan to
  `docs/tasklist.md` or `docs/index.md` yet.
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
- **Recommended fix:** up to four maps by distance from the camera, each fitted to what the camera sees, used only where
  today's texels are coarse. Every picture of `forgedcc_render_dump` then stays the same to the byte.
- **Result on the tile, sun at 10°, at the bend:** wrongly dark pixels fall from 15.4% to 0.1%, wrongly lit ones from 5.8% to
  0.05%.
- **Cost:** 48 MB more memory on the graphics card, under 1 ms on the CPU for the tile, and up to four times as much shadow
  drawing.

## How it was measured

- **Scene, made in code:** smooth hills with a curved road strip, as one object of 340,800 triangles, 2 km wide. Also a bumpy
  one (787,200 triangles), and the middle 500 m cut out of the same triangles (25,200).
- **The original wasn't used.** Its generator reached master while this ran. The scene in code already showed the same
  regular row of patches along the lanes, and here the exact height of the ground is known.
- **Views:** at a bend, 4 m above the road and looking to the horizon; from 60 m above; and all of the tile.
- **Truth:** rays through the triangles, and also marched over the exact height field.
- **Numbers in the tables,** in % of the pixels of ground that faces the sun:
  - *dark*: lit by the rays, but dark in the picture. *Leak*: the reverse. Both leave out 3 pixels around true edges.
  - *mean*: the average error of the sun's visibility.
  - *visible*: pixels whose color is off by more than 5 of 255.
- **Machine:** RTX 5050 Laptop, 900 × 900 pixels.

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

- **(b) The bias: all of the dark patches.**
  - The rasterizer takes the bias from the slope of the triangle it draws into the map.
  - The filter reads up to 2 texels to each side, almost 3 m here. There it finds a neighbour that faces the sun more, such as
    the other lane or the shoulder. That neighbour has a small bias.
  - The receiver faces the sun less and needed a larger one, so it counts as shaded.
  - The experiment reads the drawn map and gives each wrongly dark pixel a reason. On the 2 km tile 96 to 100% of them are this
    one. On the 500 m tile it is 79%, and 21% are real relief that one texel merges.
  - No pixel was dark because of its own triangle's bias.
- **(a) The texel size: how deep and wide the patches are, and all of the missing shadows.**
  - The error grows with the texel, so larger maps shrink the patches. At 5° a map of 4096 is worse than 2048 (40% dark against
    23%), because the patches change place. So map size alone can't be relied on.
  - No bias changes the leak. Only smaller texels do.
- **(c) Flat triangles with smooth normals: nothing.** The rays find no pixel in 10,000 that the triangles shade and the exact
  ground doesn't, at 5°, 10° and 20°. On bumpy ground it is 0.02%.

## The fixes compared

At the bend, sun at 10° (dark, leak, mean, visible), then the moving camera and thin casters. All maps are 2048 unless noted.

| Fix | dark | leak | mean | visible | change per step | 0.15 m poles |
| --- | --- | --- | --- | --- | --- | --- |
| Today | 15.35 | 5.75 | 8.74 | 11.01 | 0 | 33% |
| One map of 8192 | 9.06 | 5.75 | 8.07 | 14.55 | 0 | 35% |
| Normal offset, 2 texels | 0.00 | 5.75 | 6.86 | 6.86 | 0 | 21% |
| One map, two sides fitted apart | 3.51 | 5.75 | 6.59 | 7.23 | 0.001 | 29% |
| One map, boxes clipped to the view, sides apart | 3.24 | 4.59 | 2.20 | 7.90 | 0.596 | 6% |
| One map, triangles clipped, sides apart | 3.00 | 3.59 | 1.92 | 6.58 | 0.515 | 3% |
| 2 maps by distance | 0.48 | 0.47 | 0.51 | 1.69 | 0.026 | 73% |
| 3 maps | 0.17 | 0.14 | 0.34 | 1.12 | 0.020 | 83% |
| **4 maps** | **0.10** | **0.05** | **0.29** | **0.94** | **0.019** | **90%** |
| 4 maps + offset of 1 texel | 0.00 | 0.33 | 0.38 | 0.95 | 0.021 | 90% |
| 4 maps of 1024 | 0.60 | 0.54 | 0.58 | 1.89 | 0.029 | 82% |
| 4 maps, not held steady | 0.10 | 0.05 | 0.29 | 0.94 | 0.136 | 91% |
| 4 maps, clipped by groups of 64 triangles | 0.00 | 0.00 | 0.14 | 0.45 | 0.002 | 90% |

- **"2 maps", "3 maps" and "4 maps"** are clipped by the objects' boxes, have two sides fitted apart, and are held steady.
- **Change per step:** the mean change of the sun's visibility, in %, at fixed places on the ground while the camera moves
  0.1 m. It should be 0.
- **0.15 m poles:** how dark their shadows on the ground are, where rays give 100%. Today's 33% is a wide grey smear, not a
  thin shadow. Poles outside the view keep their shadows: 90% with 4 maps.

What follows from it:

- **From above, one clipped map would do** (0.07% dark). Towards the horizon it can't: the farthest ground in view decides the
  texel, 0.42 m. Several maps are needed there.
- **Holding the maps steady matters.** The texel's size comes from a fixed list, the map's edges lie on whole texels counted
  from the world's origin, and the maps' ends are rounded. That costs almost no quality.
- **The normal offset is the cheapest cure for the patches,** but it can't bring the missing shadows back, and with 4 maps it
  trades 0.1% dark for 0.3% leak.
- **Other sun heights with 4 maps** (dark, leak): 5°: 0.26, 0.09, where today has 22.78, 13.57. 20°: 0.01, 0.00, where today
  has 0.53, 0.59.
- **Accumulated frames** (16 samples, a sun 0.53° wide, with poles): visible errors fall from 37.1% to 2.6%, and with a sun
  5° wide from 14.9% to 1.3%. Each sample's own fit works with several maps.

## What it costs

Medians of 39 frames on hardware and 9 on WARP, the modes taking turns. Other programs used 44 to 93% of the processor, so
differences under about 3 ms on hardware and 20% on WARP mean nothing.

| Scene | | Hardware, ms | WARP, ms | Fit on the CPU, ms |
| --- | --- | --- | --- | --- |
| Tile | today | 22.2 | 213 | 0.004 |
| | 4 maps | 22.9 | 238 | 0.67 |
| | 4 maps, by groups | 29.0 | 244 | 8.5 |
| Bumpy tile | today | 18.5 | 287 | 0.004 |
| | 4 maps | 24.8 | 504 | 1.2 |
| 10,000 boxes | today | 23.5 | 538 | 2.3 |
| | 4 maps | 38.3 | 787 | 11.9 |
| 16 boxes | today | 7.5 | 88 | 0.009 |
| | 4 maps | 8.5 | 119 | 0.16 |

- The camera moves in these frames. Frames where nothing moves take about as long, because the map is drawn each frame today
  as well. On the bumpy tile they showed no difference on hardware (21.8 today, 20.1 with 4 maps), so its 6 ms are mostly noise.
- **Memory:** today 16 MB. 4 maps of 2048: 64 MB. 4 of 1024: 16 MB. One map of 8192: 256 MB.
- **Many objects cost the most:** the fit goes over 10,000 boxes for each map, and every map draws every caster. Stage 3 is
  about that.
- **Clipping by groups or triangles** gives the best picture, but takes 5 to 23 ms a frame on the CPU. It isn't recommended
  now.
- **Accumulated frames with a wide sun** repeat the fit for each sample: 64 samples of 10,000 boxes would add about 0.6 s.
  The list of receivers can be made once for all samples.

## Which existing pictures change

`forgedcc_render_dump` writes 104 files. Compared on hardware, with each fix forced on:

| Fix | Files that differ |
| --- | --- |
| Prototype with every switch off (also on WARP) | 0 |
| **4 maps only where today's texels are coarse** (also on WARP) | **0** |
| Normal offset on today's map | 22 |
| Two sides fitted apart | 26 |
| One clipped map | 26 |
| 3 or 4 maps always | 42 differ or are missing: the dump stops at the larger map. Expect every picture with a sun shadow |
| A clipped map for the environment's shadows | 6 |

- **The switch:** use the new fit when a texel of today's fit is wider than 8 pixels at the nearest surface in view, counted
  for a picture 1024 pixels high.
  - The dump's scenes reach 3.1, and the 38 permanent render tests that ran with the switch on (hardware only) reach 4.9.
  - The tile has 216 at the bend and 31 from 60 m above. The 500 m tile, worked out from its texel, has about 58 at the bend.
  - The nearest surface must be found by triangles. The box around a room or a tile contains the camera and says nothing: by
    boxes the dump's scene would count 178 in place of 3.1.
- **Where the switch leaves today's fit:** with all of the tile in view the value is 0.8. Today's errors stay there: 0.06% dark
  at 10°, but 3.8% at 5°.
- **The switch can flip** while a camera flies towards the ground. Shadow edges then get sharper from one frame to the next.
  This wasn't measured.

## The environment's shadows

- They use the same fit (`fitShadowAlong`), one map for each sample.
- They show no patches worth fixing: 0.09% dark with 32 samples, because each sample errs somewhere else. 0.74% leak.
- A clipped map helps a little (mean error 1.33 to 0.85) and would change 6 of the dump's files.
- **Recommendation:** leave them as they are. The prototype keeps a switch for them.

## Recommended fix, in stages

1. **Several maps where texels are coarse.**
   - `shadow.h`: the prototype's fit with boxes, two sides fitted apart, steady texels, 4 maps, and the switch at 8 pixels.
   - One texture with 2 × 2 parts of 2048, made the first time that a picture needs it. One pass for each part.
   - Test the switch first with the distance to the objects' boxes. If a texel is fine even there, no triangle is looked at, so
     small scenes don't pay for it.
   - Keep the groups of 64 triangles, which find the nearest surface, with the mesh in `RenderCache`. The prototype has them in
     a static list.
2. **A setting for it:** automatic (the switch), always, or never. An animation can then avoid the flip.
3. **Many objects.** Collect receivers and casters once for all maps and samples, and draw into a map only the groups of casters
   that touch it.
4. **Documents:** `docs/renderer/shadows.md`, `docs/rendering.md`, and the note on this limit in
   `docs/plans/2026-12-01-c2-offscreen-pbr.md`.

### Where it meets the normal maps

- Pull request 123 is merged and changed `lighting.slang` near `sunVisibility`, but not that function. Git merges the
  prototype's shaders with master as of 1ac2b12 without a conflict. That merge wasn't compiled or run.
- The recommended fix uses no normal in the lookup. If the offset is added later, it must use the mesh's own normal
  (`i.normal` in `mesh_interface.slang`), never the one bent by a normal map.

## How it is tested

- **Without a GPU:** every point of a receiver in view lies inside the map for its distance; casters outside the view are
  within the map's depth; a camera step of 0.1 m keeps the texels in place; the switch stays off for the dump's worlds and goes
  on for a small copy of the tile.
- **Against rays, on WARP and hardware:** the 500 m tile at the bend, with limits on dark and leak.
- **Unchanged:** the dump's 104 files, on both adapters.
- **What is drawn:** `test_rules_cast.cc` gets the passes of 4 maps.
- **By hand:** `forgedcc_experiment_sun`.

## For the pressure test

These claims carry the plan and should be attacked first:

- 8 pixels separates existing scenes from ones with patches. Try a house interior with the camera near a wall, and a picture
  with another height or an orthographic camera.
- Boxes are tight enough. Try one object that fills the view with the camera inside it, tall buildings, and a sun below 5°.
- Steady texels stay steady over a long flight and a large turn. Only 24 steps along one road were tried.
- The seams between maps don't show. None was seen in the pictures, but nothing measures them.

## Left out

- Marks from flat triangles near the terminator: not found here.
- Point lights' cubes, which have their own bias.
- Keeping a map between frames when nothing moved.
- Orthographic cameras, sheets of several views, and the cut view weren't tried with several maps.
- Shadow edges of a fixed softness. Each map blurs over its own texels, so far edges are softer than near ones.
- **Found on the way:** with `accumulate` above 1 and `outputs.display` off, `outputs.hdr` holds only one sample's share.
  The experiment asks for `display` to get around it. It needs a look of its own.

## Decisions for the owner

1. **Only where texels are coarse, or always?** Recommended: only where they are coarse. No existing picture changes. Always
   would also fix the far view at 5°, but changes every picture with a sun shadow.
2. **4 maps of 2048, 3 of them, or 4 of 1024?** Recommended: 4 of 2048 (64 MB). 4 of 1024 needs no more memory than today and
   still removes most of the errors, with thin shadows weaker (82% against 90%).
3. **Add the normal offset?** Recommended: no. 4 maps leave 0.1 to 0.3% dark without it. If those are ever seen, an offset of
   1 texel removes them.
4. **Accept the flip while a camera flies in?** Recommended: yes, with the setting of stage 2 for animations.
5. **Change the environment's shadows too?** Recommended: no.
