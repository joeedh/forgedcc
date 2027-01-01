# Renderer pipeline: claims and pressure test

Copied from the renderer pipeline's implementation plan when it was removed. "The plan" below means that file; its
text is in git history at `docs/plans/2026-12-17-renderer-pipeline-implementation.md` (last in commit 31b82c8's tree).
The renderer as it is now is described in [docs/renderer/](../../renderer/README.md).

## Claims to falsify
As they stand after the pressure test, whose section says what each verdict rests on. **Open** means that only an
experiment can tell, and names its row in "Before building".

1. Drawing the casters in other groups and another order gives the same depth map, and leaving out a group whose bounds
   are outside the map changes no texel. With `cast.slang` in place of today's shader, the bytes still stay the same (4a).
   **The last part is open:** B6.
2. Correctness never needs a fresh grouping, and an object that only moves never causes one (4a).
3. Every row of "What each event encodes" is right, also when two events fall in one frame (4a). Rewritten after the
   pressure test. `rules_cast` decides.
4. Dawn takes a bind group made with an equal layout from another pipeline layout, if both show each entry to the same
   stages (4a). **Open:** B5.
5. Groups of 16 in Morton order are nearly as good as the compact blocks of experiment 3 (4a). Counted, not timed.
6. The fitted cube works when the light's origin moves with each sample: each sample is right by itself, also across the
   limit of 1.5 r, and nothing but records is written (4b, 6c). **Held (B9, 2026-12-19):** `soft_fit`, `soft_rules`.
7. One set of three highlight targets is enough for several lights at once (6c). It held in a simulation, and **on the
   GPU (B10, 2026-12-19):** `soft_many`.
8. The fit holds up to k = 1,000 in floats: the relative positions, M, and the cube's depth. It held in a simulation, but
   for a few grazing points. **Held on the GPU (B7, 2026-12-18):** `cube_far`, at k = 1,000, has no wrong point on
   either adapter, in metres or millimetres.
9. 1.5 texels along the normal and half a texel of depth are enough, with the GPU's own rasterizer and no rasterizer bias,
   on both adapters, for cube faces, seams and grazing light. **Broke for grazing light (B7, 2026-12-18):** it is
   enough for faces and seams, but light under about 9° shadows its own surface. The cubes' pipeline has the
   fallback, a slope bias of −1.5, with which no deep point is wrong down to 0.36°.
10. A receiver outside the fitted +Z face is never wrongly lit, because no caster stands between it and the light (4b).
11. The mixed way for soft shadows is as good on the GPU, with half-float targets and the two limits, as in doubles (6c).
    **Held (B10, 2026-12-19)** for the shadows. At grazing views the formula's own error, which open lights have too, is
    larger than the shadow's.
12. Negative light in a half-float target and in its sum causes no trouble (6c). **Held (B10, 2026-12-19):** `soft_odd` finds
    no negative, infinite or undefined value in 442,368.
13. One of the first three rows in 3a's table applies. **Held (B2):** the second, a specialization constant, at +1% to
    +2.5% in the worst case.
14. Slang removes the code behind a compile-time `version`, and a module can hold several fragment entry points without
    slowing any of them (3a). **Held (B2):** the plain entry point's WGSL holds none of the full code.
15. The generated text changes only in 3a, because the entry points are in the tail that `programs.cc` appends.
16. Eight sampled textures in group 0 leave enough for C4b on both adapters.
17. `bag()` leaves a version 1 `intensity` in `unread` with its value, and dropping it there loses nothing (6a). By
    reading.
18. A `Private` member without storage can be read and written by path, is undone, and stays out of saved files (6a). Its
    update function reaches watchers of the other members. By reading.
19. An accessor's `save` makes the conversion between candela and nits undo to the same bytes (6b). **Held
    (2026-12-19):** `renderkit_light_area`. See stage 6b's outcome.
20. An older build keeps a light of a newer payload version as a placeholder and saves it unchanged (6a, 6b). By reading.
21. Looking up the paths of 10,000 faces takes at most 20 ms (3b). **Open:** B4.
22. The pool never hands out a texture that a kept bundle still draws from, nor one that still waits for its readback (1).
23. `planFrame`'s backward walk gives the right passes for every set of outputs and switches, including for a pass that
    only changes a target (1).
24. Hiding an object uploads nothing, now or when it is shown again (2b). Hidden objects stay in `world.objects`.
25. The back-face pass marks no pixel of a closed solid, also at thin wedges and T-junctions (2b). **Broken by B1 for
    T-junctions:** single pixels are marked at cracks, whatever the bias. Wedges and thin plates hold with the bias.
    No mark is *drawn* on a closed solid, by the 2×2 rule (stage 2b's outcome).
26. The prepass with faces gives the same ids, depths and normals as the one without (3b). **Open:** B3.
27. No stage slows the default frame on WARP by more than 3%. Measured in every pull request.
28. One submit a sample, with a wait every 8th, stays clear of Windows' limit on GPU jobs, also at 4096² (5). **Held
    (B8, 2026-12-19):** no error and no lost device on either adapter, with GPU jobs of up to 0.9 s, and the wait
    costs nothing measurable. See stage 5's outcome.

## Pressure test
2026-12-17, by a fresh agent, against draft 1 and the code at the pins. The agent read the code and ran simulations in
Python, but did not compile or draw anything. I then checked each finding against the code. B1 to B10 are the
rows of "Before building".

### What survived
- **By reading or reasoning:** the pass list's walk (23), the pool and bundles (22), the cube's receivers outside the fit
  (10), reading old light blocks (17), the hidden `intensity` (18), undo of the unit conversion (19), placeholders (20),
  hiding (24), the sampled textures (16), and correctness without regrouping (2).
  - It left half of 20 open, whether an older build saves such a light unchanged. `lib/io/save.cc` writes a placeholder's
    payload and version back as they were read.
- **By simulation:** sharing the highlight targets between two lights (7), which it expected to break; floats up to
  k = 1,000 (8); and the draw counts in Morton order (5).
- **Both differences from the design:** the sums of the highlight-only ratio and of the fitted cube.

### What broke, and what changed

| | What was wrong in draft 1 | Now |
|---|---|---|
| 1 | An output could share its texture with a later target before it was copied | An output lives to the end of the frame |
| 1 | `picture = false` left group 0 without cubes, changed the lists' keys, and aged programs | "A call without the picture" |
| 1 | A pass couldn't say that it uses a target only in some frames, and two passes couldn't write `display` | `when` on each use; `display_soft` |
| 1 | 72 bytes a pixel, no limit on kept textures, one saved document for two tests that need different ones | 68, 256 MiB, two documents |
| 1 | The dump left out the host and the extractor | Two documents more |
| 2a | `useCameraOf` forgot the exposure; the id colors weren't defined, and obvious tables fail | Both fixed |
| 2b | The `lookAt` fix changed working scripts; the margin test couldn't pass; a sheet's behaviour was open; back faces had no count and went through the tone map | All four rewritten; back faces get a mask pass |
| 3a | No field for AO's used size; a specialization constant can't be a type parameter (15: 6c would have changed the generated text) | `aoSize`; two forms of `litAt`; entry points in a tail |
| 4a | Claim 3: one wrong row, seven missing ones, and too few bytes for a changed fit; groups knew slots, not objects; no rule for when a caster starts a group | Table, `CastItem` and rule rewritten |
| 4a, 3b | Byte-equal pictures rested on two shaders giving the same last bits | B3 and B6, each with a way out |
| 4b | Claim 9 cited pictures drawn with a bias that the plan doesn't have; a light straight above had no axes; the spot's direction had no place | Experiment 4's text corrected; rerun as B7; both defined |
| 5 | A single frame after an accumulated one would have used the last sample's view | Record 0 is always copied |
| 6b, 6c | No Fresnel term for diffuse light, no sampling of spheres, one averaging pass with twice the color bytes allowed | All three defined |

### Where I chose another way than the report
- **A pending program that becomes ready** encodes one main bundle, not two lists. The list is keyed by the program's id
  from the start (`programs.cc:94`).
- **New casters:** one rule, a limit on the joined bounds, in place of a flag for large casters. It also covers a small
  object far away, which the report left open, and came out better in 5 of 7 simulated scenes.
- **If `cast.slang` gives other bytes,** the casters use today's shader through the new layout. The report's ways out were
  `@invariant`, keeping the sun's old path, or a one-time change in pictures.
- **Back faces:** the report asked how they are counted and kept from the tone map. A mask after the prepass answers both,
  and needs no second pipeline for 4 samples.
- **The entry points:** the report showed that 6c would change the generated text a second time. The tail avoids that, so
  claim 15 stands after all.
- **The view's environment fields** needn't be copied from the last view when the environment is skipped.
  `EnvironmentLighting` keeps the values of its last `update()`.

### What I found while checking
- **The 5,312 draws of experiment 3 were miscounted.** The report couldn't reproduce them. The program counted 16 for a
  group of 5, and the right number is 4,432.
- **`useCameraOf` wouldn't have given the same bytes,** because the camera's matrix was worked out again from eye, target
  and up. The settings now keep the matrix.
- **Averaging lines as well** would have passed the 32 color bytes, so `factor` has a pass of its own.

### What still needs an experiment
- The ten rows of "Before building". They cover claims 1, 4, 6 to 9, 11 to 14, 21, 25, 26 and 28.
- Claim 3 is settled by `rules_cast`, and claim 27 by each pull request's times.
- **Stage 1 needs none of them.**
