# The renderer, inside

How `source/forgedcc/render/` works and why. What a script can ask of it is in [rendering.md](../rendering.md);
file-level detail is in the header comments, which these pages don't repeat.

- [The frame](frame.md): passes, the target pool, program versions, accumulated frames.
- [Many copies of a mesh](copies.md): lists of copies in one object, clumps, their transforms, limits.
- [Shadows](shadows.md): caster groups, the sun, point light cubes, soft and environment shadows.
- [Lights](lights.md): the light block, lights with a size, normals that a network bends.
- [Bounced light](bounced-light.md): light gathered by rays on the CPU, and how the main pass reads it.
- [Readable data](readable-data.md): id colors, views, back faces, faces, lines, comparing renders.
- [Experiments and test results](../research/renderer-pipeline/README.md): the measurements behind these choices.
- Design history: [the approved design](../plans/2026-12-17-renderer-pipeline.md).

## Rules for a change to the renderer
- **Pictures:** with new settings at their defaults, every output is byte for byte what it was, on WARP and on hardware.
  Check with `forgedcc_render_dump` before and after, on one machine ([building.md](../building.md)).
- **Counts:** an unchanged frame writes 0 bytes and encodes no bundle (`tests/render/test_rules*.cc`).
- **Times:** `forgedcc_render_times ... --cores 3 --repeat 15`, the old and new programs in turns, at least 4 rounds,
  with the machine's load written beside the numbers. The default frame on WARP at 512² may not slow by more than 3% at
  the median.
- **Settings** are checked in one place. Each error message describes the problem and tells the user how to fix it.
- **Scripts:** existing fields keep their names, meaning and defaults. New ones are plain members.

## Left ready for later work
- **Passes from kits:** `PassDesc` uses names and is checked at startup. A kit cannot yet register a pass
  or say where in the frame the pass goes.
- **Overlays:** a call without the picture skips the main pass and the programs and keeps `prepass_depth`.
- **Voxel field:** environment light stays in one shader function.
