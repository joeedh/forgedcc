# Debugging: The renderer, the cut view and bounced light

Part of the [debugging guide](../debugging.md), which says how an entry is written.

### A depth output is off by up to 5e-5 relative, on WARP and hardware alike
- **Symptom:** C2's prepass test found linear depth 2–4e-4 above the ray-traced value on some faces, the same
  on WARP and the RTX 5050, though the shader computes it in float from positions near the camera.
- **Cause:** not precision. D3D12 rasterizers snap vertex positions to 1/256 pixel, which moves a triangle by up
  to about 1/512 pixel. Any attribute at a pixel's centre is exact only for the moved triangle, so where the
  depth changes 0.1 a pixel (a face seen nearly edge-on), it is off by about 2e-4.
- **Fix:** the test allows a shift of 1/256 pixel along the gradient, traced in C++
  (`tests/render/test_renderer.cc`, `testPrepass`).
- **How to spot it next time:** divide the error by the attribute's gradient in pixels. A shift of 0.002 pixel
  or less, the same on every adapter, is snapping; 0.5 is a pixel-centre convention; anything else is a bug.

### A background pixel fails once MSAA is on, though one sample passed
- **Symptom:** with 4 samples, C2's `render_main` and `render_ibl_image` found a few "background" pixels off by
  up to 0.15, all on one row along the plane's far edge. Interior face pixels were fine, and so was the image
  with 1 sample.
- **Cause:** the tests. They checked that face pixels were away from edges (`interior`), but took every pixel
  whose centre ray missed everything as background. The plane's far edge passed within 0.005 pixel of that row's
  centres. With one sample, the centre decided the pixel, so the test agreed by luck. With four, the pixel is
  rightly a blend.
- **Fix:** background pixels go through `interior` too (C2 step 7).
- **How to spot it next time:** find where the failing pixel's neighbours change in the 1-sample image. Pixels on
  one row or column at a silhouette are an edge that the test didn't exclude. Solve for the edge's row
  analytically before suspecting the rasterizer.

### A generated program fails with "'@interpolate' can only be used with '@location'"
- **Symptom:** C4 N4's compiled networks all fell back to the fixed material; the frame's problem read "WGSL
  errors: line 80: '@interpolate' can only be used with '@location'". N2's hand-written program, which reads
  `VertexOut`'s fields inside `mainFragment`, compiled.
- **Cause:** the generated code passed `VertexOut i` to a function in `nodes.slang`. Slang's WGSL then declares
  `VertexOut` as an ordinary struct for that parameter, and keeps `@interpolate(flat)` on its `nointerpolation`
  field (`slot`) without a `@location`, which Dawn's WGSL reader refuses.
- **Fix:** pass the fields a function needs (`principled(i.position, i.normal, …)`), never the entry point's
  input struct (`render/shaders/nodes.slang`).
- **How to spot it next time:** an `@interpolate` error in a program's problem. Keep `VertexOut` inside entry
  points.
- **Again in renderer stage 3a (2026-12-18):** the plan's `litAt(VertexOut i)` hit the same error in every program.
  `litAt` takes `FragmentIn` (`mesh_interface.slang`), a struct with the same fields and no semantics, and each entry
  point copies `VertexOut` into one.

### AO is darker than it should be on an open plane
- **Symptom:** renderer stage 3a's `ao_plane`: a flat plane, where AO must be 1, came out at 0.88 at worst in
  perspective, and less so orthographic. Each fix below took a piece off; none alone was enough.
- **Causes, in the order found:**
  - A sample's screen position snaps to a texel, so its depth belongs to a point slightly off the slice. On a plane
    seen at a slant, that point is above or below the slice's line and reads as a horizon. Fix: move each sample's
    position back along the tangent plane into the slice before using it (`ao.slang`).
  - The first pass clamped each texel to [0, 1], so noise above 1 was cut and the blur's mean fell. Fix: clamp after
    the blur.
  - At the picture's border the blur's 4×4 window was cut short, and the texels left were all on one side. Fix: shift
    the window inside the texture.
  - The blur dropped texels by a fixed depth difference, which on a grazing plane dropped most neighbours. Fix: compare
    each texel with the depth the centre's slope predicts (`gentlerStep`, `ao_blur.slang`).
  - Slices spaced evenly on the screen are not spaced evenly around the view direction in perspective. Fix: space
    them around V and project each slice's direction to the screen.
- **What is left:** texels within 8 of the picture's edge, many of whose samples fall off the screen, are up to
  0.023 dark; the test records them and checks the rest (0.0003 at worst).
- **How to spot it next time:** print the half-size AO (`FrameOutputs::ao`, `OutputSet::ao`) as a grid of numbers.
  Then check whether the error covers the whole plane, only the border, or only the parts seen at a grazing angle.


### A new pipeline fails with "Entry point "X" doesn't exist in the shader module"
- **Symptom:** every frame fails with "a pipeline failed: validation error: Entry point ""meshFaceVertex"" doesn't
  exist in the shader module [ShaderModule "mesh"]", although the entry point is in the `.slang` file (stage 3b).
- **Cause:** `gpu::compileForLayout` compiles only the entry points it is given, and the module's WGSL holds only
  those. A new entry point in an existing file has to be added to that list, in `Renderer::init` or the pass's own
  init (`initLines`).
- **How to spot it next time:** the entry point named in the error is missing from the list beside the module's
  name in the `compileForLayout` call.

### compareRenders reports changes after an edit that keeps the surface (another triangulation)
- **Symptom:** an edit that only triangulates a face again, such as a vertex in the middle of an edge, gives
  `same` false (stage 3c). It reports tens to hundreds of pixels, mostly on faces seen at an angle, and more at
  small sizes.
- **Cause:** the depth moves by a fraction of a pixel's footprint, up to 1/76 along the view in stage 3c's nine
  views. That follows the pixel's size, not the depth, so a tolerance relative to the depth (the plan's 1e-5) can't
  hold. A few pixels on an edge also flip to the neighbouring face, because the edge's new vertex is snapped to
  another place.
- **Fix:** compare the move along the surface's normal in footprints, which stays under 1/346. Forgive a face flip
  whose depth agrees and whose faces neighbour each other. See `host/render/compare.cc`.
- **How to spot it next time:** `forgedcc_scene_tests compare_tolerance` prints the table. If a change on an
  unedited face goes with a depth change of a small fraction of a footprint, it is the triangulation, not the edit.

### A shadow test calls lit points wrong where nothing is wrong
- **Symptom:** `cube_*` (`tests/render/test_cubes.cc`, stage 4b) reports points "deep in light" with a visibility of
  0.6 to 0.9. They are either inside another solid or a few centimetres from the light.
- **Cause, inside a solid:** the deep test casts rays from a grid of points around the pixel. A ray that starts inside
  a box meets only its back faces, which a front-face test doesn't see, so the point looked lit. A 7 × 7 grid also
  stepped over a sliver of 0.175 mm between two parts.
- **Cause, near the light:** the visibility is read back through Reinhard, x / (1 + x), in half floats. Where x is in
  the hundreds, 1 − x / (1 + x) is a few ulps, and its inverse can't tell 1 from 0.8.
- **Fix:** 13 × 13 points, each kept only if nothing lies between it and the pixel's point (a two-sided segment test),
  and pixels whose unshadowed Reinhard is over 0.95 counted as "too bright to judge" instead.
- **How to spot it next time:** print the world positions of the points that the test reports as wrong. If a point is inside a part, or its
  visibility stays the same at every bias, the test is at fault and the renderer isn't.

### An accumulated edge misses 0.03 at one pixel with 64 samples
- **Symptom:** the first version of `render_samples` (`tests/render/test_samples.cc`, stage 5) asked every pixel along
  a slanted edge to be within 0.03 of its true coverage at 64 samples. The worst pixel was off by 0.0755.
- **Cause:** the sequence, not the code. The error of a pixel comes from how unevenly the R2 points cover one half-plane
  (their discrepancy), which falls only at about N^-3/4. Over all edge angles and offsets some pixel reaches about 0.075 at 64 samples, with R2 and
  with Halton (2, 3) alike; the mean along the edge is 0.028 to 0.030.
- **Fix:** the tests judge the mean along the edge (at most 0.03) and the worst pixel (at most 0.08), and check that
  both fall from 16 to 64 to 256 samples.
- **How to spot it next time:** before blaming the shift or the averaging, compute the same coverage on the CPU from the
  sequence alone. If the CPU gives the same worst pixel, the limit is wrong.

### `area_light` finds the diffuse light 8% off at grazing angles on a smooth floor, and only there
- **Symptom:** while stage 6b's test was written, the diffuse light was 8% too low at 3 of 680 points, all at roughness 0.05
  and NoV near 0.2, where the light's mirror image covers the pixel. Everywhere else it was within 5%.
- **Cause:** the test, not the shader. The test gets the diffuse light by reading two pictures as half floats, one with a
  white floor and one with a black floor, and subtracting them. Under a bright highlight (30) a half float's step is 0.016, and the diffuse light there is 0.2.
- **Fix:** the test allows one step of the larger value (`test_area.cc`).
- **How to spot it next time:** check whether errors appear only where the test subtracts a large value. Compare the error with the half float's
  step, value / 1024.

### Shadows from the environment leave light under a block's walls, on a wide floor only
- **Symptom:** while stage 7 was written, `sky_even` passed with a floor of 8 m and failed with one of 40 m: points at the
  foot of the block's walls were up to 0.41 of the open floor's light off, however many samples there were.
- **Cause:** the shadow map was too coarse for the wide floor. The shadow method itself was correct. A map of 1,024 texels over 40 m has texels 4 to 6 cm wide, and the bias
  grows with them, so the foot of a wall counts as lit.
- **Fix:** the map has 2,048 texels a side, as the sun's (`FrameSettings::environmentShadowSize`).
- **How to spot it next time:** adding samples doesn't make the error smaller. Draw the same view with a map twice as large and see
  whether it does.

### A thin bright line in the corner between two walls, with shadows from the environment
- **Symptom:** where two walls meet, or beside a window, a line one pixel wide is as bright as if nothing blocked the light. The line shows
  with 64 samples and is nearly gone with 512. A larger shadow map doesn't change it, and some views don't show it.
- **Cause:** two sequences in step. After 4 samples the pixel's shift (R2) is back at nearly the same x, 0.02 away. The turn of the
  sample's direction came from Halton's base 2, which also repeats its quarter every 4 samples. So each quarter of the sky was seen by one
  strip of the pixel only. In a corner's pixel, the directions that one wall blocks fell on the other wall, which faces away from them, so
  nothing was taken off. Each sequence alone is good, and tests of either one pass.
- **Fix:** the turn uses base 3 and the height base 2 (`environment_points.cc`). Edge pixels that are clearly wrong at 64 samples, in five views of
  an L-shaped house: 185, 55, 425, 475 and 122 before, and 24, 16, 123, 15 and 109 after. The fix barely changed the RMS error
  over the whole picture (out of 765) in four of the views. In the fifth view at 64 samples, that error is 9.9 instead
  of 6.2. At 256 samples, all five views have errors from 0.6 to 2.5, both before and after the fix.
- **Not changed:** the soft shadows of lamps and of a wide sun use the same points, some with x in base 2. They could show the same line.
- **How to spot it next time:** check whether only pixels that show two surfaces are wrong, and whether adding samples fixes them. Test two sequences
  together: half of the pixel against half of the directions (`testDirectionsAcrossPixel` in `test_samples.cc`).

### An object with a negative scale is drawn inside out, almost black
- **Symptom:** a mirrored object shows its far sides instead of its near ones, and `backFaces` "marked" marks a closed solid.
- **Cause:** a matrix with a negative determinant turns every triangle round, and the pipelines cull by which way they go.
- **Fix:** the cache draws such an object with a second index buffer, each triangle the other way round
  (`RenderCache::syncTurned`). The shadow maps draw both sides and never needed it.
- **How to spot it next time:** the test `render_mirrored` compares every output with a mesh made already mirrored. Code
  that makes a mesh winds it for the mesh's own frame and leaves mirroring to the renderer.

### A cut shows an object's old shape after it was hidden, edited and shown again
- **Symptom:** the cut face has the area and outline from before the edit, although the picture without a cut is right. It takes
  this order: a render with the cut, the object hidden, a render without the cut, the edit, the object shown, the cut again.
- **Cause:** the extractor forgot a mesh that no object used, and numbered its versions from 1 again when it came back. The cut
  view finds closed parts by mesh and version, and lets go of unused ones only in renders with a cut.
- **Fix:** one count of versions for all of an extractor's meshes, so none is given twice.
- **How to spot it next time:** a cache keyed by an id and a version returns stale data if the same pair is ever used
  again. Look for a count that lives in something that can be dropped. `cut_view_hidden_edit` checks this one.

### A cut fails with "two meshes have the id 9223372036854775809", and the next one gives area 0
- **Symptom:** a render with a cut fails when several objects share one complex, such as linked duplicates. The same cut again
  gives area 0 for them, without a warning, also when all but one are hidden.
- **Cause:** objects that the plane cuts alike share a cut mesh. `SceneCut::apply` moved it from the kept meshes into the world once for each
  object, so the second move took an emptied mesh, and `restore` put that one back last.
- **Fix:** each mesh is lent once a frame (`host/render/cut.cc`).
- **How to spot it next time:** check the id in the error. The cut made the mesh if the id has its top bit set (9223372036854775808 and up). Where data is
  moved out and put back, ask what happens when two users name the same item. `cut_view_linked` checks this one.

### A material's own vertex shader: "'@location(0)' appears multiple times", or UVs from the wrong set
- **Symptom:** Dawn refuses the WGSL of a generated program with "'@location(0)' appears multiple times". With that fixed, a
  program with two UV sets draws, without any error, the second set where it asks for the first, and 0, 0 for the second.
- **Cause:** two of Slang's rules.
  - A struct with semantics (`VertexIn`, `VertexOut`) that no entry point of the module takes gets location 0 for every field.
    The vertex shader used them as locals to call `transformVertex`.
  - A number at the end of a semantic is added to the location, even to one written out: `[[vk::location(5)]] ... : UV1`
    is at 6.
- **Fix:** the program calls `placeVertex`, which takes and returns no semantics (`mesh_interface.slang`), and its semantics end
  in letters, `UV_A` on (`programs.cc`, `withEntryPoints`).
- **How to spot it next time:** `network_nodes_uv` reads up to four sets at once and compares each. A test that uses only one set (or two equal sets) still
  passes when the second fault is present.

### An accumulated frame's scattering is a few percent short near shadow edges, and more samples don't fix it
- **Symptom:** the light that scattering carries across a shadow's edge is a smooth 5 to 8% too low in a 16-sample frame,
  though each single frame matches Burley's profile within 1.5%. It looks like a bias, not noise.
- **Cause:** every pixel of a sample used the same offset of the radii's strata. The frame then integrated the profile's
  tail, which carries the light farthest, with one point a sample, and that quadrature error is the same in every pixel.
  Averaging 16 single frames drawn at samples 0 to 15 gave the same shortfall, which ruled out the tap count.
- **Fix:** in an accumulated frame each pixel shifts the sample's offset by a hash of its own (`scatter.slang`,
  `view.scatterPixel.w`). The error becomes per-pixel noise that falls with the samples.
- **How to spot it next time:** `render_scatter_edge`'s "16 samples" line prints the column 8 pixels into the shade
  against the reference. A smooth gap there that a single frame doesn't show is a shared sequence, not too few taps.

### Gathered light seems a few percent too bright in all, but only in some rooms
- **Symptom:** in rooms lit by a glowing panel 1 cm below the ceiling, the sum of the gathered light was 2 to 5% above path
  tracing's. It looked as if light got out through the gap.
- **Cause:** the test judged only every 25th point. The strip of ceiling beside the panel is far brighter than the rest and narrower
  than the distance between two points. The blur spreads it to its neighbours, so whether the sum is right depends on which of
  these points are judged. With every point judged it was 0.999.
- **Fix:** none to the code. The tests judge the errors point by point, and the sum only loosely.
- **How to spot it next time:** `forgedcc_gather_times checks --scene "hanging" --every 1` against `--every 25`. If the sum
  changes by more than the noise, the points are too few.

### A test for light through walls passes although the test for walls is switched off
- **Symptom:** a dark room beside a lit one stayed dark in every picture, also with `HitGroups::divide` disabled.
- **Cause:** a border between two cells ran exactly along the wall. Cells are counted from the scene's centre, and the scene was
  symmetrical about the wall, so no cell ever had both sides in it.
- **Fix:** the worlds in `tests/render/gather/worlds.cc` aren't symmetrical, and `render_gather_walls` moves the camera a pixel
  at a time, so that a wall is also met by the blur in every position.
- **How to spot it next time:** break the code on purpose before trusting a test that expects 0.

### A test that reads values from a picture's colors is slightly off, and more so on one adapter
- **Symptom:** `forgedcc_smoke` failed on the RTX 5050 only, in `uv.test.ts`: the UVs read from the colors were off by 0.0157, and 0.015
  is allowed. WARP had 0.0102.
- **Cause:** the scene had no light, so the render used its settings' default lights. They go by the exposure, so `ev100` = 30 doesn't
  make them dark, and even a black material reflects them: 0.004 to 0.01 was added to each channel. That also put blue on the border
  between two bytes, 231 and 232, and the adapters rounded it differently.
- **Fix:** the test's scene has a sun of its own, which that exposure does make black. The test also checks that blue is the same at every pixel.
- **How to spot it next time:** draw the scene with the emission off. The picture should be black.

### Black tiles past pixel 2048, in other places each run
- **Symptom:** tiles of 8 or 16 pixels just past x or y = 2048 or 4096 are black, or a soft shadow's color is off by one step there.
  Only on the RTX 5050 (driver 616.56), in about half the pictures, never seen in a process's first one.
- **Cause:** the driver. In a pass with two targets it can put the second target's clear on top of what the pass draws. A program
  with Direct3D 12 alone shows it too, and the debug layer finds nothing wrong with it.
- **Fix:** `tone_map`, `average_ratio` and soft shadows' `average` draw every pixel, so they load their targets, not clear them, and the pool
  clears new textures in a submit of its own ([renderer/frame.md](../renderer/frame.md), "Full-screen passes don't clear").
- **Attempts that didn't fix it:** we tried clearing to 0, giving the pass its own submit, and Dawn's `clear_color_with_draw`. Each still failed in some setting.
- **How to spot it next time:** make the pass's clear color magenta. If the tiles turn magenta, it is this. Compare many pictures:
  asking for more outputs, such as ids or depth, can hide it. The test is the case `average_wide` (`forgedcc_render_tests average_wide hardware`).

### A cut face stays open though the mesh is closed
- **Symptom:** the cut view's warning about an outline that crosses itself, for one scene in hundreds.
- **Cause:** `arrange()` ran out of rounds. A crossing's point is rounded, so the halves bend and can cross a neighbour again.
- **Fix:** more rounds, and near splits after the fourth ([outcome](../plans/2026-12-26-faster-cut/outcome.md), "Scene 314").
- **How to spot it next time:** check whether `Arrangement::rounds` equals `kMaxRounds`. If crossings double each round, segments nearly lie on each other.

### A GPU case fails only after another one, and passes when run alone
- **Symptom:** once many cases ran in one process with one renderer (2026-12-29), `network_images`, `relief_bump` and `scene_instances` failed:
  a case drew another case's image, or another case's number of copies.
- **Cause:** what one case leaves behind. Each `ImageFiles` numbers its images from 1, so two of them beside one renderer give two images the
  same number, and the renderer shows the texture it already has. The third case had changed a global and not put it back.
- **Fix:** one `ImageFiles` for each renderer (`rtest::imageFiles()` in `tests/render/node_gpu.h`), and a case restores the globals it changes.
- **How to spot it next time:** run the failing case by itself, `<executable> <case> warp`. If it passes, look for what is numbered or global.

### A faint dark line on a sunlit wall where a floor meets it from inside
- **Symptom:** a dark line on a wall without thickness, along a floor behind it, when the sun is at a flat angle to the wall. In a block of
  two storeys with the sun 5° off the wall, 1.85% of the pixels were darker than rays say, and 5.7% at 2°.
- **Cause:** the sun's map pushes a caster back by 3 texels of its own slope. A point of the wall was compared, with its one depth, with texels up to
  2 away, where the wall is much nearer to the sun. The wall's bias covers that, but the floor's is small. So the floor's edge passed for an occluder.
- **Fix:** each texel is compared with the depth of the wall's plane there (`planeTaps` in `lighting.slang`).
- **What doesn't do:** planes with bilinear comparisons leave part of the line, since one comparison is for four texels. A bias for the wall's
  slope on top removes it, but lights more of what is under a ledge. The shift for the rounding (below) is far too small to matter here.
- **How to spot it next time:** turn the sun towards the wall: the line goes. The test is `render_sun`'s case `wall`.

### Specks of shadow on a floor with nothing over it, lit from straight above
- **Symptom:** with shadows from the environment, the same surface has other shades when its triangles differ. `cut_view`'s case `sky` failed
  (2026-12-30): a model that was cut and one made cut differed in 153 pixels, by one whole sample's light.
- **Cause:** the new order of directions has a sample from exactly straight above. A surface square to the light has no slope, so the slope bias is 0
  and only the constant bias is left: 16 steps of a float near the surface's depth in the map. The point that is compared comes from
  the main pass, interpolated relative to the camera, and its rounding is larger than that.
- **Fix:** the lookup is moved towards the light by a share of the receivers' distance (`ShadowView::rounding`, `storeLookup` in `gpu_data.cc`).
- **The sun's shadow map also had this fault** when the sun was straight above, or perpendicular to a surface. On WARP,
  up to 29% of the pixels of an open floor came out darker. It has the same fix since 2026-12-31; its test is `render_sun`'s case `square`.
- **How to spot it next time:** draw with 2 samples, so that each sample carries half the light. Turn the light by 1°: if the specks go, it is this.
  The test is `sky_above` (`forgedcc_render_tests sky_above warp`).
- **After the fix `scene_materials` failed** (2026-12-31): one pixel of 2,903 differed by one step of 255 between two scenes whose cut face is filled in
  other triangles. No shadow was wrong: with the shift scaled from 0 to 8 times, the step came and went at other pixels. The likely cause,
  not proven, is that a caster made of other triangles has another last bit in the map, which can turn a comparison at a shadow's edge. So cut pictures there may differ by one step in a few pixels.
