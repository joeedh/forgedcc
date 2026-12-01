# S4: What of sculptcore's `gpu/` interface to keep

- Status: draft 1, not yet pressure-tested.
- Date: 2026-12-01.
- Strategy: coredcc `docs/plans/2026-12-01-dcc-host-integration-strategy.md`, §8 ("sculptcore's `gpu/` layer is
  the model for the interface"), §5 ("The window"), §14 (spike S4, Track C2).
- Evidence: `docs/research/2026-12-01-s4-sculptcore-gpu-survey.md`, a read-only survey of sculptcore `d508c0b5`
  and faberforge's WebGPU executor, with file and line for every claim. "Survey §n" below points into it.

## The answer in short
Keep the ideas, not the code. No file of sculptcore's `source/gpu/` or `source/webgpu/` comes into forgedcc.
- The ideas carry the 40–71 ms to 2 ms win in faberforge (survey §2).
- The code is a description layer with no textures, samplers, render targets, index buffers, pipeline state or
  compute, a native backend with known defects, and an executor in another repository that ignores half of it.

## What sculptcore has (survey §1 to §4)
- `source/gpu/` (1,588 lines) describes draws and owns no GPU objects:
  - `Buffer`: host bytes, a dirty byte range, and flags for storage use and for contents written by compute;
  - `DrawCommand`: one non-indexed draw (shader, one buffer per attribute, a vertex range);
  - `DrawBatch`: commands with an `id`, a `version` and per-command bounds;
  - `ShaderDef`: WGSL text, attribute and uniform tables kept by hand;
  - a uniform link pass in three cadences (pipeline, batch, command), used only by its test;
  - `RequestedAttr`: a material asks for attribute layers by name, with a default fill.
- `source/webgpu/wgpu_backend.cc` (549 lines) draws it natively on wgpu-native.
- faberforge's `gpu_batch.ts` (709 lines) draws it on the page: TypeScript reads the live C++ objects through
  bindings, and caches per batch so that it doesn't read them again.
- The defects matter only if the code is kept (survey §7):
  - one uniform buffer per shader, written per command, so commands sharing a shader all get the last write;
  - topology from whether an attribute is named "normal", not from the command;
  - whole-buffer uploads despite the dirty range;
  - broken `Buffer` moves.

## Keep (as design, rewritten)
1. **Retained, versioned draw lists.**
   - A list has an id and a version, and per-command bounds for culling.
   - The executor caches what it derives from a list (on WebGPU a render bundle) and rebuilds it only when the
     version changes.
   - This is what the 2 ms rests on (survey §2, "Why the cache exists").
2. **Push-model uploads of dirty byte ranges.** The producer marks ranges; the executor writes only those.
3. **Buffers written by compute** as an ordinary case: storage usage, and no host upload over GPU-written contents.
4. **Bindings grouped by how often they change:** pass, material, object. That is the link pass's idea, but:
   - the layouts come from Slang's reflection (S2 checks that this works), not from hand-kept tables;
   - per-object data goes into one storage buffer indexed per draw, so a frame writes it once, not once per draw.
5. **A material's attribute request by name, with a default fill.** It becomes the request a material makes of
   the render-geometry capability (§8), with coredcc's types instead of sculptcore's raw mesh-enum integers.
6. **Lessons** (`documentation/lessons-learned-vulkan.md`): a persistent staging buffer for readback, batched
   submits, and profiling the path that is actually live.
7. **Test approaches:**
   - golden images with a tolerance (`tests/webgpu/render.spec.ts`);
   - TypeScript GPU code run under Node on Dawn (`tests/webgpu/replay.mjs`, through the npm package `@kmamal/gpu`).

## Drop
- `GPUManager`'s raw-pointer registry, its observers and producer-owned resources.
- `ShaderDef`, `UniformBindType`, and the std140 packer (scalars, vectors and `mat4` only; no arrays, no structs).
- TypeScript walking live C++ objects through bindings. It is what made the uncached executor cost 40–71 ms.
- `WebGpuBackend` and its fixed state; the Vulkan backend; the WebGL2 executor; `VBO`, `standard_attrs.h` and
  `mesh_drawbatch`.
- sculptcore's compute classes (brush, subdivision stencil): sculpting features, not the renderer's.

## Missing from both, so C2 designs it
- Textures and samplers, with upload.
- Render targets with several outputs: color, depth, normals, ids (§8's extra outputs), and load/store control.
- Indexed draws and instancing.
- Pipeline state in the description: topology, blend, depth, cull.
- Compute in the interface (image-based lighting needs prefiltered maps).
- Readback: image files and picking.
- WebGPU error scopes and device loss.

## Recommendation for C2's interface: one encoder, two executors
- **The renderer records a frame** as a flat command stream:
  - WebGPU-shaped operations (begin and end a pass, set pipeline, set bind group, set vertex and index buffers,
    draw, dispatch, copy) on resource handles;
  - resource creation and destruction, so that both executors keep the same handle table;
  - a list of uploads (handle, byte range, bytes).
- **Retained draw lists are streams too,** each with an id and a version. A frame refers to them. An executor
  keeps what it built from a list (a render bundle) until the version changes.
- **The native executor** runs the stream on Dawn.
- **The page executor** is TypeScript: it gets the same bytes in one N-API call a frame, plus the uploads, and runs
  them on the page's device. No property reads.
- **Handles** are an index and a generation. A destroyed resource is freed after the last frame that used it.
- **Pipelines and bind group layouts** are made from Slang's reflection.
- **Errors:** coredcc `Status` for what the C++ side can check; error scopes around pipeline creation on both
  executors; device loss reported as a `Status` by the next frame.
- **Parity:** the native executor is the reference. A test runs the page executor under Node on Dawn and compares
  its image with the native one, so the two can't drift unnoticed.

### Why not the alternatives
- **A virtual backend interface** (`createBuffer`, `draw`, and so on), forwarded call by call to TypeScript for the
  page. Each call would cross N-API, which is the cost faberforge had to cache away.
- **Native calls Dawn directly, page decodes a stream.** Two paths that can drift; the strategy lists "two GPU
  backends to keep in step" as a risk (§15). With one stream there is one encoder and two thin decoders.
- **The cost of the stream natively:** an encode and a decode a frame, on top of Dawn's own validation. Not
  measured; C2 measures it, and steady-state frames are mostly references to cached lists.

## What this changes in the strategy
- §8: sculptcore's `gpu/` is the model for the interface's **ideas** (retained versioned lists, dirty-range uploads,
  bindings by frequency, attribute requests), not its types. Nothing of its code carries over.
- §5, "The window", says the page backend is "what sculptcore and faberforge do now". **That is not quite right:**
  today TypeScript reads live C++ objects through bindings and caches what it read. No frame is encoded. The 2 ms
  is real, but it comes from the cache, not from an encoding.
- §15's "two GPU backends to keep in step" becomes one encoder, two executors and a parity test.

## Steps
1. The survey (done, `docs/research/2026-12-01-s4-sculptcore-gpu-survey.md`).
2. Pressure-test this recommendation.
3. Report to the owner, and the strategy corrections to forge-planner. C2's plan starts from the recommendation.

## Open questions for C2
- The stream's format: a byte layout decoded with `DataView`, or something generated from one schema for both
  sides. Under NW.js's V8 sandbox an external `ArrayBuffer` fails and N-API copies (survey §2), so the stream
  and the uploads are copied once a frame; their size decides whether that matters.
- Whether the page executor's test can run on Dawn under Node with `@kmamal/gpu` (a third-party npm package, test
  only) or needs headless NW.js.

## Pressure test
Not yet run.
