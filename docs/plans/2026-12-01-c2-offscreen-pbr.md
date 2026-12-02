# C2: The offscreen PBR renderer on webgpu.h, with Dawn

- Status: draft 1, not yet pressure-tested.
- Date: 2026-12-01.
- Strategy: coredcc `docs/plans/2026-12-01-dcc-host-integration-strategy.md`:
  - §8 "Renderer": offscreen first, a render world, basic PBR, extra outputs;
  - §5 "The window" and "Threads": webgpu.h has two implementations, and only Dawn exists until milestone 4;
  - §14: Track C step 2, needed by milestone 1 ("a script under Node builds a model, renders it and saves it");
  - §16: decided 7 (Slang and Dawn from the first day) and decided 8 (webgpu.h is the GPU interface).
- Builds on S2 (`2026-12-01-s2-slang-wgsl-dawn.md`, its "Outcome" and "Shader rules") and S4
  (`2026-12-01-s4-sculptcore-gpu.md`, "Keep", "Rules the renderer follows on both paths", "Missing from sculptcore").

## The goal
A script under Node renders a document to image files, headless, on WARP or a GPU:
- the picture (sRGB PNG, after the tone map), and optionally the HDR picture (PFM);
- depth (PFM), normals (PFM) and object ids (a PNG of 32-bit ids, or raw), for agents and picking (§10).

PBR as §8 lists it: metallic-roughness GGX, sun and point lights, one shadowed sun, image-based lighting, tone
mapping. One fixed material per object: C3 brings material, light and camera blocks, and C4 shading networks.

Not in C2: the window and the page path (milestone 4), overlays (coredcc's DrawList, with the window), a render
thread, transparency, textures on materials (C4).

## What exists, and what doesn't (survey of coredcc `4283674` and UberTopo `95a3b1f`)
- **The evaluated scene** gives every object's world transform and bounds:
  - `evaluateScene(ctx, &result)` once a frame, then `scene->evaluatedObjects()` and `scene->results()`
    (`ObjectEval`: `dataWorld()`, `bounds`, `status`, `flags`, `data`).
  - coredcc's `tool/scene_overlay.cc` walks them the way the renderer will.
- **No capability yields triangles.** `ElementAccess::positions` gives points; `Spatial::pick` pushes triangles
  into a hit test. Track A step 3 (the render-geometry capability) is not built.
- **UberTopo's complex block implements no capability** (`complex_block.h`: "No Spatial in the spike").
  - `FaceTess` triangulates one face, wound with its front, with no normals.
  - It says it is "not a render mesh": curved carriers are ignored and triangles can be thin. For the planar
    models of milestone 1 it is correct.
- **forgedcc's `addBox` puts the complex in no scene.** The host never makes a scene or an `Object`.
- **Change reporting:** `Scene::lastChanges()` covers transforms and bounds only. Geometry edits come through the
  ChangeBus (`addChangeListener`, aspects Topology, Positions, Attributes, Materials); `Complex::version()` changes
  with every column edit.
- **Threads:** the Library is single-threaded. UberTopo's columns are copy-on-write with atomic counts, but taking
  the copy (`share()`) writes metadata on the source, so a snapshot is made on the owning thread.
- **No camera, light or material data exists** in coredcc; `View`/`ViewMath` (draw/view.h) is the nearest thing.

## The shape
Three layers, each testable alone:

1. **The render world** (`source/forgedcc/render/world.h`): plain data the renderer draws, owned by the renderer,
   with no reference into the Library.
   - `RenderMesh`: an id, a version, float positions and normals, `uint32` indices, local bounds, and the ranges that
     changed since the last version (empty means all).
   - `RenderObject`: an id (the one written to the id output), a mesh id, a float world matrix (relative to the
     camera's origin, so large coordinates keep their precision), a material.
   - `RenderMaterial`: base color, metallic, roughness, emission. The fixed material of C2.
   - `RenderCamera`: perspective or orthographic, its transform, near and far.
   - `RenderLights`: one sun (direction, color, intensity, shadowed), up to 16 point lights, an environment
     (constant color or an equirectangular HDR image) and its intensity.
2. **The extractor** (`render/extract/`) fills a render world from a document on the JS thread:
   - transforms and bounds from the evaluated scene;
   - meshes from a **geometry source** per data block type. C2 has one, for UberTopo's complex, built on
     `FaceTess` with flat normals, rebuilt when `Complex::version()` changes. It is temporary: the render-geometry
     capability (A3, then UberTopo's render tessellation, B3) replaces it, and the extractor's interface is that
     capability's shape, so the change is local ("For forge-planner" below).
   - camera and lights from the render call's settings until C3's blocks exist.
3. **The renderer** (`render/`) draws a render world into targets and reads them back. Above webgpu.h, in S4's
   design:
   - **Resources:** one vertex and one index buffer per mesh, rewritten in its changed ranges; a new buffer when it
     grows, which bumps the version of the lists that use it. Explicit `Destroy` on every buffer and texture.
   - **Draw lists:** one retained list per material pipeline, with an id and a version, culled as a whole against
     the view. A render bundle is built from a list and kept, keyed by (list, pass layout, view), until the list's
     version changes. A bundle's resources are checked before it is executed.
   - **Bindings by frequency:** group 0 the view (one bind group per view: main, prepass, shadow), group 1 the
     material, group 2 the objects: one storage buffer of per-object data, written once a frame, indexed by
     `instance_index` through `firstInstance`. Layouts come from Slang's reflection (`gpu::ProgramLayout`).
   - **Pipelines** are made with `CreateRenderPipelineAsync` and have a state: pending, ready, failed. A list
     whose pipeline isn't ready is drawn with the fallback material; a failed one is reported in the frame's
     result and drawn with the fallback. An offscreen render waits for pending pipelines (with a time limit),
     because a still image must be complete.
   - **Labels** on every resource, a debug group per list.

## The frame
1. **Shadow pass:** the sun's orthographic view fitted to the bounds of the objects in the main view's frustum,
   into `depth32float` (2048²), with depth bias and slope bias in the pipeline; 3×3 PCF with a comparison
   sampler in the shading.
2. **Prepass** (one sample): depth `depth32float`, normals `rgba16float` (world space), ids `r32uint`. 12 bytes
   per sample, inside the default `maxColorAttachmentBytesPerSample` (32). Integer targets can't be resolved,
   which is why this pass has one sample.
3. **Main pass:** 4× MSAA `rgba16float` color with its own depth, resolved. PBR: sun with shadow, point lights,
   image-based lighting by the split sum.
4. **Post:** exposure, a tone map (ACES fitted, with Reinhard kept as an option for tests), sRGB encoding, into
   `rgba8unorm` for the PNG.
5. **Readback** of the targets asked for, rows padded to 256 bytes, through a ring of staging buffers; the frame
   completes on the map callbacks.

**Image-based lighting** (computed once per environment, by compute shaders, cached by the image's hash):
- the equirectangular HDR image to a cube (`rgba16float`, 512² a face), with a mip chain made by the renderer
  (WebGPU has none built in);
- a GGX-prefiltered cube (mips by roughness, importance sampled);
- diffuse irradiance as 9 spherical-harmonic coefficients;
- the split-sum lookup table (`rg16float`, 128²), computed once per process.
- A constant environment skips the cube: its prefiltered value is the constant.
- A Radiance `.hdr` reader in forgedcc (RLE scanlines); no third-party image library is needed for it.

**Output files:** PNG through `stb_image_write` (vendored, public domain, in forgedcc only); PFM for HDR, depth
and normals (forgedcc's own writer, as in S2).

## Shaders
- Slang modules in `source/forgedcc/render/shaders/`: `brdf.slang` (S2's stable GGX), `lighting.slang`,
  `mesh.slang` (vertex, prepass, main), `shadow.slang`, `ibl.slang` (compute), `post.slang`.
- **They are compiled into the binary:** the build turns each `.slang` file into a string in a generated `.cc`,
  and the Slang session gets an in-memory file system (`SessionDesc::fileSystem`, an `ISlangFileSystem`) that
  serves them by name, so `import brdf;` works with no files beside the addon.
- Compiled once per process, on first use. S2 measured 63 ms for pbr_main in a new session.
- S2's shader rules apply: no early return before an implicit-derivative sample; `DepthTexture2D` for comparison;
  no `bool` or `half` in uniforms; a field's binding is its own offset.

## The script API
- `forgedcc::render(host, settings) -> RenderResult`:
  - settings: width, height, camera (or "frame all", which places a camera on the scene's bounds), lights and
    environment, exposure, which outputs, and the file paths for each;
  - result: a status, the adapter used, the frame's times, the counts (objects drawn, lists, bundles re-encoded,
    pipelines pending or failed), and the warnings Dawn logged.
- `forgedcc::setRenderAdapter("warp" | "hardware")`, per process, before the first render.
- The host gets a scene: `addBox` makes an `Object` with the complex as its data, in the document's scene, so the
  evaluated scene has something to draw. (This is host code, forgedcc's own.)

## Steps
Each step ends with its tests passing on WARP locally and on CI, and on the RTX 5050 locally.
1. **gpu/ from the spike.** Module and pipeline creation (now async, with states), compilation messages, texture
   upload, mip generation, readback ring and padded rows move from `spikes/s2` into `source/forgedcc/gpu/`. The
   shaders are embedded and served from memory. S2's probe keeps running on the moved code.
2. **The render world and test geometry.** Procedural meshes (box, UV sphere, plane) in `render/testing/`.
3. **The main pass** with a constant environment and the fixed material, no shadow, no MSAA, Reinhard: a box and a
   sphere on a plane at 512², written as PNG and PFM.
   - Test: interior pixels of flat faces against C++'s shading of the same face (exact normal, same light) to
     2e-3 after the tone map, as in S2.
4. **The prepass outputs.**
   - Tests: ids at known pixels; depth against the analytic depth of the plane at five pixels (to 1e-5 relative);
     normals of flat faces exact to 1e-3.
5. **The shadowed sun.**
   - Tests: points deep in the shadow and in the light, chosen analytically as in S2; a pixel within 2 texels of
     the edge is not tested; no acne on a lit plane (every lit pixel of the plane within 1e-3 of the lit value).
6. **Image-based lighting.**
   - Tests: the lookup table against C++'s numerical integration at 16 (NoV, roughness) pairs, to 2e-3; a constant
     environment's prefiltered cube equals the constant at every mip to 1e-3; the irradiance of a known image
     (one bright hemisphere) against its closed form.
7. **MSAA, the ACES tone map, sRGB.** Test: the resolved interior pixels match step 3's to 1e-3; edges are not
   tested.
8. **The renderer's rules,** each with a test that counts:
   - a second frame with nothing changed re-encodes no bundle and uploads nothing;
   - moving an object writes the object buffer and re-encodes nothing;
   - editing a mesh's positions uploads its changed range and re-encodes nothing; growing it re-encodes its list;
   - a material whose pipeline fails draws with the fallback, the frame reports it, and the rest is unchanged;
   - destroying a mesh drops it from its list, and the next frame has no validation error;
   - every frame's error scopes are empty and the uncaptured-error list is empty.
9. **The scene and the script.** The host's scene; the extractor with the complex's geometry source;
   `forgedcc::render`; the Node smoke test renders a box with "frame all" and checks the id output (the box's id
   at the center, the background at the corners) and that the PNG exists.
10. **Times** on WARP and the GPU: a first frame (cold, with pipelines and IBL), a second frame unchanged, a frame
    after moving one object, for 1, 100 and 1,000 boxes at 1024². Reported, not judged against a limit.
11. **Outcome** in this plan, and what changes in the strategy, to forge-planner.

## For forge-planner
- **What C2 needs of the render-geometry capability (Track A step 3),** so the temporary complex source can be
  swapped for it:
  - triangles as `uint32` indices into per-corner or per-point arrays;
  - positions and normals, in the data block's space, and attribute layers asked for by name with a default fill
    (S4 "Keep" 5);
  - a version per block, and the ranges that changed since a version (or "all");
  - callable on the JS thread; the renderer copies what it needs.
- **§8's "the mesh side of that copy is cheap and safe across threads"** holds once the copy is made, but taking
  it writes metadata on the source (`PagedStore::share`), so the copy is made on the owning thread. Worth saying
  in §5 "Threads".
- C2 tessellates UberTopo's complex itself until A3 and B3 exist. §8 says the renderer reads geometry through the
  capability; C2's source is a stopgap with the capability's shape.

## Risks
- **WARP's speed:** 1,000 boxes at 1024² with 4× MSAA may be slow on CI. If so, CI renders smaller; the times are
  measured on both.
- **IBL prefiltering on WARP** (compute, 512² cubes, importance sampling) may take seconds. It is cached per
  environment and per process; tests use small cubes.
- **`FaceTess` thin triangles** give poor flat normals only if computed per triangle; C2 uses the face's plane
  normal, so thin triangles shade correctly.
- **The ids output as PNG:** 32-bit ids as RGBA8 bytes. A raw file is offered too, so agents needn't decode PNGs.

## Pressure test
Not yet run.
