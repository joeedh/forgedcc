# S4: What of sculptcore's `gpu/` interface to keep

- Status: done. The owner accepted the recommendation on 2026-12-01 (open decision 7 in the strategy, §16).
  Draft 2, revised after one pressure test (record at the end). C2's plan, which builds on it, gets its own
  pressure test.
- Date: 2026-12-01.
- Strategy: coredcc `docs/plans/2026-12-01-dcc-host-integration-strategy.md`, §8 ("sculptcore's `gpu/` layer is
  the model for the interface"), §5 ("The window", "Threads"), §14 (spike S4, Track C2).
- Evidence: `docs/research/2026-12-01-s4-sculptcore-gpu-survey.md`, a read-only survey of sculptcore `d508c0b5`
  and faberforge's WebGPU executor, with file and line for every claim. "Survey §n" below points into it.

## The answer in short
- **Keep the ideas, not the code.** No file of sculptcore's `source/gpu/` or `source/webgpu/` comes into forgedcc.
- **The renderer calls webgpu.h directly.**
  - Natively, the calls go to Dawn, with no layer between them.
  - For the page, a recording implementation of webgpu.h and a TypeScript player come later, with the window
    (milestone 4).
  - This is emdawnwebgpu's pattern, which sculptcore already uses to run its C++ backend in the browser.
- **sculptcore's ideas move into the renderer, above webgpu.h:**
  - retained draw lists with an id and a version, and the render bundles built from them;
  - dirty-range uploads;
  - bindings grouped by how often they change;
  - attribute requests by name.

## What sculptcore has (survey §1 to §4)
- **`source/gpu/`** (about 2,100 lines in `git ls-files`; the survey's 1,588 undercounts) describes draws and owns
  no GPU objects:
  - `Buffer`: host bytes, a dirty range in elements, and flags for storage use and for contents written by compute.
  - `DrawCommand`: one non-indexed draw (topology, shader, one buffer per attribute, a vertex range).
  - `DrawBatch`: commands with an `id`, a `version` and per-command bounds.
  - `ShaderDef`: WGSL text, with attribute and uniform tables kept by hand.
  - A std140 packer. It is used in production; its three-cadence link pass is used only by its test.
  - `RequestedAttr`: a material asks for attribute layers by name, with a default fill.
- **`source/webgpu/`** is a C++ backend on webgpu.h:
  - natively it runs on wgpu-native;
  - in WASM it runs on the browser's WebGPU through emdawnwebgpu (`wgpu_demo.cc`, tested by
    `tests/webgpu/render.spec.ts`);
  - `wgpu_screenshot.cc` renders offscreen and reads back to a PNG.
- **faberforge's `gpu_batch.ts`** draws the description on the page under NW.js. TypeScript reads the live C++
  objects through bindings, and caches per batch version so that it doesn't read them again.
  - It takes the topology from the command, and it has passes with several color targets (it pads unused targets
    with `writeMask: 0`).
- **Defects,** which matter only if the code were kept (survey §7):
  - one uniform buffer per shader, written per command, so the last write wins;
  - topology guessed from an attribute named "normal". `spatial.cc:2827-2834` draws triangles and lines from one
    batch on one shader, so this bites.
  - whole-buffer uploads despite the dirty range, which also read up to 3 bytes past the allocation;
  - broken `Buffer` moves.

## Where faberforge's 2 ms came from (survey §2, the profile of 2026-07-15)
Before, 40–71 ms of main-thread time a frame:
- about 23–38 ms was reading C++ objects through N-API;
- 12–22 ms was 833 identical uniform writes, which is sculptcore's last-write-wins design again, in TypeScript.

After, 2 ms, from four fixes together:
- the per-batch cache;
- uniforms written once per pipeline (7 writes, not 833);
- render bundles;
- culling.

It was measured orbiting one framed object with nothing changing, so no bundle was re-encoded. No measurement
separates the bundles from the rest.

## Keep (as design, in the renderer)
1. **Retained, versioned draw lists.** A list has an id, a version and per-object bounds. The renderer builds
   render bundles from a list and keeps them until the version changes. A bundle is keyed by (list, pass layout,
   view), since a bundle is fixed to its attachment formats and its bind groups.
2. **Dirty-range uploads.** The producer marks ranges, and only those are written. Rewriting a buffer's contents
   does not invalidate the bundles that use it (checked on Dawn), so geometry edits don't re-encode.
3. **Buffers written by compute** as an ordinary case: storage usage, and no host upload over them.
4. **Bindings grouped by how often they change:** view, material, object.
   - The layouts come from Slang's reflection (S2 checks this), not from hand-kept tables.
   - Per-object data goes into one storage buffer, indexed by `instance_index` through `firstInstance`. It is
     written once a frame, and it works inside bundles (checked on Dawn).
   - **Each view has its own bind group:** shadow, main, ids, each cube face. The same buffer is never written twice
     in one submit, which is how last-write-wins came about.
5. **A material's attribute request by name, with a default fill.** It becomes the request a material makes of the
   render-geometry capability (§8), with coredcc's types instead of raw mesh-enum integers.
6. **Several color targets with unused ones masked off** (faberforge), for the normal and id outputs.
7. **Lessons** (`documentation/lessons-learned-vulkan.md`):
   - readback is asynchronous: pipeline it through a ring of staging buffers, not one buffer;
   - batch submits;
   - profile the path that is live.

## Drop
- `GPUManager`'s raw-pointer registry, its observers and producer-owned resources.
- `ShaderDef`, `UniformBindType` and the std140 packer: Slang's reflection gives the layouts.
- TypeScript reading live C++ objects through bindings.
- `WebGpuBackend`'s fixed state and its defects, the Vulkan backend, the WebGL2 executor, `VBO`,
  `standard_attrs.h`, `mesh_drawbatch`.
- sculptcore's compute classes (brush, subdivision stencil): sculpting features, not the renderer's.

## The interface: webgpu.h
### Why
- **Natively there is nothing between the renderer and Dawn:** no encoder or decoder, and a failing call has a
  native call stack.
- **The asynchronous parts are already in the API.** Readback (`MapAsync`), pipeline creation
  (`CreateRenderPipelineAsync`), compilation messages, error scopes and device loss all have futures or callbacks
  in webgpu.h. The renderer is written against them from the start, so the page, where they are asynchronous,
  behaves the same way as native.
- **C2 doesn't need a window.** C2 is headless (milestone 1) and needs only Dawn. The page player is milestone 4's work.
- **A render thread can't call JavaScript** (strategy §5, "Threads"). A recording implementation doesn't need to;
  it queues.

### The page, later (milestone 4)
- A webgpu.h implementation that records calls into a stream, with handle tables, and a TypeScript player that
  issues them on the page's device. Both are generated from the API's machine-readable description (`webgpu.yml`,
  or Dawn's `dawn.json`) for the subset the renderer uses.
- Results return through one channel by request id: map completions, pipeline readiness, compilation messages,
  error-scope results and device loss. They complete the webgpu.h futures on the C++ side.
- The recording side checks what the page would throw on (buffer ranges, mapped sizes), so the player doesn't
  throw partway through a frame and leave the handle tables out of step.
- Uploads: C++ writes into an `ArrayBuffer` that JavaScript allocated (`napi_get_arraybuffer_info`), which avoids
  the copy that external buffers need under NW.js's V8 sandbox. To check under NW.js.
- Device loss and page reload: the renderer recreates its resources, which it can do because it keeps the host
  copies; buffers that compute wrote are recomputed.

### Rules the renderer follows on both paths
These come from places where the page and native differ:
- **Pipelines have a state:** pending, ready or failed.
  - A draw whose pipeline isn't ready is skipped, or drawn with a fallback material.
  - A bundle is re-encoded when its pipeline becomes ready.
  - An invalid pipeline on the page fails the whole submit, which would blank the viewport for a typo in a shading
    network.
- **Resource lifetime:**
  - A resource is destroyed explicitly (`wgpuBufferDestroy`, not only a release).
  - A cached bundle's resources are checked before it is executed. On the page, a bundle that refers to a destroyed
    buffer fails the whole submit (checked on Dawn); natively, a released buffer stays alive while a bundle holds it,
    so native testing alone would never show the fault.
  - Growing a buffer makes a new buffer and bumps the version of every list that uses it.
- **Culling:** per list, not per command inside a list. A list is drawn whole, so its bundle survives camera
  motion. Culling on the GPU with indirect draws inside bundles is a later option; it needs the
  `indirect-first-instance` feature.
- **Labels on every resource and debug groups per list,** so an error on the page can be traced to its source.
- **Limits and features:** the device is requested with the same explicit limits and features on both paths.

## Missing from sculptcore, so C2 designs it
- Textures and samplers, with upload; mip chains and their generation (WebGPU has none built in).
- Cube and array textures, with views per face and per mip, for prefiltering image-based lighting.
- HDR maps as `rgba16float`: `float32` textures aren't filterable without the `float32-filterable` feature.
- Depth as `depth32float` where it is read back: `depth24plus` can't be copied.
- An `r32uint` id target, which can't be blended, filtered or resolved.
- The G-buffer's size per sample: `maxColorAttachmentBytesPerSample` is 32 by default.
- Comparison samplers and depth bias for the shadowed sun.
- MSAA with resolve, except for integer targets.
- Readback rows padded to 256 bytes.
- Indexed draws and instancing; pipeline state per material (blend, depth, cull).
- Compute in the renderer (prefiltering).
- Pipeline caching; timestamp queries for profiling.
- Output for image files: sRGB encoding after the tone map.
- For the window later: the canvas texture as a target that changes each frame (`bgra8unorm` on Windows).

## Parity between the paths (milestone 4)
- The renderer runs natively and through the recording implementation in the same test, and the images are
  compared.
- The player needs a WebGPU under Node, on forgedcc's Dawn pin. `dawn.node` is built from Dawn's own source;
  `@kmamal/gpu` brings its own Dawn, and its 0.2.1, which sculptcore uses, can't render (every texture view is
  invalid), while 1.0.0-8 can.
- A headless NW.js smoke test runs the same stream on Chrome's own Dawn and Tint.

## What this changes in the strategy
- **§8:** sculptcore's `gpu/` is the model for the renderer's **ideas** (retained versioned lists, dirty-range
  uploads, bindings by frequency, attribute requests), not for its types. Nothing of its code carries over.
  - **The backend interface is webgpu.h.** "Two implementations" become Dawn, and a recording implementation for
    the page.
- **§5, "The window",** describes the page backend as "what sculptcore and faberforge do now". We found that parts of this
  description are wrong:
  - faberforge's TypeScript reads live C++ objects through bindings and caches what it read; nothing is encoded;
  - the 2 ms comes from that cache and three other fixes;
  - sculptcore's C++ backend does drive the browser's WebGPU, but in WASM, through emdawnwebgpu.
- **§15's "two GPU backends to keep in step"** becomes one renderer on one API, a generated recording layer, and a
  parity test.

## Pressure test
One run by a fresh agent with the draft and the code, not the survey. It ran experiments on Dawn (through
`@kmamal/gpu` 1.0.0-8 under Node, D3D12).

### Survived
- Every statement about sculptcore's code and defects, with more evidence:
  - the topology defect has a real victim;
  - the whole-buffer upload over-reads.
- faberforge reads live objects and caches per version, and no frame is encoded anywhere today.
- WebGPU facts, checked on Dawn:
  - bundles hold pipelines, bind groups, vertex and index buffers, and indexed and instanced draws;
  - a bundle has no viewport or scissor;
  - pass state is cleared after `executeBundles`;
  - a storage buffer indexed by `instance_index` in the vertex stage works inside a bundle;
  - rewriting a buffer after recording doesn't invalidate the bundle.
- External `ArrayBuffer`s fail under NW.js's V8 sandbox. `@kmamal/gpu` is Dawn and runs on Windows.

### Broke, and what changed
- **The 40–71 ms wasn't all N-API:** 12–22 ms was identical uniform writes. We rewrote the plan's "2 ms" section, which now
  names the source of that figure. It also records that nobody measured bundles on their own.
- **faberforge's executor already supports topology and several color targets.** The plan now lists both under
  what is kept.
- The plan had said that the source has 1,588 lines. We counted about 2,100 lines.
- **Draft 1's own stream was one-way.** Readback, pipeline readiness, compilation messages and device loss are
  asynchronous on the page. Natively they can block, so the two paths would have diverged.
  - **Changed:** the interface is webgpu.h, whose futures carry them, and the page's results return by request id.
- **In these cases the page fails a whole submit, and native doesn't:**
  - a bundle that refers to a destroyed buffer (checked on Dawn);
  - an invalid pipeline.
  - **Changed:** rules for pipeline state, explicit destroy, and checking bundles before use.
- **Bundles against culling, several views and uniform rings:** draft 1's per-command culling and one bundle per
  list contradicted each other, and one camera buffer rewritten for each view is last-write-wins again.
  - **Changed:** culling per list, a bind group per view, and bundles keyed by list, pass layout and view.
- **The parity tool:** `@kmamal/gpu` 0.2.1 can't render, and 1.0 brings a different Dawn.
  - **Changed:** `dawn.node` from forgedcc's pin, plus a headless NW.js check.
- **One staging buffer** contradicted the lesson that readback is asynchronous. **Changed:** a ring.
- **A missing alternative, webgpu.h as the interface:** taken (see "Why").
- **"Missing" lacked the details of WebGPU's formats and limits:** mips, cube views, filterable formats, copyable
  depth, integer ids, attachment bytes, comparison samplers, 256-byte rows, the canvas format. **Changed:** added.

### Unverified
- That Dawn calls its uncaptured-error callback inside the failing call, giving a native call stack.
- Writing into a JavaScript-allocated `ArrayBuffer` from C++ under NW.js.
