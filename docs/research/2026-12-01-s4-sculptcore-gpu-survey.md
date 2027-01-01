# S4 survey: sculptcore's GPU layer (sculptcore d508c0b5, 2026-12-01)

Read-only survey of what exists. It makes no recommendation.

**Path prefixes**
- `sc:` = `C:\dev\sculptcore` (committed tree at d508c0b5).
- `ff:` = `C:\dev\webgl-app-framework` (faberforge).

**Line numbers** are the real line numbers in each file.

## 0. Where the pieces are

The layer is wider than `source/gpu/`.

| Area | Files | Lines |
|---|---|---|
| Frontend description (no GPU handles) | `sc:source/gpu/` | 1,588 |
| Mesh batch producer (toy) | `sc:source/mesh/gpu/` | 133 |
| Main producer | `sc:source/spatial/spatial.cc` and `sc:source/spatial/spatial_gpu.cc` | 608 in `spatial_gpu.cc` |
| Built-in shaders | `sc:source/spatial/shaders/` | 3 WGSL files + `spatial_shaders.cc` (158) |
| C++ WebGPU backend (webgpu.h) | `sc:source/webgpu/` | `wgpu_backend` 117 h + 549 cc; `wgpu_context` 83 + 270; `wgpu_compute` 150 + 739; `wgpu_stencil` 89 + 352; `wgpu_screenshot` 22 + 135; `wgpu_demo` 226 |
| C++ Vulkan backend (same walk, older) | `sc:source/vulkan/` | `vk_backend` 147 h + 631 cc; also `vk_compute`, `vk_normals`, `vk_overlay`, `vk_swapchain`, `vk_context`, `vk_screenshot` |
| Generated TS binding types | `sc:typescript/sculptcore/gpu/*.ts`, `sc:typescript/sculptcore/mesh/gpu/MeshBatchManager.ts` | 17 files, 21–53 lines each, all "auto-generated" |
| TS executor in sculptcore | `sc:typescript/api/gpuExecutor.ts` | 273 |
| Live WebGPU executor | `ff:addons/builtin/litemesh/src/gpu_batch.ts` | 709 |
| Live executor's caller | `ff:addons/builtin/litemesh/src/litemesh.ts` | 4,525 |
| Live executor's helpers | `ff:scripts/webgpu/uniform_bindings.ts`, `ff:scripts/webgpu/pipeline.ts`, `ff:scripts/core/vertex_layout.ts`, `ff:addons/builtin/litemesh/src/litemesh_wgsl.ts` | 374, 153, 205, 180 |
| Blender seam (C ABI, CPU buffers only) | `sc:source/spatial/c-api/external_draw.h` / `.cc` | 103 / 333 |

**Notes on the table**
- `sc:source/gpu/texture.h` is 0 bytes.
- `sc:typescript/api/gpuExecutor.ts` is WebGL2, not WebGPU, and no app code uses it. faberforge's `native-electron.md:319-320` says so.

**Line counts in `sc:source/gpu/`**

| File | Lines |
|---|---|
| `shader.h` | 370 |
| `uniform_link.cc` | 497 |
| `vbo.h` | 305 |
| `manager.cc` | 230 |
| `types.h` | 113 |
| `vbo.cc` | 111 |
| `shader.cc` | 87 |
| `manager.h` | 76 |
| `uniform_link.h` | 76 |
| `batch.h` | 70 |
| `command.h` | 58 |
| `gpu_attr_request.h` | 38 |
| `pipeline.h` | 36 |
| `bindings.h` | 27 |
| `CMakeLists.txt` | 26 |
| `standard_attrs.h` | 18 |
| `texture.h` | 0 |

## 1. Inventory of the C++ interface (`sc:source/gpu/`)

### Enums and helpers (`types.h`)
- `GPUCmdType` (types.h:13-18): `DRAW_TRIS`, `DRAW_TRI_STRIP`, `DRAW_LINES`, `DRAW_POINTS`.
- `GPUType` (types.h:20-31): FLOAT16/32/64, INT8/16/32, UINT8/16/32.
- `gpu_type_from<T>()` (types.h:33-60).
  - Bug: it maps `double` to `FLOAT16` (types.h:50).
- `gpu_sizeof(GPUType)` (types.h:62-84).
  - Bug: it returns 2 for INT8/UINT8 (types.h:76-78).
  - `uniform_link.cc:42-44` returns 1 for the same types.
- `GPUFetchMode` (types.h:96-99): `FETCH_NONE`, `FETCH_FLOAT`. No backend reads it.

### Buffer enums (`vbo.h`)
- `GPUBufferHint` (vbo.h:26): STATIC/DYNAMIC. Unused.
- `GPUBufferType` (vbo.h:28-33): ARRAY/INDEX/TEXTURE/UNIFORM.
  - The WebGPU backend only distinguishes INDEX from the rest, for usage flags (wgpu_backend.cc:170-171).
  - No producer creates an INDEX buffer, and no draw path is indexed.

### `GPUManager` (manager.h:28-75, manager.cc)
- A registry of raw-pointer vectors: `shaders`, `buffers`, `batches`, `commands`, `observers` (manager.h:29-33).
  - `shaders` is never appended to anywhere.
- Creation:
  - `createBuffer(name, type, elemsize, elemCount)` (manager.cc:103-114).
  - `createBatch()` (manager.cc:116-126). It assigns a process-unique `id` from a function-static non-atomic counter (manager.cc:122-123).
  - `createCommand(batch, type, shader, start, end, primCount)` (manager.cc:128-147).
- Destruction:
  - `destroyBuffer` (manager.cc:149).
  - `destroyCommand(cmd, destroy_buffers)` (manager.cc:156).
  - `destroyBatch(batch, destroy_commands, destroy_buffers)` (manager.cc:168-201). It de-duplicates through `util::Set`.
- `GPUResourceObserver` (manager.h:23-26): a virtual interface with a single `onBufferDestroyed(Buffer*)`.
  - Backends register through `addObserver` / `removeObserver` (manager.h:38-47).
  - There are no equivalent hooks for batch, command or shader destruction.
- `transferOwnership` (manager.h:64-72): used by Buffer's move constructor.

**Ownership**
- Producers own their resources and free them with `alloc::Delete`.
- Each destructor removes its object from the manager through a back-pointer (manager.cc:56-75, vbo.cc:8-31).
- `~GPUManager` deletes anything still listed, except shaders, which are external statics (manager.cc:77-101).

### `Buffer` (vbo.h:67-249, vbo.cc)
A host-side array: `void *data`, element count `size`, `elemsize` components, and `type`.

**Fields**
- `target`, `hint`, `uploaded`, `owner_vbo` (vbo.h:68-79).
- Dirty tracking:
  - `update_buffer` (vbo.h:80).
  - Dirty sub-range `update_start` / `update_end` in element units; `end < 0` means the whole buffer (vbo.h:82-88).
  - `markDirtyAll` (vbo.h:165) and `markDirtyRange` (vbo.h:174-187).
- `gpu_storage`: adds Storage usage (vbo.h:90-92).
- `gpu_owned`: the backend never uploads host data, because the contents are written by GPU compute (vbo.h:93-96).
- `GPUManager &manager` is a reference member (vbo.h:101).

**Methods and their state**
- `resize`: reallocates when growing and does not preserve the old contents (vbo.cc:65-84).
- `release()`: empty body (vbo.cc:60-63).
- `load_data` (vbo.h:118-153): no return after the switch. No callers.
- Move constructor (vbo.h:193-207): drops `name`, `elemsize`, `mode`, `target` and the dirty fields.
- Move assignment (vbo.h:209-219): `Buffer(std::forward<Buffer>(b));` constructs a temporary, so it is broken.

### `VBO` (vbo.h:251-303)
- A name-to-Buffer map.
- `ensure<T>` calls `alloc::New<Buffer>` without the required `GPUManager&` (vbo.h:291-295), so it would not compile if instantiated.
- No production users.

### `DrawCommand` (command.h:14-56)
One non-indexed draw:
- `type`
- `ShaderDef *shader`
- `Vector<Buffer*> attrs`: one buffer per vertex attribute, in location order.
- `start`, `end`, `primCount`
- `blocks`: per-draw `UniformBlockInstance*`, owned (command.h:23).
- Has no index buffer, instance count, or draw-state fields (blend, depth, cull).

### `DrawBatch` (batch.h:9-68)
- `commands` and `buffers`.
- `id`: process-unique (batch.h:15).
- `version`: bumped when the command list is rebuilt, "so a consumer (the TS WebGPU executor) can cache per-command dispatch state / render bundles" (batch.h:17-20).
- `cmdAabbs`: 6 floats per command for culling, plus `aabbVersion` (batch.h:22-26).
- `blocks`: per-batch uniforms (batch.h:29).
- `clear()` keeps `blocks` (batch.h:41-49).
- `id`, `version`, `cmdAabbs` and `aabbVersion` were added in sc 0ed6ae03 (2026-07-15) for faberforge's executor.

### `DrawPipeline` (pipeline.h:7-35)
- Holds `batches` and per-pass `blocks`.
- Used only by `tests/test_uniform_link.cc:194`. No production code builds one.

### Shader schema (`shader.h`)
- `ShaderDef` (shader.h:266-370) has these fields:
  - `name`
  - `wgslSource` (shader.h:268)
  - `attrs`: `Vector<AttrDef{name, type, elemSize}>` in location order (shader.h:104-119, 269)
  - `uniforms`: owned `Vector<UniformBlockDef*>` (shader.h:274)
  - `defines`: a map, not bound to TS (shader.h:275, 344-345), with no consumer
  - `spirv` / `spirvSize`: native only (shader.h:281-282)
- `ShaderDef` is move-only (shader.h:290-307).
- `UniformBlockDef` (shader.h:126-194): `name`, owned `fields`, `set` / `binding` (unresolved sentinel `~0u`), `packedBytes`, `fieldOffsets`, `preferPushConstant`.
  - `preferPushConstant` is unused.
  - `fieldOffsets` is not exposed to TS.
- `UniformBlockInstance` (shader.h:200-258): an owned `def` plus a `Vector<uint8_t> data` blob.
  - `set<T>(name, value)` scans the fields by name and memcpys at the field's offset. It returns `false` on any failure (shader.h:225-244).
- `UniformDefBase` and `UniformDef<T>` (shader.h:67-102) carry a `defaultValue`.
- `UniformBindType`: a 32-entry enum (shader.h:25-59).
  - The binding union registers only float, float2 and float3 (shader.cc:59-67).
  - Its discriminant function returns FLOAT4 for elemSize 4, which has no union member, and -1 for mat4 (shader.cc:69-82).

### Link pass (`uniform_link.h` / `.cc`)
**Layout**
- `std140For` (uniform_link.cc:52) handles scalar, vec2, vec3, vec4 and mat4 (elemSize 16). There are no arrays and no structs.
- `computeStd140Layout` (:81).
- `fillDefaults` (:108) handles FLOAT32 only.

**Resolution** (`resolveInstance`, :172-266)
- Matches a block by name.
- Clones the shader's fields when the layer declares only the name.
- Fails if the field counts differ (:249).
- Sets `set` from the layer (0 = pipeline, 1 = batch, 2 = command) and takes `binding` from the shader (:260-261).
- This contradicts `rendering.md:138-142`, which says a shader-set `set` is preserved.

**Entry points**
- `linkShaderDef` (:290)
- `linkInstanceAgainstShader` (:303)
- `linkCommand` (:310)
- `linkPipeline` (:345): checks that each shader block is covered exactly once.

**Error type**
- `LinkResult{bool ok; string error}` (uniform_link.h:16-19).

**Usage**
- `linkPipeline` and `linkCommand` are called only from tests.
- Production code calls only `linkShaderDef`, in `spatial_shaders.cc:106,129,150` and `spatial.cc:283`.
- No production producer attaches a `UniformBlockInstance`. Every draw takes the backend's `DrawUniforms` fallback (see "Uniforms in practice" below).

### Attribute requests (`gpu_attr_request.h`)
- `RequestedAttr{name, srcType, gpuType, elemSize, slot, domain, defaultKind}` (gpu_attr_request.h:28-36).
- `AttrDefaultKind`: Zero or White (:11-14).
- `srcType` and `domain` are raw ints mirroring mesh enums. The header comment gives the mapping: FLOAT=1, FLOAT2=2, FLOAT3=4, FLOAT4=8; VERTEX=1, EDGE=2, CORNER=4, FACE=16 (:24-27).
- Consumed by `SpatialTree::setRequestedAttrs` and `setDrawShader` (spatial.cc:232-290).
- Attribute layout: `position@0`, `normal@1`, then the requested attributes in slot order (spatial.cc:249-258).
- A missing source layer is default-filled. "It never throws" (gpu_attr_request.h:21-22).

### `standard_attrs.h`
- `StdAttr` has a self-initialising member, `GPUType type = type;` (standard_attrs.h:8).
- `GPU_STD_ATTR_NAME` is a comma expression (:17).
- Unused.

### Mesh producer (`sc:source/mesh/gpu/`)
- `MeshBatchManager::createMeshBatch` (mesh_drawbatch.cc:12-101) builds an unindexed triangle soup with flat normals (:79).
- It creates a single command with `shader = nullptr` (:92-93). The C++ WebGPU backend skips commands whose shader is null (wgpu_backend.cc:348).

### Real producer (`SpatialTree`)
- One `drawBatch` per tree, with one `DrawCommand` per GPU node (spatial.cc:3714-3770).
- Each command's attrs are `pos`, `nor`, then `attrBufs`.
- The shader is the material `drawShader` once `setDrawShader` has run, otherwise `spatialShaders.basicMeshShader` (spatial.cc:3737-3738).
- Overlay batches: `buildLeafBoundsBatch`, `buildBoundsBatch`, `buildSeamBatch`, `buildSelectionBatch`, `buildWireframeBatch` and `buildPointsBatch` (spatial.h:904-949), built in spatial.cc:2429-2952.
- Partial updates call `markDirtyRange` per slice (spatial.cc:3664-3681).

### Implemented vs stubbed

| Area | Status | Evidence |
|---|---|---|
| Textures | None | `texture.h` is empty; `BUFFER_TEXTURE` is an enum value only |
| Samplers | None in `source/gpu` | — |
| Render targets | Not in `source/gpu` | `WgpuTarget` lives in the backend (wgpu_context.h:50-81) |
| Compute | Not in `source/gpu` | Separate per-feature classes in the backend (see section 4) |
| Index buffers / indexed draws | Absent | — |
| Instancing | Absent | — |
| Per-draw pipeline state (blend, depth, cull, topology) | Absent | — |

## 1b. C++ WebGPU backend (`sc:source/webgpu/wgpu_backend.{h,cc}`)

**`WebGpuBackend`**
- `WebGpuBackend` derives from `GPUResourceObserver` (wgpu_backend.h:38).
- Constructed from a manager, a context and a colour format (wgpu_backend.cc:83-91).
- Frame calls:
  - `beginFrame(WgpuTarget&, rgba)` and `endFrame` (:395-439).
  - `beginFrameSurface` and `endFrameSurface` (:465-538).
  - `draw(batch, DrawUniforms)` (:540-547).
  - `invalidate()` (:113-153).

**Caches**
- `Map<Buffer*, BufferEntry>` and `Map<ShaderDef*, PipelineEntry>` (wgpu_backend.h:100-101).

**`ensureBuffer`** (:155-195)
- Pads sizes to a multiple of 4.
- Always re-uploads the whole buffer (:190). It ignores `update_start` / `update_end`.
- Skips upload for `gpu_owned` buffers (:188).

**`ensurePipeline`** (:197-344)
- Uses only `uniforms[0]` (:228): one bind-group layout entry, group 0, visible to vertex and fragment (:233-241).
- Keeps one UBO and one bind group per ShaderDef (:249-264).
- One vertex buffer per attribute, `shaderLocation = index` (:267-284). Format comes from `attrFormatWgpu`, which supports only FLOAT32 x2/x3/x4 and falls back to Float32x3 (:67-81).
- Topology comes from a heuristic: a shader with no attribute named "normal" gets LineList (:286-294, :318-319).
  - `cmd->type` is ignored.
  - The point-sprite shader, which draws triangles, would therefore get LineList.
- Fixed state: `vs_main` / `fs_main`, depth24plus with LessEqual and depth write, cull none, a single colour target with no blending (:296-321).
- It refuses shaders that have no uniform blocks (:208-212).

**`issue`** (:346-393)
- Looks up an instance by name on the command, then the batch. Otherwise it scatters the legacy `DrawUniforms{drawMatrix, normalMatrix, uColor}` into a 256-byte stack scratch, matching field names (:42-65, :365-370).
- It calls `wgpuQueueWriteBuffer` into the one shared per-pipeline UBO for every command (:361, :370). Queue writes land before the pass executes, so commands sharing a shader all see the last write. The Vulkan twin does the same with a mapped memcpy (vk_backend.cc:486-490).
- If any attribute buffer is missing, the draw is dropped (:384).
- Draws are non-indexed: `Draw(end - start, 1, start, 0)` (:389-391).

**Vulkan twin**
- `sc:source/vulkan/vk_backend.cc` has the same structure (issue at :470-530). It defers destroys for in-flight command buffers (vk_backend.h:47).

## 2. How C++ hands work to TypeScript

### Mechanism
There is no serialized frame format. TS walks the live C++ objects through sculptcore's reflection binding (`litestl::binding`), using `defineBindings()` on each struct (bindings.h:12-26).

**WASM**
- Bound objects expose `.ptr`.
- `buf.data` is a heap offset, read zero-copy as `new Uint8Array(HEAPU8.buffer, data, n)` (ff gpu_batch.ts:297-300; sc gpuExecutor.ts:162-167).

**N-API (Electron / NW.js)**
- Identity: `objectAddress(obj)` returns the C++ address as a double, used as an opaque key (sc napi_vector_bridge.cc:231-245).
- Bytes: `pointerBytes(obj, 'data', len, offset)` (sc napi_vector_bridge.cc:155-225).
  - It tries `napi_create_external_arraybuffer`.
  - Under the V8 sandbox that call fails and it falls back to a memcpy copy (:208-222).
- Vectors: `vectorView` follows the same external-or-copy pattern (:115-135). It backs `vectorFloatView`, which reads `cmdAabbs` in one call.
- Vector members: the native getter returns a non-array-like wrapper, which must go through `getBoundVector` (sc gpuExecutor.ts:217-230; ff gpu_batch.ts:312).

### Fields the live executor reads (`ff gpu_batch.ts`, per the faberforge sub-survey)
- `DrawBatch`: `id` (falls back to ptr or address when 0, :456-465), `version` (:645), `commands` (:489), `cmdAabbs` (:471), `aabbVersion` (:531, :657).
- `DrawCommand`: `shader`, `attrs`, `type` (mapped to topology at :91-104), `start`, `end` (:496-518).
- `ShaderDef`:
  - `ptr`, used in the pipeline key (:391).
  - `attrs[].name`, which sets slot order and matches each engine buffer by name (:400, :503).
  - `name` and `wgslSource`, via `wgslForSpatialShader` (ff litemesh_wgsl.ts:161-180).
    - "Basic Mesh/Line/Point Shader" maps to WGSL strings built into TS.
    - "Spatial Material Shader" uses `sdef.wgslSource`.
    - Anything else throws.
- `Buffer`: `name`, `type`, `elemsize`, `size`, `data`, `update_buffer`, `update_start`, `update_end` (:317-366).
  - TS writes back `update_buffer = false`, `update_start = 0`, `update_end = -1` (:364-366).
- Not read: `UniformBlockDef`, `UniformBlockInstance`, `DrawPipeline`, `ShaderDef.uniforms`.
  - Uniforms come from a TS-side uniforms object.
  - Bind groups come from regex reflection of the WGSL `@group/@binding var<uniform|texture|sampler>` declarations (ff uniform_bindings.ts:39-45, 61-128).

### What crosses per frame in steady state
- Calls every frame: `spatial.update(gpu)` and `getDrawBatch()` (ff litemesh.ts:4134-4150).
- Per dispatch: `batch.id`, `batch.version`, and `aabbVersion` when present.
- When `aabbVersion` changes: `commands.length` and `cmdAabbs` (ff gpu_batch.ts:656-661).
- Nothing is read per command or per buffer on a cache hit.
- Buffer bytes cross only in `flushBatchBuffers` (:615-637). It is called for the main `drawBatch` only, and only when `spatial.update` returned true (ff litemesh.ts:4154-4156).
  - It walks the unique buffers and calls `queue.writeBuffer` on the dirty sub-range at its byte offset (:344-362).

### What the executor caches, and why

**`bufferCache`** (:315-370)
- Maps a key to `{GPUBuffer, uploadedSize, uploadedDataPtr}`. The key is `.ptr` on WASM and `objectAddress` on native.
- The GPUBuffer is recreated when the byte size changes.
- On WASM, a moved `data` pointer forces a full write.
- Usage is `vertex | storage | copy-src`, because GPU-brush compute writes these VBOs directly (ff litemesh.ts:4433).
- There is no per-buffer eviction: `releaseBuffer` has no caller, and only `dispose()` clears the cache.

**`pipelinesByShader`** (:390-452)
- Key: `sdefPtr | topology | shapeKey | colorFormats | cullMode`. `shapeKey` is built from the actual buffer types and strides.
- Values come from a shared `PipelineCache` keyed on the full descriptor (ff pipeline.ts:66-78, 136-144).
- Pipelines use `layout: 'auto'` and the fixed entry points `vs_main` / `fs_main`.
- Must be invalidated by hand (`invalidatePipelines`, :241-245) when WGSL changes, because the ShaderDef pointer stays the same.

**`batchCaches`** (:188-203, :215)
- Keyed by batch id, at most 32 entries, oldest dropped first (:651-654).
- Per command it stores `{pipeline, vbufs[slot], start, count}`, plus the AABBs, the visibility set, and a `GPURenderBundle`.
- Rebuilt when `version` or `targetsKey` changes (:648-656).
- The bundle (:582-608) is created with `sampleCount: 1`, sets the pipeline and bind groups only when the pipeline changes, makes non-indexed draws, and is replayed with `executeBundles` (:698-700).
- The bundle is re-encoded when:
  - the visible-set hash changes;
  - any bind group's identity changes (:687-697);
  - a flush recreates a GPUBuffer (:635).

**Bind groups**
- Built once per distinct pipeline per dispatch (:677-685) from a uniform-buffer ring. That means one `writeBuffer` per pipeline per frame.
- The code assumes that "commands sharing a pipeline share uniform values" (:674-676).
- Groups that contain a texture or sampler are rebuilt on every call, which forces a bundle re-encode every frame (:687-689; uniform_bindings.ts:286-300).

**Culling**
- `cullEntries` (:548-578) tests the 8 AABB corners against the clip planes.
- Applied to the surface `drawBatch` only (ff litemesh.ts:4401-4402).

### Why the cache exists: profile of 2026-07-15
- Write-up: `ff:documentation/research/2026-07-15-1430-nondyntopo-stroke-profile-1.5m.md` (491 lines).
  - Mesh: 1,494,008 verts, about 3M tris, native backend under NW.js (:10-16).
- Before (:184-201): main-thread draw was **40–71 ms/frame**, almost all in `WebGPUBatchExecutor.dispatch` over 827 commands. Per command, per frame:

  | Bucket | ms/frame | Cause |
  |---|---|---|
  | `bindGroupList` | 12–22 | 833 identical uniform writes |
  | `getPipeline` | 11–18 | cache key rebuilt through N-API reads |
  | `cmd.attrs` walk | 6–11 | N-API vector walk |
  | Vertex-buffer binds | 6–9 | N-API property reads |

- After (:221-224): **main-thread draw 2.0 ms/frame**, and GPU time 17 → 8.2 ms.
- Fixes (:226-256):
  - Dispatch cache keyed on `id` and invalidated by `version`.
  - Uniforms written once per pipeline: 7 writes instead of 833.
  - Cached render bundle with 0 re-encodes in steady state.
  - Push-model `flushBatchBuffers` with sub-range uploads.
  - `cmdAabbs` frustum culling.
  - Opt-in backface cull.
  - GPU tri target raised to 32768, giving 246 commands.
- Commits: ff 31fcfe78 and sc 0ed6ae03.
- Follow-up `ff:documentation/plans/2026-07-16-1700-per-face-material-attribute.md:178-191, 248-251`: the 2.0 ms depends on "one pipeline + one render bundle", and the cost of splitting by material is "Still unmeasured".

### sculptcore's own `gpuExecutor.ts` (WebGL2)
- Uses a fixed GLSL lines program (:17-33).
- Caches a GL buffer per Buffer key (:175-206) and calls `drawArrays` per command (:232-262).
- Ignores `ShaderDef` entirely.

### Blender seam (a second, non-GPU consumer)
- `ScExternalDrawNode` (external_draw.h:25-43) carries positions, normals, attribute pointers, `node_id`, bounds, `update_flags` (DATA/TOPOLOGY) and optional indices. It is pulled through the C ABI `nodes_get` (external_draw.cc:81-196).
- It uses a shared headless `GPUManager` purely as a CPU-buffer allocator (external_draw.cc:23-31).
- `setDrawShader` is fed a stub WGSL string (external_draw.cc:317-318).

## 3. Shaders

**Source language**
- WGSL, hand-written. Built-in shaders:
  - `sc:source/spatial/shaders/basic_mesh.wgsl` (45)
  - `basic_line.wgsl` (32)
  - `point_sprite.wgsl` (49)
- Entry points are always `vs_main` / `fs_main`. Uniforms are at `@group(0) @binding(0)`.
- Material shaders: WGSL text supplied at runtime from TS through `SpatialTree::setDrawShader(const char*)` (spatial.cc:232-290). The C++ side wraps it in a ShaderDef with a hard-coded `DefaultBlock` (spatial.cc:263-273).

**Assembly**
- `tools/wgsl-to-spirv.mjs` (142) runs as a CMake custom command (sc:source/spatial/CMakeLists.txt:25-60). It emits:
  - `<name>.wgsl.h`: a raw-string `constexpr char[]` (wgsl-to-spirv.mjs:57-70).
  - `<name>.spirv.h`: a `uint32_t[]`, native builds only (:88-137).
- There is no preprocessing, include mechanism or defines expansion. `ShaderDef::defines` is never applied.

**naga**
- Used only as a CLI to translate WGSL to SPIR-V for the Vulkan backend (wgsl-to-spirv.mjs:17-19, 100).
- Pinned at `nagaVersion.txt` = 29.0.3 and installed with `cargo install naga-cli` (make.mjs:2097-2117).
- Skipped under WASM (spatial CMakeLists.txt:27-29).
- Not used for reflection.

**Keeping C++ and WGSL in sync: by hand**
- Attribute locations: the `AttrDef` order in `spatial_shaders.cc:94-99, 118-122, 138-143` must match the `@location(n)` order in the WGSL. Backends assign `shaderLocation = index` (wgpu_backend.cc:276).
- Uniform blocks: the field schema and `set=0, binding=0` are stamped by hand. The comment says "we hard-code them here while the link pass is still in flight" (spatial_shaders.cc:38-41, 57-60).
  - The `ShaderDef` comment says the values come from "SPIR-V / WGSL reflection (currently stamped by hand in the producer)" (shader.h:271-273).
  - No reflection code exists in C++ for render shaders.
- The faberforge executor ignores the C++ schema and reflects the WGSL with regexes (ff uniform_bindings.ts:61-128).
- Brush compute kernels:
  - Their WGSL is generated by the sbrush DSL compiler, outside `source/gpu`.
  - The C++ compute path parses `@binding(N) var<...>` out of the WGSL text with string search to build its layout (wgpu_compute.cc:227-270). This mirrors `tests/webgpu/replay.mjs`.
- Cross-file constant: `OVERLAY_DEPTH_BIAS` must be kept equal by hand between the WGSL and ff `litemesh_wgsl.ts` (basic_line.wgsl:21-23; point_sprite.wgsl:35).

## 4. What is tied to wgpu-native, Vulkan or sculptcore specifics vs generic

### Generic (no API or mesh dependency)
- The `source/gpu` structs: Buffer, DrawCommand, DrawBatch, DrawPipeline, ShaderDef, UniformBlockDef/Instance.
- The `uniform_link` std140 packer.
- Batch `id` / `version` / `cmdAabbs`.

**Dependencies of `source/gpu`**
- litestl: Vector, Map, string, alloc, math, binding.
- The `binding` library: every struct carries `defineBindings()`, and `types.h` and `vbo.h` specialise `Binder<>`.
- CMake links `eigen util math binding` (gpu/CMakeLists.txt:1-6).

**Not generic inside `source/gpu`**
- `gpu_attr_request.h` mirrors sculptcore mesh enums (srcType/domain) as raw ints.
- `rendering.md` and the comments describe Vulkan sets and push constants (shader.h:136-138), and Vulkan deferred destroy (manager.h:18-22, vbo.h:90-96 "VkBuffer").

### Tied to wgpu-native
- `#include <webgpu/wgpu.h>` and `wgpuDevicePoll` in `wgpu_compute.cc:4-5, 41`, `wgpu_screenshot.cc:4-6, 85, 94` and `wgpu_stencil.cc:4-5, 32`.
- `initNative` uses only standard webgpu.h calls with `wgpuInstanceProcessEvents` busy loops (wgpu_context.cc:112-167). It requests `maxStorageBuffersPerShaderStage` at the adapter maximum (:141-145).
- Prebuilt wgpu-native v29.0.0.0 (extern/wgpu_native/wgpu-native-meta/wgpu-native-git-tag), linked as a SHARED IMPORTED target (extern/wgpu_native/CMakeLists.txt:13-34).
- The header comment says "On native (Phase 2) the device would be created through Dawn — not wired yet" (wgpu_context.h:13-15). The comment is stale relative to `initNative`, which exists.
- `wgpu_backend.cc` itself calls no wgpu-native extension. It uses only webgpu.h plus `#ifndef __EMSCRIPTEN__` around `wgpuSurfacePresent` (:522-526).

### WASM path
- emdawnwebgpu port (webgpu/CMakeLists.txt:25-30).
- `initFromEmscripten` adopts a JS-created device (wgpu_context.h:21-24; wgpu_context.cc:33-34).
- `createCanvasSurface` takes a CSS selector (wgpu_context.cc:169-194).

### Tied to sculptcore specifics
- `DrawUniforms{drawMatrix, normalMatrix, uColor}` and name-matched scatter (wgpu_backend.h:26-30, wgpu_backend.cc:42-65).
- The "normal" attribute topology heuristic (wgpu_backend.cc:286-294).
- `wgpu_demo.cc` renders a spatial tree.
- `WgpuBrushComputeDispatch` implements `brush::IBrushComputeDispatch` with fixed bindings 0–26 for sbrush kernels (wgpu_compute.h:25-148).
- `WgpuStencilAmplify` does subdiv stencil SpMV (wgpu_stencil.h:1-89).
- webgpu/CMakeLists.txt links `mesh spatial subdiv` (:1-8).

### Tied to the faberforge executor
- `wgslForSpatialShader` maps by ShaderDef name (ff litemesh_wgsl.ts:161-180).
- The executor matches buffers by `Buffer.name` against `AttrDef.name`.

## 5. Threading, error handling, exceptions and RTTI

### Threading
- No locks or atomics in `source/gpu`.
- `GPUManager` vectors are mutated unsynchronised, and `nextBatchId` is a plain static int (manager.cc:122).
- Producers fill buffer contents inside `parallel_for` (spatial.cc:3642-3649). Batch and command creation and the dirty flagging are done serially afterwards (spatial.cc:3654-3659 explains a race this fixed).
- The backend assumes a single thread: frame state lives in members (`encoder_`, `pass_`, `inFrame_`, wgpu_backend.h:104-106).
- The external-draw scratch arrays are function statics, "valid until the next nodes_get" (external_draw.cc:59-79).

### Error handling
- No exceptions in `source/gpu`, `source/webgpu` or `source/mesh/gpu`. A grep for `throw`, `try` and `catch` found none.
- Error styles in use:
  - `bool` returns (`UniformBlockInstance::set`, `beginFrame`, `init*`).
  - `LinkResult{ok, error}`.
  - `nullptr` returns with `fprintf(stderr)` (wgpu_backend.cc:204-212, 222-225, 326-338).
  - Silent `return` on missing state (wgpu_backend.cc:348-352, 384).
  - `litestl::util::Assert` in external_draw.cc:160-162.
- WebGPU validation errors go to an uncaptured-error callback that prints (wgpu_context.cc:~100-107, 154).
- No error scopes and no device-lost handling.
- The TS side throws: ff `litemesh_wgsl.ts` on an unknown shader, and sc `gpuExecutor.ts:103, 115, 152`.

### "No exceptions, no RTTI"
- No `dynamic_cast` or `typeid` in sculptcore source outside litestl (grep).
- Virtual dispatch is used: `GPUResourceObserver` and `IBrushComputeDispatch`.
- No `-fno-exceptions`, `-fno-rtti`, `/EHs-c-` or `/GR-` flags in any non-extern CMake or toolchain file, so the compiler defaults apply.
- `wgpu_compute.cc` uses `std::string` (:229).

## 6. Tests

| Test | Lines | What it covers |
|---|---|---|
| `sc:tests/test_uniform_link.cc` | 220 | std140 align/size table (:62-85); block offsets and `packedBytes`, mat4+mat4+vec4 = 144 (:87-100); `linkCommand` default fill, `set` overwrite and `set==2` (:105-145); missing-block and wrong-name errors (:149-172); `linkPipeline` with set 0 across two shaders (:174-210) |
| `sc:tests/test_webgpu_render.cc` | 40 | Native wgpu-native offscreen render of the demo scene to PNG. Asserts only that 1% < non-background pixels < 99% (:36-37) |
| `sc:tests/webgpu/render.spec.ts` | 23 | Playwright browser render through the C++ backend under WASM, compared against the golden `tests/webgpu/golden/demo-scene.png` with `maxDiffPixelRatio` 0.02 |
| `sc:tests/webgpu/replay.mjs` | 395 | Replays captured sbrush compute fixtures through Dawn (`@kmamal/gpu`, headless) and diffs against native output. Covers compute kernels, not the draw layer |
| `sc:tests/test_stencil_gpu.cc` | 318 | `WgpuStencilAmplify` bit-equality against the CPU result |
| `sc:tests/test_spatial_gpu_partition.cc` | 186 | Spatial GPU-node partition invariants, without a GPUManager (:68) |
| `sc:tests/test_dyntopo_multistep_gpu.cc` | 262 | Mesh and GPU-buffer currency across undo/redo |

Registered at `sc:tests/CMakeLists.txt:82, 173, 208-218`.

**Not covered by any test**
- Buffer dirty ranges.
- `DrawBatch` `version` / `cmdAabbs` semantics.
- GPUManager destroy paths.
- The faberforge executor's caches. No test for `gpu_batch.ts` was found by the sub-survey.

## 7. Known problems

### TODO.md and AGENTS.MD
- `sc:TODO.md` and `sc:AGENTS.MD` are both 0 bytes in the committed tree.

### Gaps stated in docs and comments
- Backend binds only the first uniform block: "Generalising it to all `shader->uniforms[i]` is the next backend task" (rendering.md:293-297).
- Legacy shim: "The shim is transitional" (DrawUniforms; rendering.md:245-247).
- Hand-stamped bindings: "while the link pass is still in flight" (spatial_shaders.cc:38-41).
- Placeholder material schema: "The material's own uniform schema is refined when the renderengine wiring lands (M6)" (spatial.cc:260-262).
- Unbound defines: "deal with defines later" (shader.h:344).
- Opaque ShaderDef binding: "ShaderDef bindings deferred — opaque struct for now" (shader.h:336).

### Bugs and defects observed in code (not marked TODO)
- One shared UBO per ShaderDef, written per command. Commands with different uniforms on the same shader get the last write (wgpu_backend.cc:361-370; vk_backend.cc:486-490). Same-shader commands with different uniforms are not supported.
- Topology is taken from the attribute-name heuristic, not `cmd->type`. Point sprites would draw as LineList (wgpu_backend.cc:286-294, 318-319; vk_backend.cc:527-530).
- `ensureBuffer` ignores dirty sub-ranges (wgpu_backend.cc:190).
- `gpu_sizeof(INT8)` is 2 and `gpu_type_from<double>` is FLOAT16 (types.h:50, 76-78).
- Buffer move constructor and move assignment are broken (vbo.h:193-219).
- `VBO::ensure` would not compile if instantiated (vbo.h:291-295).
- `load_data` is missing a return (vbo.h:153).
- `StdAttr` self-initialises (standard_attrs.h:8).
- The TS uniform-field union lacks float4 and mat4 (shader.cc:59-82).
- `mesh_drawbatch` creates a command with a null shader, which the C++ backends skip (mesh_drawbatch.cc:92-93).
- `rendering.md:138-142` says a shader-set `set` is preserved; the code overrides it (uniform_link.cc:260).

### faberforge executor (from the sub-survey)
- No TODO or FIXME markers in gpu_batch.ts.
- Stated limitations:
  - Commands that share a pipeline are assumed to share uniforms (:674-676).
  - Bind groups that contain textures force a bundle re-encode every frame (:687-689).
  - The batch cache is capped at 32 (:651).
- Observed gaps:
  - `releaseBuffer` is never called, so the GPU buffer cache only grows.
  - Replaced executors are not disposed (ff litemesh.ts:4367-4384).
  - Non-surface batches get no buffer flush once cached.
- `ff:documentation/multires.md:200-202` says SSS MRT is broken because `setColorFormats` cannot grow. This looks stale: `setColorFormats` at gpu_batch.ts:247-268 now resizes.
- Cleanup follow-ups in `ff:documentation/plans/post-webgpu-cleanup-followups.md`:
  - §7 (:105-118): merge duplicate upload caches.
  - §9 (:139-152): merge the second pipeline cache.

### Lessons doc
- `sc:documentation/lessons-learned-vulkan.md` (109 lines) covers four lessons:
  - Readback memory churn.
  - Synchronous vs asynchronous readback.
  - Batching submits.
  - Profiling the live path.
- `wgpu_compute.h:142-147` records the same churn fix (a persistent MAP_READ staging buffer).

## 8. Looked for and not found
- **Textures:** no texture or sampler objects, no texture upload path, no texture-bound draw in `source/gpu`. `texture.h` is empty.
  - Textures exist only inside compute classes (`WgpuBrushComputeDispatch::setBrushTexture`, wgpu_compute.h:64) and in faberforge's TS.
- **Render targets:** no render-to-texture abstraction in `source/gpu`. The backend has `WgpuTarget`: colour plus depth24plus, used for PNG capture (wgpu_context.h:50-81).
  - Load/store ops, MRT, MSAA and resolve are hard-coded (single target, clear and store; wgpu_backend.cc:395-423).
- **Indexed draws:** none, despite `BUFFER_INDEX` and `ScExternalDrawNode::indices`. Also no instancing, no indirect draws, no scissor or viewport per command.
- **Pipeline state in the description:** no blend, depth or cull state in the description. The backend fixes these values.
- **Bind groups:** no bind-group or bind-layout abstraction beyond `UniformBlockDef.set/binding`. No storage-buffer bindings for draws.
- **Compute:** no compute abstraction in `source/gpu`. Compute exists only as per-feature backend classes (brush, stencil, Vulkan normals and scatter).
- **Reflection:** no C++ shader reflection for render shaders. naga is not used for reflection.
- **Async:** no GPU readback or async map API in `source/gpu`. No fences or frame pacing. Native code drains synchronously with `wgpuDevicePoll(wait=true)`.
- **Frame format:** no serialized or command-buffer frame format. TS reads live objects field by field through bindings.
- **Errors:** no error scopes and no device-lost handling.
- **Dawn:** no native Dawn backend. The native path is wgpu-native; Dawn appears only in the JS test harness, via `@kmamal/gpu` in `tests/webgpu/replay.mjs`.
- **Picking:** no GPU picking in the LiteMesh draw path (per the sub-survey).
