# C2: The offscreen PBR renderer on webgpu.h, with Dawn

- Status: done (2026-12-02): "Outcome" below; each step's record is in "Progress". Draft 2, revised after one
  pressure test (record at the end).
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
- linear view depth (PFM), world normals (PFM) and object ids (raw `uint32`, and a PNG for people to look at),
  with a table from id to object, for agents and picking (§10).

PBR as §8 lists it: metallic-roughness GGX, sun and point lights, one shadowed sun, image-based lighting, tone
mapping. One fixed material per object: C3 brings material, light and camera blocks, and C4 shading networks.

Not in C2: the window and the page path (milestone 4), overlays (coredcc's DrawList, with the window), a render
thread, transparency, textures on materials (C4).

## Outcome (2026-12-02)
- **The goal is met, except the HDR picture.** `forgedcc::render(host, settings)` under plain Node draws a
  document's scene on WARP or the GPU. It writes the sRGB PNG, linear depth and world normals as PFM, and the ids
  as raw `uint32` with a viewing PNG. It returns the id table, the counts, the times and the warnings. The
  optional HDR picture (PFM) isn't written; it is a few lines when someone needs it.
- **PBR as §8 lists it:** metallic-roughness GGX checked against C++ shading to about 1e-3, a sun with a 3×3 PCF
  shadow, up to 16 point lights, image-based lighting by the split sum (equirect to cube, a GGX-prefiltered cube,
  SH9 irradiance), 4× MSAA, ACES (Hill's fit) with Reinhard for tests.
- **The renderer's rules hold, counted** (step 8): an unchanged frame writes nothing and encodes nothing; one
  moved object writes its slot only. A camera turned about its position writes only the view. A mesh edit
  sends its changed range. Membership and growth re-encode only the lists they touch. A failed material program
  draws with the fixed material and is reported. A destroyed mesh never reaches a submit.
- We measured frame times in step 10 at 1024². A cold frame takes about 1.1 s on WARP and 0.7 to 1.6 s on the RTX
  5050, mostly because the renderer has to start. After that, 31 to 82 ms a frame on WARP and 7 to 16 ms on the GPU, for 1 to 1,000
  boxes. The risks about WARP's speed and IBL on WARP didn't happen.
- **Checked on:** WARP and the RTX 5050 at every step, clang and MSVC, and S3's whole run in Debug (323 tests
  at step 9). CI passed every step's push (steps 8 to 10: runs 47015272489, 47018622708, 47019176078).
- **Departures**, each recorded in its step:
  - The renderer and its device live for the process and are never destroyed. Each document drops its own
    cache (step 9).
  - In C++ the function is `renderDocument`, because `forgedcc::render` is the namespace; scripts see
    `forgedcc::render` (step 9).
  - Lists are culled whole by their union bounds, so a list with one object in view draws all of its objects.
  - Each document makes its scene when it is made, outside the history (step 9).
  - The split-sum lookup table is 128² from 1024 samples; against 65,536 samples it is off by up to 1.1e-2 at the
    grazing column (step 6).
- **What it leaves for later:** C3's material, light and camera blocks (camera and lights come from the render
  call's settings until then); C4's shading networks (the program hook is in place); the render-geometry
  capability in place of the complex's source (A3, then B3); cascaded shadows; the window and the page path
  (milestone 4).
- **For the strategy** (sent to forge-planner): "For forge-planner" below, and the outcome's points about §8's
  ownership, the script API and the times.

## What exists, and what doesn't (survey of coredcc `4283674` and UberTopo `95a3b1f`)
- **The evaluated scene** gives every object's world transform:
  - `evaluateScene(ctx, &result)` once a frame, then `scene->evaluatedObjects()` and `scene->results()`
    (`ObjectEval`: `dataWorld()` as a `mat4d`, `bounds`, `status`, `flags`, `data`).
  - coredcc's `tool/scene_overlay.cc` walks them the way the extractor will.
  - **`ObjectEval::bounds` comes only from the data block's `Spatial`** (evaluator.cc:658-682). UberTopo's complex
    has none, so its bounds are empty. The renderer takes bounds from the meshes it extracts instead.
- **No capability yields triangles.** `ElementAccess::positions` gives points; `Spatial::pick` pushes triangles
  into a hit test. Track A step 3 (the render-geometry capability) is not built.
- **UberTopo's complex block implements no capability** (`complex_block.h`: "No Spatial in the spike").
  - `FaceTess` triangulates one face, wound with its front, with no normals and no plane normal.
  - Its comments warn that the output is "not a render mesh", because `FaceTess` ignores curved carriers and can make thin
    triangles. For the planar models of milestone 1 the output is correct.
- **forgedcc's `addBox` puts the complex in no scene.** `newScene`, `newObject`, `Scene::add` and
  `Context::setScene` exist; the host calls none of them.
- **Change reporting:** `Scene::lastChanges()` covers transforms and bounds only. Geometry edits come through the
  ChangeBus (`addChangeListener`, aspects Topology, Positions, Attributes, Materials); `Complex::version()` changes
  with every column edit (a process-wide counter).
- **Threads:** the Library is single-threaded. UberTopo's columns are copy-on-write with atomic counts, but taking
  the copy (`share()`) writes on the source (reference counts, and checksums under `LITESTL_ATTR_CHECKS`), so a
  snapshot is made on the owning thread.
- coredcc has no camera, light or material data. The closest it has are `View` and `ViewMath` (draw/view.h).
- **The spike's GPU code is thin:** S2 uploaded one texel, read back with one blocking map, made pipelines
  synchronously, and made no mips. `gpu::ProgramLayout` knows no storage textures.

## The shape
Three layers, each testable alone:

1. **The render world** (`source/forgedcc/render/world.h`): plain data the renderer draws, owned by the renderer,
   with no reference into the Library.
   - `RenderMesh`: an id, a version, float positions and normals, `uint32` indices, local bounds, and the ranges that
     changed since the last version (empty means all).
   - `RenderObject`: an id, a mesh id, a world matrix in double, a material, and the source object's handle.
   - `RenderMaterial`: base color, metallic, roughness, emission. The fixed material of C2.
   - `RenderCamera`: perspective or orthographic, its transform, near and far.
   - `RenderLights`: one sun (direction, color, intensity, shadowed), up to 16 point lights, an environment
     (constant color or an equirectangular HDR image) and its intensity.
   - World bounds of an object are its mesh's local bounds through its matrix, computed by the renderer.
2. **The extractor** (`render/extract/`) fills a render world from a document on the JS thread:
   - transforms from the evaluated scene;
   - meshes from a **geometry source** per data block type. C2 has one, for UberTopo's complex:
     - `FaceTess` per face; the face's normal is the normalized, area-weighted sum of its triangles' cross
       products (they are wound with the front), so thin triangles don't spoil it;
     - rebuilt when `Complex::version()` changes;
     - positions as UberTopo stores them, tile-local: the extractor doesn't add `k.frame.origin`. The object's
       world matrix (`dataWorld()`) carries it, because UberTopo's `ubertopo.complex.newObject` sets the object's
       location to the origin (OQ-S3, UberTopo `e5ea2c3`). This matches the complex's `Spatial`, so the
       renderer's bounds and the scene's agree;
     - temporary: the render-geometry capability (A3, then UberTopo's render tessellation, B3) replaces it, and the
       source's interface has that capability's shape, so the change is local ("For forge-planner" below).
   - camera and lights from the render call's settings until C3's blocks exist.
3. **The renderer** (`render/`) draws a render world into targets and reads them back. Above webgpu.h, in S4's
   design:
   - **Resources:** one vertex and one index buffer per mesh, rewritten in its changed ranges; a new buffer when it
     grows, which bumps the version of the lists that use it. Explicit `Destroy` on every buffer and texture.
   - **Draw lists:** one retained list per material pipeline, with an id and a version, culled as a whole against
     the view by world bounds. A render bundle is built from a list and kept, keyed by (list, pass layout, view),
     until the list's version changes. The version also changes when an object is added to or removed from the
     list (its `firstInstance` slots move) and when the object buffer is replaced (bind group 2 changes). Before
     a bundle is executed, the resources it uses are checked against the destroyed set; a destroyed buffer in a
     submit fails the whole submit (checked by the pressure test).
   - **Bindings by frequency, with fixed layouts:** group 0 the view, group 1 the material, group 2 the objects.
     - Each group's layout is fixed: every entry the group can hold, visible to vertex and fragment. The layouts
       of every pipeline's reflection are checked against them, so one bind group serves every pipeline. (WebGPU
       doesn't treat layouts that differ in visibility as compatible, and per-pipeline layouts made from use,
       as `gpu::ProgramLayout` does, would need a bind group per pipeline.)
     - One view bind group per view: main, prepass, shadow.
     - The objects: one storage buffer of per-object data, indexed by `instance_index` through `firstInstance`
       (checked: bundles with `firstInstance` see the buffer's rewritten contents).
     - Only changed objects are written. Matrices are relative to the camera's origin in float, so a camera move
       rewrites every object; a camera move that keeps the origin (a rotation, a zoom) rewrites none.
   - **Pipelines** are made with `CreateRenderPipelineAsync` and have a state: pending, ready, failed. A list
     whose pipeline isn't ready is drawn with the fallback material; a failed one is reported in the frame's
     result and drawn with the fallback. An offscreen render waits for pending pipelines with `WaitAny` (with a
     time limit), because a still image must be complete. (Checked: 12 ms on WARP; a failure arrives as a
     validation status in the callback, not as an error-scope error.)
   - Shader modules are made inside an error scope, so Tint's errors are caught, not left uncaptured.
   - **Labels** on every resource, a debug group per list.
   - **Ownership:** one renderer per process, made on the first render, holding the device; per-host state
     (meshes, lists) lives in a render cache owned by the Host and dropped with it. At process exit the caches
     go first, then the device, then the DLLs stay loaded.

## The frame
1. **Shadow pass:** the sun's orthographic view fitted to the world bounds of the receivers in the main view's
   frustum, extended towards the sun to the bounds of every object, so casters outside the view still cast. Into
   `depth32float` (2048²), with depth bias and slope bias in the pipeline; 3×3 PCF with a comparison sampler in
   the shading. A large receiver in view lowers the texel density; cascades are later work.
2. **Prepass** (one sample, since `r32uint` can't be multisampled): reversed depth `depth32float` (cleared to 0,
   compare greater), linear view depth `r32float`, world normals `rgba16float`, ids `r32uint`. 16 bytes a sample,
   inside the default `maxColorAttachmentBytesPerSample` (32). Id 0 is the background.
3. **Main pass:** 4× MSAA `rgba16float` color with its own reversed depth, resolved. PBR: sun with shadow, point
   lights, image-based lighting by the split sum.
4. **Post:** exposure, a tone map (ACES fitted, with Reinhard kept as an option for tests), sRGB encoding, into
   `rgba8unorm` for the PNG. The tone-mapped floats are kept for tests (`rgba16float`, before encoding).
5. **Readback** of the targets asked for, rows padded to 256 bytes, through a ring of staging buffers; the frame
   completes on the map callbacks.

**Image-based lighting** (computed once per environment, by compute shaders, cached by the image's hash):
- The HDR image is clamped to 65504 on upload (rgba16float's largest finite value), so a bright sun doesn't become
  infinity in every mip. The device asks for the adapter's `maxTextureDimension2D`, and an image larger than
  that is downsampled on the CPU.
- The equirectangular image to a cube (`rgba16float`, 512² a face, written by compute through a 2D-array view, then
  viewed as a cube), with a mip chain made by the renderer (WebGPU has none built in).
- A GGX-prefiltered cube (mips by roughness, importance sampled, a fixed sample count).
- Diffuse irradiance as 9 spherical-harmonic coefficients, computed on the CPU from the equirectangular image
  (WGSL has no float atomics for a GPU reduction, and it's done once per environment).
- The split-sum lookup table, `rgba16float` 128², computed once per process (rg16float can't be a storage texture
  without `TextureFormatsTier1`, and Slang's WGSL falls back from it).
- A constant environment is uploaded as a constant image and goes through the same path.
- A Radiance `.hdr` reader in forgedcc (RLE scanlines); no third-party image library is needed for it.

**Output files:**
- PNG through `stb_image_write` (vendored, public domain, in forgedcc only). Its translation unit is compiled with
  warnings off and `_CRT_SECURE_NO_WARNINGS`, and with `STBIW_WINDOWS_UTF8` so UTF-8 paths open.
- PFM for HDR, depth and normals (forgedcc's own writer, as in S2).
- Ids: a raw file of `uint32` (the main output for agents), and a PNG for viewing with the low 24 bits as RGB and
  alpha 255. The result carries the table from id to object.

## Shaders
- Slang modules in `source/forgedcc/render/shaders/`: `brdf.slang` (S2's stable GGX), `lighting.slang`,
  `mesh.slang` (vertex, prepass, main), `shadow.slang`, `ibl.slang` (compute), `post.slang`.
- **They are compiled into the binary:** the build turns each `.slang` file into a string in a generated `.cc`,
  and the Slang session gets an in-memory file system (`SessionDesc::fileSystem`, an `ISlangFileSystem`) that
  serves them by name, so `import brdf;` works with no files beside the addon. Slang asks for `X.slang-module`
  before `X.slang`; the file system answers "not found" to the first. (Checked with a chain of three imports.)
- Compiled once per process, on first use. S2 measured 63 ms for pbr_main in a new session.
- S2's shader rules apply: no early return before an implicit-derivative sample; `DepthTexture2D` for comparison;
  no `bool` or `half` in uniforms; a field's binding is its own offset. New rule from the pressure test: storage
  textures are write-only `WTexture*` with a `[format(...)]`; `rgba16float` can't be read-write. From step 1: a
  `WTexture*` has no subscript in Slang 2026.23, so it's written with `.Store(coord, value)`.

## The script API
- `forgedcc::render(host, settings) -> RenderResult`:
  - settings: width, height, camera (or "frame all", which places a camera on the render world's bounds), lights
    and environment, exposure, which outputs, and the file paths for each;
  - result: a status, the adapter used, the id table, the frame's times, the counts (objects drawn, objects
    written, lists, bundles re-encoded, bytes uploaded, pipelines pending or failed), and the warnings Dawn logged.
- The adapter: `FORGEDCC_ADAPTER=warp|hardware` in the environment, read on the first render; WARP if unset, so
  results are the same everywhere unless asked. ctest runs the GPU tests on WARP, and again on hardware where
  there is one (as S2's probe does).
- The host gets a scene: `addBox` makes an `Object` with the complex as its data, in the document's scene, so the
  evaluated scene has something to draw. (This is host code, forgedcc's own.) It makes the object with
  `ubertopo.complex.newObject`, not `core.object.new`, so the object's location is the complex's frame origin.

## Steps
Each step ends with its tests passing on WARP locally and on CI, and on the RTX 5050 locally. Tests compare
floats read back from the targets, never the 8-bit PNG (its step is 3.9e-3).
1. **gpu/, new code with its own tests** (the spike had little of it):
   - reflection and layouts learn storage textures (kind, format, access) and fixed per-group layouts checked
     against reflection;
   - async pipeline creation with states; shader modules inside an error scope;
   - texture upload of any size, with padded rows; mip generation by a render pass per level;
   - a readback ring of staging buffers;
   - shaders embedded and served from memory;
   - S2's probe keeps running on the moved code.
   - Tests: an uploaded 300×200 image reads back exactly; the mips of a constant image are the constant and a
     checkerboard's last mip is its mean; a failing pipeline arrives as failed; three frames in flight read back
     in order.
2. **The render world and test geometry.** Procedural meshes (box, UV sphere, plane) in `render/testing/`.
3. **The main pass** with a constant environment and the fixed material, no shadow, no MSAA, Reinhard: a box and a
   sphere on a plane at 512².
   - Test: interior pixels of flat faces against C++'s shading of the same face (exact normal, same light, the same
     split-sum lookup values read back from the GPU's table) to 2e-3, on the tone-mapped floats.
4. **The prepass outputs.**
   - Tests: ids at known pixels and the id table; linear depth against the analytic depth of flat faces to 1e-5
     relative, beyond a shift of 1/256 pixel along the depth's gradient (rasterizers snap vertices; "Step 4,
     done"); normals of flat faces exact to 1e-3.
5. **The shadowed sun.**
   - Tests: points deep in the shadow and in the light, chosen analytically as in S2 (nothing within the PCF
     kernel's reach of an edge is tested); lit pixels of the plane outside the penumbra within 1e-3 of the lit
     value (no acne); a caster outside the view casts its shadow into it.
6. **Image-based lighting.**
   - Tests: the lookup table against C++'s numerical integration of the same estimator, at 16 texel centres, to
     2e-3; a constant image's prefiltered cube equals the constant at every mip to 1e-3 relative; the irradiance
     of one bright hemisphere against π(1+z)/2; an image with values above 65504 gives finite results.
7. **MSAA and the ACES tone map.** Test: resolved interior pixels, tone-mapped with Reinhard, match step 3's to
   1e-3; edges are not tested. Then ACES is the default.
8. **The renderer's rules,** each with a test that counts:
   - a second frame with nothing changed re-encodes no bundle and writes nothing;
   - moving an object writes that object's slot only and re-encodes nothing;
   - moving the camera without moving its origin writes nothing; moving the origin writes every object;
   - editing a mesh's positions uploads its changed range and re-encodes nothing; growing it re-encodes its list;
   - adding and removing objects re-encodes the lists they're in, and the ids stay right;
   - growing the object buffer re-encodes every list;
   - a material whose pipeline fails (a test hook gives it invalid WGSL) draws with the fallback, the frame
     reports it, and the rest is unchanged;
   - destroying a mesh drops it from its list, and the next frame's submit succeeds;
   - every frame's error scopes are empty and the uncaptured-error list is empty.
9. **The scene and the script.** The host's scene; the extractor with the complex's geometry source;
   `forgedcc::render`; the Node smoke test renders a box with "frame all" and checks the id output (the box's id
   at the center, the background at the corners), the id table, and that the PNG exists.
10. **Times** on WARP and the GPU: a first frame (cold, with pipelines and IBL), a second frame unchanged, a frame
    after moving one object, for 1, 100 and 1,000 boxes at 1024². Reported, not judged against a limit.
11. **Outcome** in this plan, and what changes in the strategy, to forge-planner.

## Progress
### Step 1, done (2026-12-01)
- **What's in `source/forgedcc/gpu/`:**
  - The reflection knows storage textures (format from `[format(...)]`, access), sample types (float, uint, sint,
    depth) and every view dimension. `ProgramLayout` makes layouts for them.
  - `FixedLayout`: bind group layouts given by hand, and `check(program, entryPointMask)`, which names each binding
    that's missing, of another kind, format or sample type, or not visible to a stage that uses it.
  - `PipelineSet`: pipelines made with `Create*PipelineAsync`, each pending, ready or failed, and `waitAll`.
    `createModule` and the synchronous helpers moved here from the spike, which now calls them.
  - `uploadTexture`, `MipGenerator` (a render pass per level and layer, from the embedded `mips.slang`),
    `ReadbackRing`.
  - `EmbeddedFiles` and `ShaderCompiler::newSession(files)`, an in-memory `ISlangFileSystem`.
    `cmake/ForgedccEmbed.cmake` turns `.slang` files into a generated `.cc`, rebuilt when they change.
  - The device asks for the adapter's `maxTextureDimension2D`.
- **Tests:** `forgedcc_gpu_tests` (`tests/gpu/`), five cases, each on WARP (`gpu_<case>`, required by
  `tools/s3.mjs`) and on the hardware adapter (`gpu_<case>_hw`, skipped where there is none). All pass on WARP and
  the RTX 5050, built with clang-cl and MSVC. S2's probe and the Node smoke test pass on the moved code.
  - reflection: a chain of three imports from memory; storage, uint, cube and array bindings; a fitting layout,
    and four that don't, each refused by name; the compute shader writes a write-only `rgba16float` texture and
    increments a read-write `r32float` one.
  - upload: 300×200 `rgba16float`, `rgba8unorm`, `r32uint` and `r32float` read back byte for byte; a region of mip 1
    of layer 2 of an array, with the rest still zero; a wrong size is refused.
  - mips: every level of every face of a cube of constants is its constant; a checkerboard's last level is 0.5; a
    texture without `RenderAttachment` is refused.
  - pipelines: two async pipelines ready and one failed with a validation message; one bind group from one fixed
    layout serves two pipelines that use different subsets of it (the claim left unverified by the pressure test);
    bad WGSL is a Status and leaves no uncaptured error.
  - ring: four frames through three slots, the fourth waiting for the first mapping, arrive in order with their
    own data; a fourth copy while three are unsubmitted is refused.
- **Found:**
  - `wgpuQueueWriteTexture` takes rows of any length: the 256-byte alignment applies to buffer-texture copies only.
    Uploads aren't padded; readbacks are.
  - Futures from `WGPUCallbackMode_AllowProcessEvents` can be waited on with `WaitAny` too, so the pipeline set and
    the ring both poll and wait.
  - The mips are 2×2 means read with `Load`, so formats that don't filter (`r32float`) work; they are exact means
    for sizes that are powers of two. Odd sizes read the edge texel twice, which is enough for IBL's cubes (512²).

### Step 2, done (2026-12-01)
- **What's in `source/forgedcc/render/`** (the library `forgedcc_render`, which needs no GPU):
  - `world.h`: `RenderMesh`, `RenderMaterial`, `RenderObject`, `RenderCamera`, `RenderLights` (`SunLight`,
    `PointLight`, `Environment`) and `RenderWorld`, as "The shape" describes. Each has `validate()`, which names
    what's wrong: indices out of range, normals not unit length, positions outside the bounds, ids that are zero
    or repeated, a missing mesh, a matrix that isn't finite, material values outside 0 to 1, a camera without
    0 < near < far, more than 16 point lights, an environment image of the wrong size.
  - `worldBounds(local, matrix)`, exact by Arvo's method, and `RenderWorld::bounds()`.
  - `mat4.h`: `Mat4d`, column-major as `ObjectEval::dataWorld()`, so the scene's matrices are copied, never
    transposed. (Step 3: the GPU gets them row by row, as Slang's `mul(M, v)` reads them; S2's rule.) litestl's `Matrix` isn't used: which index is the column isn't clear from its code
    (`operator*(Vec)` reads `mat_[i][j]` as row i, while coredcc's `matrix.cc` fills `basis[column][row]`), and a
    plain array copies straight into a GPU buffer.
  - `testing/meshes.h`: `makeBox` (flat normals, 24 vertices), `makeUvSphere` (smooth normals, one vertex a pole)
    and `makePlane`.
- **Conventions, fixed here:** the world is right-handed with z up; front faces are counter-clockwise from the
  side the normal points to; light directions are the way the light travels; colors are linear. An object's id
  is a nonzero `uint32` (the id output's value; 0 is the background); a mesh's id is a nonzero `uint64`.
- **Tests:** `forgedcc_render_world_tests` (`tests/render/`), four cases, `render_world_<case>`, labelled
  `render`, required by `tools/s3.mjs`; they pass built with clang-cl and MSVC. Flipping the box's winding makes
  `meshes` fail, as it should.
  - mat4: the order of products, column-major storage, a right-handed rotation, orthonormality.
  - bounds: empty stays empty; a moved, scaled box; a rotated, scaled, moved box against its eight corners to
    1e-12; a cube turned 45° about z is √2 wide.
  - meshes: every triangle faces the way its vertices' normals do; the box's volume is 48 for half sizes 1, 2, 3
    and its area-weighted normals sum to zero; each box face's normal is exactly its triangles' direction; every
    sphere vertex is the radius from the centre, with the normal along it; the sphere's volume is just under
    4/3 πr³; the plane faces +z.
  - validate: a valid world passes, and each of 20 broken ones is refused with its reason.

### Step 3, done (2026-12-02)
- **What's new:**
  - `render/view.h` (no GPU): a camera's matrices relative to its origin, with reversed depth for both
    projections; `relativeTo`, `normalMatrix`, `lookAt`, and `pixelRay`, the ray through a point of the image.
  - `render/gpu_data.h` (no GPU): `GpuView`, `GpuObject`, `GpuPost`, mirrors of `shaders/frame.slang` with their
    sizes checked, and how they're filled.
  - `render/cache.h`: `RenderCache`, one host's mesh buffers and object buffer. In this step a mesh is uploaded
    whole when its version changes and every object is written each frame; step 8 makes both incremental.
  - `render/renderer.h`: `Renderer`. `init()` compiles the shaders from memory, checks them against the three
    fixed layouts (main, post, lookup table), starts the pipelines and computes the lookup table. `render()`
    draws the main pass into `rgba16float` with reversed `depth32float` (one sample, back faces culled), then post
    (exposure, Reinhard) into tone-mapped `rgba16float` and sRGB `rgba8unorm`, and reads both back.
  - Shaders: `brdf.slang` (S2's), `frame.slang` (the structs; not in the plan's list), `lighting.slang`,
    `mesh.slang`, `post.slang`, and `ibl.slang` with the split-sum table (128², 1,024 Hammersley samples).
- **Tests:**
  - `render_world_view` (no GPU):
    - `lookAt` gives a rigid, right-handed frame aimed at its target;
    - reversed depth is 1 at the near plane and 0 at the far one, for both projections;
    - a pixel's ray projects back onto that pixel to 1e-9, at three distances, on a 640×360 image;
    - the normal matrix stays perpendicular to a sheared surface;
    - the GPU copies are stored in rows and relative to the origin.
  - `render_lut`: every texel is finite and positive; A + B ≤ 1; the smooth, head-on corner gives back nearly
    everything, with B near zero; B grows at grazing angles. (The comparison with C++'s integration is step 6.)
  - `render_main`, at 512²: a plane, a box, a gold sphere, and a metal box rotated and then scaled unevenly, so
    its faces are sheared; a sun, a point light, and a constant environment.
    - The pixels compared are those whose ray in C++ (`tests/render/reference.cc`, the shaders' formulas again
      in double, with the GPU's own lookup table) hits a flat face that the rays 1.5 pixels around also hit. The
      sphere is excluded.
    - Pixels compared: 5,129 on the plane, 1,316 on the box, 189 on the metal box, and 2,802 of background.
    - The worst difference is 4.2e-4 on WARP and on the RTX 5050, against the 2e-3 allowed. The sRGB output is
      within 1.5/255.
  - Built with clang-cl and MSVC, and run on WARP and on the RTX 5050.
  - Two deliberate breaks were caught. Shading the normals with the model matrix fails at 1.0e-2. Before the box
    was sheared, that same break went unseen: an axis-aligned scale doesn't change a box's normals.
- **Found:**
  - Slang's WGSL target honours `[[vk::binding(binding, group)]]` on global parameters. Group 1 can be left
    empty (the fixed material has nothing in it), and the fixed layouts check that it is.
  - `SV_InstanceID` becomes WGSL's `instance_index`, which counts from `firstInstance`. Each object reads its
    own slot: the objects' four different materials all match.
  - A vertex struct's fields get locations in order: position 0, normal 1.
  - Test images go to `c:/dev/artifacts` (the owner's rule, through forge-planner), e.g.
    `render-main-warp_forgedcc_forgedcc-1_2026-12-02.png`.

### Step 4, done (2026-12-02)
- **What's new:**
  - The prepass, in `renderer.cc`: the same vertex shader, then `prepassFragment` (`mesh.slang`) into linear
    view depth (`r32float`), world normals (`rgba16float`, w 0) and ids (`r32uint`), one sample, with its own
    reversed `depth32float`. Everything is cleared to 0, so the background is 0 in all three.
  - Linear depth is `dot(relative position, forward)`, the distance along the camera's view direction.
    `GpuView` gains `forward`, the camera's −z (672 bytes now).
  - `FrameSettings::outputs` (`OutputSet`) says which outputs are read back: display and tone-mapped by default,
    depth, normals and ids on request. The prepass runs only when one of its outputs is asked for.
  - `FrameOutputs` gains `depth`, `normal`, `id` and the id table, `ids`: each drawn object's id and `source`, in
    the world's order.
  - The readback ring has five slots, one for each output. Every ticket is taken, even after a failure.
  - `render()` is split into `encodePrepass`, `encodeMain` and `encodePost`, which share `drawObjects`.
- **Tests:**
  - `render_world_view` checks that `GpuView::forward` points along the camera's −z axis.
  - `render_prepass`, on the main test's scene, at every interior pixel of the same grid (the rays 1.5 pixels
    around hit the same face, the sphere, or nothing):
    - ids: plane 5,129, box 1,316, sphere 689, metal box 189, background 2,772, none wrong;
    - the id table has the four objects with their sources;
    - depth on the flat faces (6,634 pixels): worst 4.8e-5 relative, which is a shift of 0.0023 pixel, and
      -1.4e-6 beyond the 1/256-pixel allowance;
    - normals: worst 4.9e-4 per component (half floats);
    - the background is 0 in depth and normals.
  - Built with clang-cl and MSVC, and run on WARP and the RTX 5050, with the same figures on both.
  - A deliberate break was caught: depth scaled by 1.00003 fails, at 2.9e-5 beyond the allowance.
  - Images: `render-prepass-ids-warp_…` and `render-prepass-normals-warp_…` in `c:/dev/artifacts`.
- **Found, and how the plan changed:**
  - The plan's test, "linear depth against the analytic depth of the plane to 1e-5 relative", doesn't hold on
    steep faces. D3D12 rasterizers (WARP and the RTX 5050 alike) snap vertices to 1/256 pixel, which moves a face
    by up to about 1/512 pixel. Where the depth changes 0.1 a pixel, as on the box's side seen edge-on, that is
    4.8e-5 relative.
  - The test now allows a shift of 1/256 pixel along the depth's gradient (traced in C++), plus 1e-5 relative.
    A half-pixel error, or a wrong view direction, still fails by orders of magnitude.
  - It checks every flat face, not five pixels of the plane. The plane alone stays within 7.5e-6.

### Step 5, done (2026-12-02)
- **What's new:**
  - `render/shadow.h` (no GPU): `fitShadow` and `boundsInView`.
    - The receivers are the objects whose world bounds aren't wholly outside one plane of the view's frustum.
    - The map is square across the sun, over the receivers' bounds seen from the sun, with 4 texels of margin.
    - Its depth runs from the receivers' far side to the nearest point towards the sun of every object over the
      square, so a caster outside the view still casts. Reversed, and relative to the camera's origin.
  - The shadow pass, first in the frame when the sun is shadowed and something can receive: the meshes'
    vertex shader with the sun's view, no fragment shader, into `depth32float` (2048² by default,
    `FrameSettings::shadowMapSize`). No culling, so open meshes cast. Bias −16 and slope bias −3, away from the
    sun.
  - Group 0 gains the shadow map and a comparison sampler (`GreaterEqual`). The shadow pass binds a 1×1 depth
    texture in the map's place, since a pass can't sample what it draws into.
  - `lighting.slang`'s `sunVisibility`: 3×3 taps a texel apart, each a bilinear comparison, which multiplies the
    sun. `GpuView` gains the map's matrix and settings (752 bytes).
  - `FrameOutputs::shadow` reports the fit used.
- **Tests:**
  - `render_world_shadow` (no GPU):
    - which objects are in view: in front, behind, far to one side, and an empty box;
    - each receiver's corners fall inside the margin, and the square is fitted, not loose;
    - a caster behind the camera, towards the sun, is in the depth range, nearer the sun than the receivers;
    - depth runs along the sun at 1/span a unit, and a texel is `texelWorld` across;
    - no fit when the sun isn't shadowed or nothing is in view.
  - `render_shadow`: the main scene with the sun shadowed, plus a pole outside the view whose shadow falls in.
    - A pixel is tested when every point of its face within 6 texels of it, seen from the sun, agrees in C++:
      all lit or all shadowed. The filter reaches 2 texels and the bias about 3 more.
    - 5,468 pixels deep in light (4,743 on the plane) and 195 in shadow (45 from the pole). Worst difference
      4.2e-4 against 2e-3, and the lit plane within 4.2e-4 against 1e-3 (no acne). The same on WARP and the RTX 5050.
    - `render_main` turns the sun's shadow off and is unchanged.
  - Built with clang-cl and MSVC; the full S3 run passes.
  - Two deliberate breaks were caught. With no bias, the lit plane is off by 0.12 (acne). Without the depth
    range's extension towards the sun, the pole casts nothing, and its shadow's pixels are off by 0.20.
  - Images: `render-shadow-warp_…` and `render-shadow-rtx5050_…` in `c:/dev/artifacts`.
- **Found:**
  - The first fit test compared the corners of the receivers' union box with the map. Seen from the sun, that
    box is wider than the union of each receiver's own box, which is what the map covers. The test now checks
    each receiver.

### Step 6, done (2026-12-02)
- **What's new:**
  - `render/environment.h` (no GPU):
    - `readHdr`: Radiance `.hdr` files, with flat or run-length scanlines, in the standard orientation only.
      `readHdrFile` takes UTF-8 paths.
    - `prepareEnvironment`: clamps to 65504 (infinity too), and rejects NaN and negative values, naming the pixel.
      A constant environment becomes an 8×4 image and takes the same path. The image is halved until it fits
      `maxTextureDimension2D`, and is stored as half floats.
    - `projectIrradiance`: nine harmonics, from the clamped image at full size. Each pixel is integrated exactly
      over its patch of the sphere, so a constant or a hemisphere comes out exact. Directions are z up; the
      image's u runs from −x through +y, and its v down from +z.
    - `environmentHash`: covers the kind, the image or the constant, but not the intensity.
  - `render/ibl.h`, `EnvironmentLighting`:
    - The environment cube: 512² per face, `rgba16float`, with a full mip chain. `equirect.slang` writes level 0
      through a 2D-array view, and `gpu::MipGenerator` makes the rest.
    - The prefiltered cube: 128² per face, with 5 levels for roughness 0, 0.25, 0.5, 0.75 and 1. `prefilter.slang`
      takes 1024 GGX samples per texel, with the view along the normal. Each sample reads the environment cube at
      the mip that matches its share of the lobe, with Křivánek and Colbert's +1 bias.
    - Both cubes are made again only when the hash or a size changes. `FrameSettings::environmentSize` and
      `specularSize` are powers of two from 8 up.
  - Shading: the prefiltered cube along the reflection, at lod = roughness × 4, with the lookup table. The diffuse
    is the harmonics through Lambert, and the intensity is applied in the shader.
  - `GpuView` (960 bytes) gains `invViewProj` and the nine coefficients. Group 0 gains both cubes, at bindings 5
    and 6. The linear sampler now filters between mips.
  - The background: a triangle at depth 0 after the meshes, drawn with `GreaterEqual` and no depth write, where
    nothing else was drawn. It shows the environment cube along each pixel's ray, unprojected through
    `invViewProj`, so it works for both projections.
  - `gpu::compileForLayout` (moved from the renderer) and `Mat4d::inverted`.
  - The renderer's GPU tests were split: shared helpers in `tests/render/harness.h` and the scene in `scene.h`.
- **Tests:**
  - `environment_hdr`, `_sh`, `_fit` and `_prepare` (no GPU):
    - `.hdr`: run-length and flat files, and the largest RGBE value. Seven refusals: not a `.hdr` file, an XYZE
      format, another orientation, a zero size, an unended header, a truncated file, and a run too long or of
      zero. Also a missing file, and a file with a non-ASCII name.
    - Irradiance at 200 normals:
      - one bright hemisphere against π(1 + z)/2: 4.1e-14;
      - a constant: 3.8e-8;
      - a linear sky against π a + (2π/3) M n: 8.7e-6.
    - Halving, odd sizes, and half floats (ties to even, subnormals, 65520 to infinity).
    - The clamp, NaN and negative refusals, and the hash.
  - `render_lut`: the table against the same estimator in C++ at 16 texel centres: 4.1e-4, against a limit of 2e-3.
  - `render_ibl_constant`: every level of both cubes holds the constant, to 8.5e-4 relative (limit 1e-3). The
    cubes aren't made again for the same frame or for a new intensity. They are made again for a new color or a
    new size, and a size that isn't a power of two is refused.
  - `render_ibl_image`, a sky linear in the direction, L = a + M d, as a 1024×512 image:
    - The environment cube against L at each texel: 7.3e-4 (WARP) and 4.8e-4 (RTX 5050).
    - Each prefiltered level against a + s·M m, where m is the estimator's mean direction in C++ and s is a blur
      factor fitted for the level. Leftover error at most 1.7e-3 (limit 2e-3). Blur from 0.9993 at roughness 0
      to 0.981 at roughness 1; the test requires at least 0.97.
    - The scene against the C++ shading with the exact irradiance and the fitted levels, and the background
      against L: 7.0e-4 (limit 2e-3).
  - `render_ibl_bright`: a sun of 10⁶, the float's largest value and infinity. Every cube level and every pixel is
    finite, and the sun stays in the cube as 65504.
  - `render_main`, `_prepare` and `_shadow` are unchanged.
  - Three deliberate breaks were caught:
    - one cube face flipped: `ibl_image`'s cube and level checks fail;
    - the diffuse without its 1/π: `render_main` is off by 0.15;
    - no clamp: `ibl_bright` has 35,964 non-finite pixels, and `environment_prepare` fails.
  - Images: `render-ibl-warp_…` and `render-ibl-rtx5050_…` in `c:/dev/artifacts`.
- **Found:**
  - **The prefilter's sample count sets its blur.** A sample reads the mip whose texel covers its share of the
    lobe. With few samples those texels are large, and they blur the sky, shrinking its directional part.
    - At roughness 1, with 64 samples, the sky's directional part keeps 0.78 of its size, and the levels were off
      by up to 5.9e-2.
    - With 256 samples it keeps 0.93, and with 1024 it keeps 0.98.
    - 1024 costs 0.7 s on WARP and 0.07 to 0.1 s on the RTX 5050, once per environment. The test fits the blur,
      so that the prefilter's sampling is tested apart from it.
  - At 1024 samples, the lookup table itself differs from a 65,536-sample one by up to 1.1e-2 in A at the grazing
    column (NoV = 0.004). At the other places among the 16 points it differs by at most 3.3e-3. 4096 samples only halve it at grazing.
    Kept at 1024; the 2e-3 test is against the same estimator, as the plan says.
  - Some first-run sizes for step 10: the cubes, with a 64×64 frame, take 0.70 s on WARP and 0.07 s on the RTX
    5050. An unchanged second frame takes 1 ms.

### Step 7, done (2026-12-02)
- **What's new:**
  - The main pass draws into 4-sample `rgba16float` color and `depth32float`, and resolves into the radiance
    target at the end of the pass; the background is drawn there too. The fragment shader runs once a pixel, at
    its centre. `FrameSettings::samples` is 1 or 4 (4 by default), and anything else is refused. The prepass
    keeps one sample.
  - `ToneMap::Aces`, now the default: Stephen Hill's fit of the RRT and ODT, with its sRGB matrices, clamped to
    [0, 1]. Reinhard stays for the tests that compare shading.
- **Tests:**
  - `render_msaa`: the main scene with 1 sample and with 4, both with Reinhard.
    - Interior pixels (9,406, background included) are identical: a difference of 0, against the plan's 1e-3.
    - 173 edge pixels against the background, 56, 64 and 53 of them with 1, 2 and 3 of 4 samples covered. Each
      matches the mean of its samples to 4.8e-4 (WARP) and 3.4e-4 (RTX 5050), against a limit of 2e-3.
      - The mean takes the face's shading at the pixel's centre on the covered samples, and the environment on
        the rest.
      - Coverage comes from tracing WebGPU's standard sample positions in C++. A pixel counts only when no
        sample is within 0.01 pixel of an edge.
      - With one sample, the same pixels are off by up to 7.5e-2.
  - `render_aces`: the default frame against the C++ shading through the same curve, at 9,406 interior pixels:
    7.1e-4 for the floats (limit 2e-3), and 2.4e-3 for the sRGB bytes (limit 1.5/255). The curve differs from
    Reinhard by up to 0.094 there.
  - `render_main`, `_shadow` and `_ibl_image` now run with 4 samples and Reinhard, and are unchanged.
  - Images: `render-aces-…`, `render-msaa4-…` and `render-msaa1-warp_…` in `c:/dev/artifacts`.
- **Found:**
  - **Two tests took edge pixels as background.** They didn't apply `interior` to pixels whose centre ray missed
    everything. Under MSAA those pixels blend, as they should. Fixed; `docs/debugging.md` has the entry.
  - **`render_ibl_image` took 28 s** after step 6 went to 1024 prefilter samples: it computed the C++ mean
    direction for every texel of every level, twice. Each texel is now computed once, for every third texel
    each way plus every edge row and column. The test now takes 4.8 s and reports the same fit and errors as before.

### Step 8, done (2026-12-02)
- **What's new:**
  - **The cache** (`cache.h`) keeps:
    - mesh buffers across versions: a new version uploads only its changed ranges (all of it when none are
      given); a mesh that outgrows its buffers gets new ones, with a new generation;
    - a slot per object id, kept from frame to frame, with a removed object's slot reused. Each slot's
      `GpuObject` is kept on the CPU, and only slots whose bytes changed are written, in runs of neighbours;
    - one draw list per material program, with the union of its objects' world bounds. A list's signature
      covers each item's slot, its mesh's generation and index count, and the object buffer's generation; a
      new signature is a new version.
  - **Bundles:** each list has one per pass kind (shadow, prepass, main, main with 4 samples). One is encoded
    again when the list's version changes, when the view's bind groups are made again, or when the pipeline it
    uses changes. Each pass culls lists whole against its own view, then executes their bundles; the main pass
    draws the sky after them.
  - **Uniforms:** the view's, the sun's and post's are written only when their bytes change.
  - **Programs:** `RenderMaterial::program` (0 is the fixed material). `Renderer::addProgramForTest(id, wgsl)`
    adds one whose main-pass fragment shader is the given WGSL. A program that is missing, failed or not ready
    draws with the fixed material, and the frame says so in `FrameOutputs::problems` and counts it.
  - **`FrameCounts`** replaces `objectsDrawn`: objects and meshes written, bytes uploaded, lists, lists culled,
    bundles encoded, objects drawn, programs pending and failed.
  - **Split:** the passes and bundles moved to `render/passes.cc`, and the target formats to
    `render/formats.h`. `renderer.cc` went from 32 KB to 27 KB.
- **Tests** (`tests/render/test_rules.cc`, `render_rules_*`): each draws the main scene at 128², changes one
  thing, and draws again with the same cache. It checks the counts, and that the image (display, tone-mapped
  and ids) is byte for byte what a new cache draws of the changed world.
  - `unchanged`: the second frame writes 0 bytes and encodes 0 bundles (the first: 4 objects, 3 meshes,
    55,560 bytes, 1 bundle).
  - `move`: one object moved writes 176 bytes (one `GpuObject`) and encodes nothing.
  - `camera`: turned about its position, it writes only the view (960 bytes); moved, it writes all 4 objects.
    Looking straight up, the list is culled whole and 0 objects are drawn.
  - `mesh`: 100 vertices edited send 2,400 bytes and encode nothing. A finer sphere under the same id, and a
    mesh grown by three vertices with the same index count, each get new buffers and re-encode their list.
  - `membership`: with two lists, adding and then removing an object re-encodes only its list (2 bundles:
    prepass and main). The id image and table show the new id and drop the removed one. A program the renderer
    doesn't have is reported.
  - `grow`: 70 more objects pass 64 slots; the new buffer re-encodes both lists and rewrites all 74 objects.
  - `program`: invalid WGSL fails; its object draws with the fixed material, the frame reports "Material
    program 7 failed, …" with the WGSL error, and the image equals the world with that object on program 0.
  - `destroy`: the sphere and its mesh removed; the mesh's buffers are destroyed, its list re-encoded, and the
    submit succeeds.
  - Every frame's error scopes are checked by `render()`, and the uncaptured errors at the end of each run.
  - S3 in Debug: 319 of 319. MSVC: the 44 render tests pass.
- **Breaks caught:** writing every slot every frame (failed `unchanged`, `move` and `mesh`); leaving the
  mesh generation out of the signature, which kept a bundle on destroyed buffers and failed the queue submit
  (`mesh`, the vertex-only growth).

### Step 9, done (2026-12-02)
- **What's new:**
  - **The document's scene:** each `forgedcc::Host` makes a scene named "Scene" when it's made, outside the
    history, and it is the Context's. `addBox` now also makes the box's object with `ubertopo.complex.newObject`
    (one undoable step). `addBoxAt(h, name, size, x, y, z)` sets the complex's frame origin first, so the object
    is placed there and the positions stay tile-local.
  - **The extractor** (`render/extract/`): evaluates the scene and fills the render world.
    - Objects: members that evaluated Ok, not hidden, whose Live data a geometry source handles, drawn with
      `dataWorld()` and the fixed material.
    - Ids: from 1, kept for the extractor's life and never reused. A RenderObject's source is its object's
      handle.
    - Meshes: one per data block, made again when the source's version moves.
    - `GeometrySource` is the interface the render-geometry capability (A3, B3) will have. The complex's source
      makes T(f) for every live face, with the face's vertices its own and the area-weighted normal. It reports
      faces that don't triangulate as skipped.
  - **"Frame all"** (`render/view.h`, `frameAll`): fits the sphere around the bounds, with a 5% margin, to the
    narrower field of view (or the orthographic height). It looks from `kFrameFrom` (front, right, above), and
    the clip planes hold the sphere.
  - **Output files** (`render/output/`): the picture as an opaque sRGB PNG (`stb_image_write` 1.16, vendored in
    `third_party/stb`, its translation unit compiled with warnings off); depth and normals as PFM; ids as a raw
    `uint32` file and a viewing PNG.
  - **`forgedcc::render(host, settings)`** (`host/render_api.h`):
    - In C++ it is `renderDocument`, because `forgedcc::render` is the namespace; scripts see `forgedcc::render`.
    - Scripts make the settings with `construct('forgedcc::RenderSettings')`. Every member has a default, and
      `lookFrom(eye, target)` sets an explicit camera.
    - The result: the status, the adapter, the counts (the frame's and the extractor's), the times (extract,
      render, write, total), the id table (`ids()`, `objectOf(id)`), `idAt`, `depthAt` and the warnings (the
      frame's problems and Dawn's log since the last render).
    - The process's renderer is made on the first render, with `FORGEDCC_ADAPTER` (`warp` by default, or
      `hardware`). Each document keeps its render state: the extractor, the world and the cache.
- **Tests:**
  - `render_extract_mesh`, `_versions` and `_objects` (no GPU):
    - the box at (100, −50, 20) is 24 vertices and 12 triangles with tile-local positions in [0, 2], and its
      object's matrix carries the origin;
    - every normal is an axis pointing out, and every triangle winds with it;
    - a second extract builds nothing, and a face weight set through `setValueUndo` builds the mesh again;
    - a second object gets id 2 and the first keeps 1;
    - a hidden object is left out with its mesh; shown again, it has its id back.
  - `render_world_frame`: for both projections and both aspects, all 8 corners are inside the image and the
    clip range, and the largest is 0.69 to 0.93 of the half-size.
  - `forgedcc_smoke`, two new cases under plain Node:
    - A box framed at 256×192: the id table is `[1]`, naming the scene's object. The box's id is at the
      centre and 0 at the corners. The PNG has the PNG signature, and the raw ids are 256·192·4 bytes. A second
      render builds no mesh, encodes no bundle and uploads 0 bytes.
    - With an explicit camera on the far box at (100, −50, 20) and a second box at the origin: the far box is
      at the centre, and the depth there is 8·√106/9 (within 0.05).
  - Both pass on WARP and on the RTX 5050 (`FORGEDCC_ADAPTER=hardware`). On WARP the first render takes 1.1 to
    1.3 s, with its pipelines, the IBL and the lookup table; the second, 15 ms.
  - Images: `render-box-{warp,rtx5050}_…` and `render-box-ids-…` in `c:/dev/artifacts`.
  - `render_extract_mesh` also checks the scene's bounds against the extracted mesh's. coredcc rounds its world
    box outward by a few ulps (99.999999999999815 for 100), so the check is containment within 1e-9.
  - S3 in Debug: 323 of 323. MSVC: the 48 render tests and the 6 smoke cases pass.
- **Breaks caught:** an extractor that drops the object's matrix fails the origin case: the far box isn't at
  the centre.
- **Found:**
  - **A list is culled whole,** so a box outside the view, in the same list as one inside it, is drawn too. That
    is the design, and the test says so; cutting lists by space is later work.
  - **A complex is written only through an `EditCommand`** (`setValueUndo`), and moving one vertex of the box
    makes its faces non-planar, which UberTopo refuses. The test changes a face's weight instead.
  - **A stale object file** kept a deliberate break alive after it was restored (`docs/debugging.md`).
- **Departures from the plan:**
  - forgedcc never destroys the renderer or its device, because a document's render state may outlive every point at
    which forgedcc could destroy them. Destroying them would also not unload the DLLs. Each document drops its own cache.
  - **The tone-mapped HDR picture isn't written** (the goal's "optionally the HDR picture (PFM)"); depth, normals
    and ids are.
  - **Whether `Complex::version()` follows the geometry store** was asked, since `complex.h` says it ignores the
    store. ubertopo-1 answered that it needn't ("For ubertopo-1"): every change T(f) can see is a column write.

### Step 10, done (2026-12-02)
- **The tool:** `forgedcc_render_times <boxes> [warp|hardware] [size]` (`tests/render/times.cc`, built with the
  GPU, run by hand). One process for each count, so the first frame is cold. Boxes of 0.8 stand on a square grid
  of step 1. The camera is fixed, framed on the grid once, so moving one box inside its cell changes nothing
  else. Each frame reads back the picture and the ids and writes no files. The move is a datapath write of
  `scene.objects[i].transform.location` through `setValueUndo`.
- **`RenderResult::startMs`** is new: starting the renderer (the GPU DLLs, the device, its pipelines), which was
  counted in `extractMs` before.
- **Times** in milliseconds, 1024², clang RelWithDebInfo, on this machine. "Start" is in the cold frame's total.

  | Adapter | Boxes | Cold (start) | Unchanged | One moved | Uploaded, cold / moved | Adding the boxes |
  |---|---|---|---|---|---|---|
  | WARP | 1 | 1,139 (372) | 30.8 | 31.5 | 2,832 / 2,096 B | 5 |
  | WARP | 100 | 1,127 (353) | 31.0 | 30.9 | 91,536 / 176 B | 13 |
  | WARP | 1,000 | 1,177 (361) | 82.2 | 79.9 | 897,936 / 176 B | 89 |
  | RTX 5050 | 1 | 1,575 (1,395) | 6.9 | 10.8 | 2,832 / 2,096 B | 4 |
  | RTX 5050 | 100 | 721 (620) | 7.7 | 7.7 | 91,536 / 176 B | 13 |
  | RTX 5050 | 1,000 | 796 (652) | 12.4 | 16.1 | 897,936 / 176 B | 93 |

- **What they say:**
  - The cold frame is the renderer starting plus about 0.8 s on WARP (0.1 to 0.2 s on the GPU): the pipelines,
    the lookup table and the environment's cubes. It hardly depends on the scene. The GPU's start varies from
    0.6 to 1.4 s, the driver making its pipelines.
  - Unchanged and one-moved frames are close: the rules hold, with 0 bytes and then one object (176 B) written,
    and no bundle encoded. On WARP they are rasterizing and reading back 1024² (31 ms), plus about 50 ms for
    1,000 boxes. On the GPU they are 7 to 16 ms, mostly reading back the picture and the ids.
  - Moving the only box writes 2,096 B: the object, the view and the sun's view. The box set the world's bounds,
    so the shadow's fit moved with it. With 100 or 1,000 boxes the bounds stay, and only the object is written.
  - The extractor takes 15 ms cold and 2 to 3 ms after for 1,000 boxes: evaluating the scene and checking each
    complex's version.

## For forge-planner
- **What C2 needs of the render-geometry capability (Track A step 3),** so the temporary complex source can be
  swapped for it:
  - triangles as `uint32` indices into per-corner or per-point arrays;
  - positions and normals, in the data block's space, and attribute layers asked for by name with a default fill
    (S4 "Keep" 5);
  - local bounds;
  - a version per block, and the ranges that changed since a version (or "all");
  - callable on the JS thread; the renderer copies what it needs.
- **§8's "the mesh side of that copy is cheap and safe across threads"** holds once the copy is made, but taking
  it writes on the source (`PagedStore::share`), so the copy is made on the owning thread. Worth saying in §5
  "Threads".
- C2 tessellates UberTopo's complex itself until A3 and B3 exist. §8 says the renderer reads geometry through the
  capability; C2's source is a stopgap with the capability's shape.

### A3's plan, §9 (coredcc `6f4d0df`, read 2026-12-03)
Checked against `extract.cc`, `cache.cc` and `world.h`. Right as written: `RenderMesh::version` is already
forgedcc's own counter (`++entry->version`); "both lists empty" is already `RenderMesh`'s "all of it"; `update`'s
unit normals meet `validate`'s 1e-4; meshes are already keyed by the carrying block's handle; `skipped` maps to
`facesSkipped`. Four things to settle before G1:
- **A grown tail.** `GeometryChangeSink::resize` counts vertices and indices past the old sizes as changed
  without listing them. `changedPositions()` and `changedIndices()` must include them as runs. Within a buffer's
  capacity (a mesh that shrank, then grew back), the cache writes only the listed runs, so a tail left out would
  draw old data.
- **Bounds a block gives.** `update` takes them as given, but `RenderMesh::validate` requires every position
  inside them, and the renderer culls draw lists with them. Ask `update` to check that the positions written in
  that fill lie inside the given box, and fail the update if not; or say in §9 that forgedcc recomputes them.
  (Rounding a `Box3d` to floats is monotone, so a box that holds the positions still holds their floats.)
- **An attribute nobody asked for.** If a block reports only `attribute("uv", …)` and the caller asked only for
  `normal`, `changed()` should be false, so the mesh version doesn't move and nothing uploads. §3.5 says such a
  name is ignored; say that `changed()` stays false too.
- **An object that carries its own geometry.** Its coordinates are "the block's own", but forgedcc places a
  mesh with `ObjectEval::dataWorld()`, which coredcc's comment says will gain an offset of the data that the
  object's own `state.world` won't have. Say which of the two applies to an object's own geometry.

forge-planner answered on 2026-12-03 (coredcc `6fd6220`) and added all four to the plan.
- A grown tail is marked as runs in `changedPositions()`, every attribute's list and `changedIndices()` (§3.5).
- A block's own bounds are widened to float, and every position written in that fill must lie inside them or the
  update fails; positions the fill didn't write aren't checked again (§3.3).
- A report of only an attribute the caller didn't ask for leaves `changed()` false (§3.5).
- An object's own geometry is in the data's space, placed with `dataWorld()`, like its `Spatial` bounds and its
  `OverlayDrawable`; a future data offset applies to it too (§3.1).
- Still open before G1: attribute names may become a role plus an optional set name (`uv:detail`,
  `tangent:detail`) instead of the four fixed names, for shading networks with several UV sets (C4). Waiting on
  the owner.

forgedcc's own work when the extractor moves onto `GeometryBuffers` (not for forge-planner):
- The cache writes a mesh's runs onto whatever version it holds. That is safe now, since every mesh is a whole
  rebuild. With runs, `RenderMesh` must carry the version they are relative to, and the cache must write
  everything when it holds another.
- `clearChanged()` only after a sync that succeeded, so that a failed frame's runs add up into the next one.

## For ubertopo-1
- **UberTopo's complex block has no `Spatial`** (`complex_block.h`: "No Spatial in the spike"), so coredcc's
  evaluator gives it empty bounds (evaluator.cc:658-682), and scene picking and `SceneBvh` don't see it.
  - C2 doesn't need it: the renderer bounds the meshes it extracts.
  - Milestone 1's agents query the scene, so it matters there. Track B step 3 lists `Spatial`; this is a note
    that it's the first thing the scene needs, not a new request.
  - **Answered (ubertopo-1, 2026-12-02):** UberTopo `6319048` (branch `delegated-undo`) gives complex blocks
    `Spatial` and `Invalidation`: `localBounds`, domains and `closestElements`, in the tile-local frame like
    this extractor. The scene sees their bounds and `nearestInScene` works; element picking comes later (their
    SP2). Once forgedcc pins it, step 9 can check the extracted meshes' bounds against the scene's.
- **Resolved (UberTopo's OQ-S3, `docs/plans/2026-12-01-complex-spatial.md`; owner, 2026-12-02; UberTopo
  `e5ea2c3` on `delegated-undo`):** UberTopo puts the frame's `origin` into the object's transform.
  - `ubertopo.complex.newObject` (`dcc/complex_object.h`) takes `data` (the complex block), `type`, `name`,
    `parent` and `select`, and runs `core.object.new` with location = the origin, no rotation and unit scale.
    Undo and redo are `core.object.new`'s.
  - `ubertopo.Complex` now has `coredcc.ObjectData` as its parent struct, so `core.object.new` accepts it.
  - Positions, `Spatial` bounds and C2's extraction stay tile-local. A host that calls `core.object.new` itself
    must set the location to the origin, so the host uses the new command (step 9).
  - When coredcc builds its reserved `dataMatrix`, the origin moves there, so children aren't shifted by it.
  - Corrects 6077353, which recorded the answer as "added in the tiles" from a short note.
  - Step 9 checks that a complex with a nonzero origin renders and bounds at its world position.
  - **Checked in step 9:** `render_extract_mesh` finds the scene's bounds for the box at (100, −50, 20) equal to
    the extracted mesh's world bounds, and the Node smoke test renders it at its world position.
- **A question from step 9 (not blocking):** `Complex::version()` ignores the geometry store ("version() itself
  ignores the store", `topo/complex.h`), and `Spatial` keys its cache on 17 stamps instead. C2 rebuilds a
  complex's mesh when `version()` moves. Can an edit change what T(f) gives without moving `version()`? If it
  can, which stamp should a renderer key on until the render-geometry capability (B3) gives one?
  - **Answered (ubertopo-1, 2026-12-02): no; keying on `version()` is safe.**
    - `version()` is the largest of the column groups' stamps, and those come from one process-wide counter, so
      any column write gives it a value never seen before. Everything T(f) reads is in columns: positions, the
      topology, curve and surface refs, `.e.range`, the projection axis and `.g.skeleton_tol`.
    - The geometry store needn't be counted: an entry can't change while a column refers to it, and renumbering
      rewrites the ref columns. `Spatial` drops its entries on the store's version because a freed slot can be
      reused with other content, and its keys compare refs.
    - Compare with `!=`, never `>`: undoing a barrier restores old stamps, so `version()` can go back. The
      extractor compares with `!=`.
    - It's coarse: `version()` also moves for writes that don't change the mesh (a face's `weight`). `Spatial`'s
      17 stamps are for granularity. For a renderer, `version()` is the right key until B3.

## For ubertopo-ee
Feedback on UberTopo's UV plan (`docs/plans/2026-12-02-uv-generation.md`, §4.3, `TessCache`), asked for on
2026-12-02. C2's use of T(f) is temporary, until the render-geometry capability (A3, then B3).
- **How C2 reads T(f) now** (`render/extract/complex_source.cc`): on the JS thread, `FaceTess::build` for every
  live face with a fresh `Skeleton`, whenever `Complex::version()` changes. It uses `points()` (all corners, in
  double), `triangles()` and `corner(t, i)`, and it counts faces whose `build()` is false as skipped. It reads none
  of the cached copies (FrozenCaches, FaceGrid, FaceBvh).
- **One shared `TessCache` would fit**, and would save rebuilding every face after any edit:
  - **Partial updates:** a way to learn which faces changed since a stamp the reader keeps, so the renderer can
    send only their vertex ranges. Even "these faces changed, or all of them" is enough.
  - **Threads:** the renderer will take a copy on the JS thread and read it later on another thread (a render
    thread, in milestone 4). Shared `RcBuffer` pages suit that.
  - **Staleness:** to detect stale data, the renderer only needs one stamp that it can compare with `!=`.
- **Status values:** `NoTess` and `Curved` matter to a renderer. A `Curved` face's T(f) is only an approximation of
  what should be drawn, so it should be reported, not silently drawn flat. The face's normal (area-weighted, from
  the triangles) would be useful next to the triangles, since every consumer that shades computes it.
- **The corner → coedge map:** C2 doesn't need it. A future renderer that draws edges (wireframe, selection) would
  use it.
- **Taken into the UV plan** (ubertopo-b7, 2026-12-02; UberTopo's §4.3, W1 and W1b, OI-UV-5, §13; uncommitted
  there):
  - Per face (W1): a status separating "not built" from `NoTess` (with the reason). `Curved` and `Surfaced` faces
    keep their T(f), flagged as a coarse stand-in. Corner positions, `uint32` triangles local to the face, and
    `tri_off` and `corner_off`, so a block-global index is `corner_off` plus the local one.
  - Copies on the owner's thread. An update writes a new page when the old one is shared, so an older copy is
    never disturbed. One updater; readers get const copies.
  - W1b, after OI-UV-5 is decided: `changed_since(generation)`, read without consuming, listing rebuilt, new and
    deleted faces, or "all"; and a box and an area-weighted normal per face. This is what the render source
    needs to upload only changed faces.
  - For straight-edged faces the render mesh is exactly T(f). UV's flips stay in a private overlay.
  - Whether one cache replaces the others (OI-UV-5) is open. forge-planner wants one in `dcc/`, owned by the
    block, read by `complex_spatial` and the render source.

## Risks
- **WARP's speed:** 1,000 boxes at 1024² with 4× MSAA may be slow on CI. If so, CI renders smaller; the times are
  measured on both.
- **IBL prefiltering on WARP** (compute, 512² cubes, importance sampling) may take seconds. It is cached per
  environment and per process; tests use small cubes.
- A large ground plane stretches the shadow map over a wide area, which leaves few texels for each part of it. This is accepted for C2; cascades or a fit to the visible
  receivers' depth range come later. *They came on 2026-12-26: [four maps by distance](2026-12-26-sun-shadows-on-large-objects.md).*

## Pressure test
One run, by a fresh agent given the plan and the code, with two experiments on WARP and the RTX 5050 (raw
webgpu.h on `forgedcc_dawn.dll`, and Slang 2026.23 with an in-memory file system).

### Survived
- The in-memory `ISlangFileSystem` resolves a chain of imports.
- The prepass formats fit the per-sample limit; `r32uint` can't be multisampled, so the prepass has one sample.
- 4× MSAA `rgba16float` resolves exactly.
- Render bundles with `firstInstance` read `instance_index` correctly and see rewritten buffer contents.
- `CreateRenderPipelineAsync` with `WaitAny`: 12 ms on WARP, 24 ms on the GPU; a failure arrives in the callback.
- Compute writes `rgba16float` cube faces through a 2D-array view, then the texture is viewed as a cube.
- `depth32float` can be copied to a buffer.
- `evaluateScene`, `evaluatedObjects`, `results`, `dataWorld()` as `mat4d`; `newScene`, `newObject`, `Scene::add`,
  `Context::setScene`; `Complex::version()` as a process-wide counter.
- Half-float normals are within 2.4e-4; nine harmonics represent a hemisphere exactly.

### Broke, and what changed
1. **Bounds of UberTopo's complex are empty** (no `Spatial`). → All bounds come from the extracted meshes.
2. **`rg16float` can't be a storage texture** without `TextureFormatsTier1`, and Slang's WGSL falls back from it;
   `rgba16float` can't be read-write. → The LUT is `rgba16float`; storage textures are write-only with a format
   (a new shader rule).
3. **`gpu::ProgramLayout` has no storage textures.** → Step 1 adds them.
4. **Step 1 "moved" code that doesn't exist.** → Step 1 is new code with its own tests.
5. **The object buffer was "written once a frame" and also "nothing uploaded" on an unchanged frame.** → Only
   changed objects are written; camera-origin moves rewrite all; tests for both.
6. **Depth to 1e-5 relative fails with standard depth** (3e-5 to 1.2e-4 at typical ranges). → The output is linear
   view depth in `r32float`, and the depth buffers are reversed.
7. **The constant environment skipped the cube its test checked,** and 1e-3 absolute is under half-float's step at
   5.0. → The constant goes through the cube path; the tolerance is relative.
8. **`stb_image_write` fails `/W4 /WX`.** → Its translation unit is compiled with warnings off.
- Also changed from the report: fixed per-group layouts (per-use visibility breaks bind-group sharing); re-encode
  on added or removed objects and on a replaced object buffer, with tests; the HDR clamp and the texture size
  limit; irradiance on the CPU; casters outside the view; the face normal from the triangles; ids as raw `uint32`
  with an opaque PNG and an id table; a reserved background id; ownership and teardown order; a test hook for a
  failing pipeline; shader modules in an error scope; the adapter chosen by environment.

### Unverified
- ~~That bind groups made with one fixed layout work across pipelines whose shaders use subsets of it.~~ Verified
  by step 1's `gpu_pipelines` on WARP and the RTX 5050.
- ~~The lookup table's accuracy at 2e-3 depends on its sample count; step 6 fixes the count before the test.~~
  Step 6: 1024 samples. The test is against the same estimator; the table's own error is in step 6's "Found".
