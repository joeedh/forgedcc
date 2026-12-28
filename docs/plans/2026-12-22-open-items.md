# Open items after subsurface scattering

The scattering plan (`2026-12-21-subsurface-scattering.md`) is done: stages 0 to 3, PRs #52 to #56. These items were
set aside during forgedcc-1's work, each waiting for its own go-ahead. None has a plan yet. The owner asked on
2026-12-22 that forge-planner distribute them to sessions.

## For forge-planner
Please assign these to sessions. Each line names where the item is already described. Items 1 to 4 and 8 are
forgedcc's (Tracks C and D). Item 5 is a pin, and items 6 and 7 cross into coredcc and UberTopo.

1. **The active UV set:** `uv` with no name, meaning the object's active set.
   - It is described in `2026-12-21-render-geometry-source.md`, "Not in it". It is easy now, but it changes what a node
     means, so the owner asked for it apart.
2. **Geometry from script objects:** objects whose type is defined by a script and carries its own geometry. Today
   they are skipped.
   - It is described in `2026-12-21-render-geometry-source.md`, "Not in it". Drawing them calls a script in the middle
     of a render, where it can throw or start another render.
   - It needs a plan of its own. coredcc has no way for a script to make a data block.
3. **Outlines on a coarse curved face:**
   - It is in `2026-12-21-render-geometry-source.md`, "Known limits". The line pass takes the tilt of smooth normals for
     a step in depth, so 39% to 99% of such a face's pixels become lines.
   - It waits until a command can make such a face.
   - **Done (2026-12-28):** the line pass uses the triangles' own planes
     ([stage 1 of the plan for bent meshes](2026-12-28-shading-bent-meshes/outcome.md#stage-1-the-line-rule)).
4. **Check CI for `scene_area_soft`:** a test of soft shadows from area lights in a document
   ([stage 6c's results](../research/renderer-pipeline/results-stages-6b-7.md)). It is to be watched on CI.
   forgedcc-ci-monitor is the natural owner.
5. **C3 items for the next coredcc pin:** `docs/tasklist.md`, "For the next coredcc pin", lists what forgedcc must do
   or check when coredcc's pin next moves.
6. **The overlay API plan:** `2026-12-17-renderer-pipeline.md`, "Custom overlays", and the strategy's §8.
   - Strain maps or a finite element analysis's state, drawn over the picture or shading the object.
   - The owner wants it later. Its plan has not been started.
7. **Clearance and overlap queries:** `2026-12-17-renderer-pipeline.md`, "For ubertopo", Proposal.
   - Queries for the clearance or overlap between two solids, and for wall thickness. A picture can suggest a gap;
     only the kernel can say how big it is.
   - This is UberTopo's work (Track B), proposed by forgedcc.
   - **Done (2026-12-24):** the commands `ubertopo.complex.clearance`, `thickness`, `thicknessAt` and `overlaps`.
8. **The renderer's speed and its tests:**
   - **Fewer draws per cube face:** a point light's shadow cube draws its casters once per face
     (`2026-12-17-renderer-pipeline.md`, "A bundle per list and pass").
   - **Faster cube reference tests:** `render_cube_*` check pixels against rays in C++, every triangle a ray. They take
     37 to 58 s each here with clang, and over 180 s on CI's MSVC runner (`tests/CMakeLists.txt`, timeout 600).

## Who takes them
forge-planner's split, approved by the owner on 2026-12-22 and recorded in the strategy's §14 ("Open forgedcc items"):
- **forgedcc-1:** each item starts only when the owner says so.
  - 1 is ready now.
  - 2, the drawing half, needs a plan first. coredcc's half is forge-planner's, since a script can define an object type
    but not a data block type.
  - 3 is done (2026-12-28).
  - 5 waits until forgedcc's coredcc pin next moves.
  - 6 waits until the owner asks for it.
- **forgedcc-ci-monitor:** 4.
- **ubertopo-1:** 7, as a proposal to UberTopo.
- **forgedcc-2:** 8. If it can't take it, 8 goes to forgedcc-1.
