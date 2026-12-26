# The frame

The frame is a list of passes (`passes/frame.cc`); `renderer.h`'s comment says what each one draws.

## Planning
`planFrame` (`pipeline/plan.h`) needs no GPU and is tested without one.
- A use's `when` drops it in frames where it doesn't apply. The list is then walked backwards.
- A pass runs if it is on and it makes or changes a target that an output or a later running pass uses.
- A running pass that needs a target nobody makes is an error, as are two makers of one target in one frame. `Reads`
  of a target nobody makes binds a 1×1 stand-in.
- Every target a running pass makes exists, also one nobody reads. Its contents are then discarded.
- `checkPasses` runs at startup: it refuses two unconditional makers, a use before the making, and a change to the
  prepass's outputs after the prepass.
- Two writers in a row use two names: with sharpening the tone map makes `display_soft` and `sharpen` makes
  `display`.
- Names are strings because kits will one day describe passes in the same way.

## The target pool
`pipeline/targets.h`.
- A texture is found by format, size, sample count and usage. Targets whose lives don't overlap share one.
- **An output lives to the end of the frame,** where its readback copy is recorded.
- A target's usage is the same in every frame, so asking for an output doesn't make a new texture.
- A texture unused for 8 renders is destroyed. Textures the frame doesn't use may hold 256 MiB together.
- **Bundles hold bind group 0, so nothing in it comes from the pool** (`pooled = false`). A pass with bundles may use
  a pooled target only as an attachment.

## Full-screen passes don't clear
- **A pass with several targets that draws every pixel loads them (`WGPULoadOp_Load`).** On the RTX 5050 (driver 616.56) a clear
  can end up on top of the draw, in tiles past pixel 2048 ([debugging.md](../debugging.md), "Black tiles past pixel 2048").
- Dawn clears a texture by itself in the first pass that loads it. So the pool clears new color textures when it makes
  them, in a submit of its own. Without that, 117 of 156 pictures at new sizes were wrong.
- Seen only in the second target, of `rgba8unorm` or `rgba16float`, and by its effect in the soft shadows' sums. Passes with one
  target keep their clears: none was ever wrong.
- **Not covered:** `prepass`, `main` with soft shadows and `scatter_light` have several targets and need their clears. They were
  right in every picture compared, but nothing rules the fault out there.

## A frame without the picture
- Group 0 still has every entry, with 1×1 stand-ins until the first picture.
- The lists keep their keys: every shader gets the program id a picture would give it, and nothing is compiled.
- A compiled program goes when it was in neither the last 8 renders nor the last 8 pictures, so calls without a
  picture don't age it.

## Programs
- The network compiler writes only `litAt`. `programs.cc` appends the entry points (the *tail*) and compiles, so a
  new entry point changes no network's text. A program is found by the generated text.
- `litAt` takes `FragmentIn`, not `VertexOut`, which Slang would turn into invalid WGSL (debugging.md).
- **Versions** (plain, full, sized) are one module with a specialization constant, set when the pipeline is made.
  Run-time switches cost 9 to 42% ([experiment 5](../research/renderer-pipeline/experiments.md)).
- A version is compiled when a frame first needs it. A material's own constant may not use the ids the renderer takes.
- Pipelines are found by `ProgramKey` (`frame_settings.h`, `pipelineFor`).

## Objects in several materials
- A mesh's triangles can be divided into parts (`RenderMesh::parts`), in the order of its indices, and an object can
  give each part a material (`RenderObject::partMaterials`, `RenderWorld::partMaterials`). At most 256 parts a mesh.
- **Ask `forEachMaterial` what an object is drawn with.** `RenderObject::material` is then only the material that covers
  the largest area, for the cut view's faces. Reading it for anything else misses the other parts.
- Each part that has triangles is a draw with its own slot in the object buffer, in its program's list. All slots of an
  object have the same id, so ids, picking and outlines see one object.
- `objectsDrawn` and `scatterObjects` count an object once. `objectsWritten` counts slots.
- The shadow maps draw the whole mesh at once, with the first part's slot, which is there even when that part is empty.
- The cut view keeps the parts of what it clips, also the ones without triangles that are left, so that they still match
  the object's materials. A cut face has no parts.
- **Cost:** 4,000 boxes with 6 materials each may be no slower than the 24,000 objects they would otherwise be, and
  their shadow maps no slower than for 4,000 plain boxes. `forgedcc_parts_times` measures it
  ([building.md](../building.md)).

## Ambient occlusion
- GTAO at half size, 2 directions of 4 steps a side, then a 4×4 blur that keeps edges. `ao` multiplies only the
  environment's light (the highlight through Lagarde's estimate).
- It differs from textbook GTAO in ways that `ao_plane` forced: see debugging.md, "AO is darker than it should be on
  an open plane".
- The automatic radius follows the scene's bounds, so two renders to be compared should set it.

## Bounced light
- Gathered on the CPU before the first pass, into two textures of the renderer's own, and read by the main pass and
  `scatter_light` in place of the environment's diffuse light ([bounced-light.md](bounced-light.md)).
- It isn't a pass, and the plan of the frame doesn't know it. With `environmentShadows` on as well, that setting is ignored.
- When the textures grow, bind group 0 is made again and the bundles are encoded again, as with any other entry of it.

## Accumulated frames
With `accumulate` N above 1:
- One submit a sample, with a wait after every 8th ([B8](../research/renderer-pipeline/results-stages-5-6a.md)).
- Each pass has a rate (`PassRate`): once, in every sample, or in sample 0 only. Data outputs are copied from sample 0.
- A target that carries from sample to sample lives across all of them.
- All view records are written before the first submit. **Record 0 is always copied into the small view buffer,** also
  with N = 1, since that buffer holds the last sample's view after an accumulated call.
- The projection shifts by R2(i) − ½ pixels; sample 0 doesn't move. The sun's map is fitted to the unshifted camera.
- The main pass draws 1 sample a pixel whatever `samples` says.
- Sequences depend only on the sample's number and the light's place (`lights/samples.h`, `lights/light_points.h`),
  so a repeated call gives the same bytes.
- The running sums are `rgba32float` pairs that take turns.
