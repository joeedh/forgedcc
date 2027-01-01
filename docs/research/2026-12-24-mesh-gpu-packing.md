# Packing many meshes into shared GPU buffers

Design report, 2026-12-24. **Step 1, the lookups, is built** (2026-12-23, branch `forgedcc/mesh-lookups`): `MeshIndex` in
`render/world.h`. **Step 2, the pages, is built** (2026-12-24, `render/pages/`), and section 3C has its figures. Step 3 was turned
down. The line numbers below are from before both steps. Unless a figure is marked as built, it comes from a throwaway prototype on `0028dd4`,
since removed.

## Conclusion
- **Pack the meshes, mainly for cuts and memory.** Each small mesh gets four GPU buffers of its own. Making those buffers
  is the largest cost of a first cut, and each takes about 64 KB of memory, however small the mesh.
- **Fix the slow lookups first.** The renderer searches its list of meshes from the start for every object, several times a
  picture. This is a small change that packing neither needs nor replaces, and it is the only one that made later pictures
  on hardware clearly faster.
- **Don't merge or instance draws yet.** Merging made a later picture on WARP about 0.1 s faster and changed nothing clear
  on hardware.
- **Don't use indirect draws.** Nothing measured here needs them.

What each step gives, for 4,000 boxes with a mesh each. Times are for whole headless requests; the steps add up from left
to right.

| Measured | Today | + lookups | + packing | + merged draws |
|---|---|---|---|---|
| WARP, first cut | 3.07 s | 2.53 s | 1.29 s | 1.16 s |
| WARP, later picture (median) | 0.68 s | 0.52 s | 0.52 s | 0.39 s |
| RTX 5050, first cut | 2.48 s | 1.96 s | 0.68 s | 0.70 s |
| RTX 5050, later picture (median) | 0.40 s | 0.25 s | 0.28 s | 0.24 s |
| RTX 5050, process memory after one cut | 5.0 GB | 5.0 GB | 1.8 GB | 1.9 GB |

**Recommended order:**
1. Lookups through a map.
2. Shared buffers ("pages") for all meshes, including those of a cut.
3. Merged draws, only if you decide that WARP's later pictures matter enough.

## How this was measured
- **Machine:** Core Ultra 9 386H, 32 GB, RTX 5050 Laptop, RelWithDebInfo. Other sessions were running: the CPU load before
  each WARP run was 6 to 59%, and before each hardware run 3 to 18%.
- **Scene:** 4,000 unit boxes in a grid, 768×768, the headless mode's default preset `inspect` (AO, outlines, face numbers,
  no shadows). That is two mesh passes, so 8,000 draws. A one-box document was drawn first, so pipelines were ready.
- **Runs:** each variant ran in its own process, one after another. "Later picture" is the median of 3 to 9 pictures. First
  pictures and cuts were measured once to three times per variant, so treat differences under about 15% as noise.
- The machine's **load** was 58% during the WARP cut with packing and 53% during the WARP cut without packing.
- **Same pictures:** the PNG files of all variants had the same hash for each scene and adapter. Ids, depth and normals weren't
  compared.
- **Words:** *measured* is from these runs; *estimated* is calculated from them; *inferred* is a cause that fits the numbers but
  wasn't tested alone.

## 1. How meshes reach the GPU today

**Buffers**
- Each `RenderMesh` gets its own positions, normals and indices buffers (`source/forgedcc/render/cache.cc:268-283`), each filled
  by its own `wgpuQueueWriteBuffer` (`cache.cc:114-122`).
- More are made when first needed: face numbers (`cache.cc:303-330`), one buffer for each UV set (332-359), and reversed indices for
  mirrored objects (361-386). The headless mode always asks for faces, so there a mesh has at least four.
- Objects are records of 176 bytes in one storage buffer (`render/gpu_data.h:77-84`). That part is already packed.

**Draws**
- The cache makes a draw list for each combination of material program, images and UV sets (`cache.cc:497-573`). A list has a render
  bundle for each kind of pass, of which there are eight (`render/cache.h`, `PassKind`).
- A bundle sets the mesh's buffers and calls `DrawIndexed(indexCount, 1, 0, 0, slot)` for each object
  (`render/passes/lists.cc:63-81`). The slot is passed as `firstInstance`, and the shader reads the object's record with it.
- Culling is by whole list (`lists.cc:89-136`).
- Shadow maps ignore materials. They draw groups of up to 16 casters (`render/lights/cast_groups.h:8-24`), each with a bundle. A
  point light's cube face that sees part of a group draws the visible members one by one (`lists.cc:164-220`).

**What is rebuilt**

| Change | Uploaded | Encoded again |
|---|---|---|
| Nothing | nothing | nothing |
| Camera turns | the view's values | nothing |
| One object moves | its record; every record if the framing's origin moves too | nothing |
| A mesh changes, same size or smaller | the changed ranges, or all of that mesh | its list, only if the index count changed |
| A mesh outgrows its buffers | new buffers for that mesh | every bundle of its lists, and its caster group |
| An object is hidden, added or gets another program | its record at most | the lists it leaves or joins |
| A new cut | about two new meshes for each object cut | every list affected |

**Lookups**
- `RenderWorld::findMesh` walks the whole list of meshes (`render/world.cc:241-249`). It is called for each kept mesh
  (`cache.cc:231`), for each object's bounds (583), for the shadow fit, and for each mesh that a cut makes
  (`render/cut/cut.cc:103`).
- `RenderWorld::validate` also compares every pair of mesh ids and every pair of object ids (`world.cc:251-310`). It runs twice a
  picture: `host/render/document.cc:165-188` and `render/renderer.cc:348`.
- This work grows with the square of the scene: twice the objects take about four times as long.

## 2. Where the time goes

Milliseconds in today's code, WARP and then RTX 5050 (measured; one process each, and the later picture is the median of three).

| Part | First picture | Later picture | After an edit | First cut |
|---|---|---|---|---|
| **Whole request** | 1,304 / 1,170 | 676 / 400 | 666 / 385 | 3,066 / 2,483 |
| Reading the document | 89 / 91 | 25 / 27 | 25 / 26 | 23 / 25 |
| Cutting | – | – | – | 229 / 238 |
| Checking the world, twice | 82 / 52 | 84 / 65 | 87 / 88 | 300 / 316 |
| Creating mesh buffers | 194 / 381 | 0 | 0 | 728 / 797 |
| Face buffers, created and written | 92 / 143 | 0 | 0 | 323 / 289 |
| Writing the other mesh data | 14 / 36 | 0 | 0 | 25 / 76 |
| Recording bundles | 12 / 15 | 0 | 11 / 10 | 25 / 26 |
| `wgpuQueueSubmit` | 312 / 52 | 199 / 25 | 199 / 14 | 605 / 63 |
| Waiting for the GPU | 210 / 81 | 165 / 71 | 137 / 65 | 228 / 99 |
| Outside the render call | 205 / 204 | 112 / 121 | 109 / 92 | 399 / 379 |

The edit extruded one face of one box. Small parts are left out, so columns don't add up to the first row.

**Measured**
- **Creating buffers is the cost, not uploading bytes.** The first cut made 32,000 buffers for 6.4 MB of data (records
  included). That is about 33 µs a buffer on both adapters. The writes for 24,000 of them took 25 ms on WARP and 76 ms on
  hardware.
- **Submitting costs WARP about 25 µs a draw, even when no bundle changed.** Recording bundles is cheap, so keeping them saves
  little.
- **Much of a later WARP picture doesn't depend on the number of objects.** A one-box picture takes 0.2 to 0.26 s, of which 0.12 to
  0.18 s is waiting for the GPU.
- **Memory:** the four buffers of 4,000 boxes take about 1 GB for under 4 MB of data. On hardware the process was at 2.7 GB
  before any cut. Alternating between two cuts then took it to 4.9, 7.1 and 9.3 GB, and a fourth cut added almost nothing.
  Going back to the whole scene released nothing. With packing the same sequence stayed between 1.65 and 1.86 GB.

**Why the memory is so large**
- Microsoft's page on `D3D12_RESOURCE_DESC` says that a buffer's alignment "must be 64KB", or 0, which means the same [1].
  Dawn passes 0 [2] and places buffers in shared heaps [3].
- 32,000 buffers × 64 KiB is 2.0 GiB (estimated). Each new cut added 2.1 to 2.3 GB (measured).
- That memory stopped growing at the fourth cut is probably Dawn reusing freed heaps (inferred).

**Earlier measurements (2026-12-23), checked**

| Earlier finding | Result |
|---|---|
| The very first picture takes about 8 s | It is startup. One box in a new process took 6.2 to 8.2 s (one run: 11.3 s): device and renderer setup, then pipelines, then on WARP about 2 s in the first wait. 4,000 boxes add about 1.2 s. |
| A first cut takes 3.1 s, 2.2 s of it uploading | The totals agree: 3.07 s, 2.3 s in the renderer. But about 1.05 s of that is creating buffers, and at least 0.4 s is lookups. |
| Later pictures take 0.16 s on hardware | Wrong, as far as can be told. Runs for this report gave 0.37 to 0.46 s, and two checks afterwards 0.33 and 0.54 s. `docs/headless.md` is corrected. |
| Sharing one mesh doesn't make draws much cheaper on WARP | Confirmed: 0.50 to 0.55 s against about 0.52 s for separate meshes, both with fast lookups. |

**Unknown**
- What fills the other 1 GB of the process with 4,000 separate boxes. It stays with packing and is absent when the objects share one
  complex, so it is probably the 4,000 complexes themselves (inferred).
- How real models behave. Boxes are the worst case: the larger a mesh, the less a fixed cost for each buffer matters.
- What happens inside the 0.3 to 0.4 s that a cut spends outside the render call.

## 3. The options

### A. Lookups through a map (no change to the buffers)
- **Built.** Whole headless requests on the RTX 5050, the lowest of three runs each, old and new in turn. Other work kept the CPU at
  100%, so only the lowest are compared:

  | Boxes | Later picture | Later picture of a cut |
  |---|---|---|
  | 1,000 | 0.16 → 0.18 s | 0.25 → 0.22 s |
  | 4,000 | 0.33 → 0.24 s | 0.85 → 0.62 s |
  | 8,000 | 0.75 → 0.36 s | 2.81 → 0.97 s |
- Keep a map from mesh id to place, and check for duplicate ids with a set.
- **Measured gain:** about 0.15 s on each later picture on both adapters, and 0.5 s on a first cut.
- No effect on pictures, ids, materials or memory.

### B. Cheaper steps that keep buffers per mesh
- **One buffer for each mesh, with its streams at offsets.** A quarter of the buffers, so about 0.75 s less on a first cut and a
  quarter of the memory (estimated). It still costs 64 KB for each small mesh.
- **Keeping and reusing the buffers of dropped cut meshes** is another alternative. I estimate that reuse would speed up the second cut and stop the memory growth, but would not speed up the first cut.
- Both need nearly as much bookkeeping as packing and gain less.

### C. Packing: pages with sub-allocation
A *page* is a set of parallel buffers: positions, normals and indices, plus face numbers and UV sets when first needed. A mesh gets
a range of vertices and a range of indices in one page, and is drawn with `firstIndex` and `baseVertex`. WebGPU's direct
`drawIndexed` takes both [4], so no feature is needed.

- **Built.** Whole headless requests with 4,000 boxes, medians of four rounds, old and new in turn, with a load of 11 to 21%. "Old" has the
  lookups. The [plan](../plans/2026-12-24-mesh-gpu-packing.md) has the spread and the other figures.

  | | RTX 5050 | WARP |
  |---|---|---|
  | First cut | 1.81 → 0.70 s | 2.60 → 1.18 s |
  | First picture | 1.94 → 1.38 s | 2.14 → 1.68 s |
  | Later picture | 0.26 → 0.24 s | 0.54 → 0.53 s |
  | Process memory after four different cuts | 9.8 → 1.9 GB | 9.7 → 1.9 GB |
- **Measured gain of the prototype:** a first cut 1.2 s faster on both adapters, a first picture about 0.4 to 0.5 s faster, and about 3.2 GB less
  memory after one cut.
- **Later pictures:** no clear change. On hardware `wgpuQueueSubmit` fell from about 13 ms to 2 to 5 ms, which is lost in the noise of a
  whole request.
- **Edits:** a mesh that still fits its range is written in place, as today. One that grew moves to another range, and its lists are
  encoded again: under 1 ms with pages, against 7 to 11 ms today (measured). The likely reason is that buffers are set once for each page and not for each draw
  (inferred).
- **Fragmentation:** freed ranges join their neighbours. An empty page is released, except for one spare. A mostly empty page can
  be emptied by writing its meshes elsewhere, since the CPU still has them.
- **Ids, face numbers, materials, shadows:** unchanged. Each object keeps its own draw and slot, and face numbers stay one value a
  vertex.
- **Transparency:** no pass draws transparent materials today; only the background can be transparent. Packing keeps the order
  of draws, so it wouldn't get in the way later.
- The relevant device **limits** have these defaults: 256 MiB for `maxBufferSize`, and 8 for `maxVertexBuffers` [5]. The extractor already stops at 256 MiB for each buffer
  (`render/extract/read_mesh.h:47`). A mesh too large for a normal page gets a page of its own.

### D. Instancing equal meshes
- Consecutive objects with the same mesh and consecutive slots become one draw with an instance count.
- **Measured on WARP, 4,000 objects sharing one box, one run each:** submitting fell from about 190 to 0.6 ms, but waiting for the GPU rose from
  about 175 to 335 ms. The whole request gained about 0.05 s. Not measured on hardware.
- It helps only scenes with linked copies, and never a cut that gives each object its own clipped mesh.
- Slots must be consecutive. Deleting or hiding objects breaks the runs, unless a second buffer maps instances to slots.
- Ids work, since each instance still has a slot. Lists still split by material.

### E. Merging small meshes into one draw
- Needs pages. Indices are written with the vertex offset already added, and each vertex carries its object's slot, so neighbouring
  meshes draw as one range.
- **Measured on WARP:** later pictures went from 0.52 to 0.39 s, and with a sun shadow (preset `studio`) from about 0.61 to 0.47 s.
  Submitting became almost free, and part of the gain came back as GPU waiting.
- **Measured on hardware:** no clear change (0.28 against 0.24 s, within the spread).
- **The cut didn't merge.** All 16,000 draws stayed, because the clipped meshes and cut faces alternate in memory while the list draws
  all of one kind first. The picture was still right. A real version needs an index buffer for each list, in the list's order.
- **Costs:**
  - 4 more bytes a vertex.
  - A copy of the vertices for each object that shares a mesh.
  - Another vertex shader for each pass, material programs included.
  - Part of the index buffer written again whenever a list changes.
- **Shadow groups:** the sun's map can be one draw. A point light's faces draw single members of a group, so they need separate ranges
  or must draw whole groups.
- Ids, face numbers and moving an object work as today, through the slot.

### F. Indirect draws
- WebGPU's `drawIndexedIndirect` still needs one call a draw. With a `firstInstance` other than 0 it draws nothing unless the feature
  `indirect-first-instance` is on [6], and our slots are passed that way. forgedcc requests no device features today
  (`source/forgedcc/gpu/device.cc:216-227`).
- Many draws from one call is Dawn's own feature `MultiDrawIndirect` [7]. In the pinned header only the render pass encoder has it, not
  the bundle encoder (`webgpu.h:4654` and 5013), so the bundles would have to go.
- **Gain: not measured.** On hardware at most the few ms of submitting that pages leave. On WARP the draws themselves would remain, so
  probably less than merging.
- It becomes interesting if the GPU should do the culling, in scenes far larger than these.

## 4. The cut view
- **A cut makes new meshes with new ids:** a clipped mesh and a cut face for most objects, 7,998 for the 4,000 boxes. The originals stay
  in the world and keep their buffers.
- **The next uncut picture drops the cut's buffers** (`cache.cc:229-236`), although `WorldCut` keeps the meshes. Returning to the same cut
  makes the buffers again.
- **With pages** a new cut frees its old ranges and writes the new meshes into them. In the prototype, the mesh part of the sync on
  hardware fell from about 1,100 to 20 ms.
- **Use separate pages for the cut's meshes.** They come and go together, so their pages empty completely, and the scene's pages don't
  fragment. This needs a mark on `RenderMesh` that `WorldCut` sets.
- **What remains after packing** (hardware, first cut, 0.68 s): cutting takes 0.19 s, 0.3 s is outside the render call, and the
  renderer takes 0.12 s. More GPU work wouldn't help much there. The next step would be the cut's answer and the cutting itself.

## 5. Recommendation in stages

### Stage 1: lookups
- **Change:** the map and the set of ids, used by `validate`, the cache, the shadow fit and `WorldCut::keep`. Consider checking the world
  once a picture instead of twice.
- **Risk:** a map that is out of date after the cut lends its meshes to the world. Build it where the list changes, or once for each
  check and each sync.
- **Test:** the existing world tests for duplicate and missing ids; `forgedcc_render_dump` identical on both adapters.
- **Measure:** a later picture at 1,000, 4,000 and 8,000 boxes. The checking time should grow in line with the count.

### Stage 2: pages
- **Change:** a new class for pages and their free ranges, in its own file. `MeshBuffers` becomes a page and two ranges. `encodeBundle`,
  `encodeCastBundle` and the direct draws in `drawCasts` pass `firstIndex` and `baseVertex`.
- **Details that matter:**
  - The signatures of lists and caster groups must include the page and both offsets. Otherwise an old bundle draws from a range that
    now holds another mesh.
  - All vertex buffers of a draw share one `baseVertex`, so the UV and face buffers of a page must have the same layout as its positions.
  - Neighbouring ranges should be uploaded in one write. The 24,000 separate writes cost 76 ms on hardware.
  - Start with small pages (suggested: 64 Ki vertices, doubling to 1 Mi), so that a small document doesn't pay for a large one.
- One of the **risks** is a stale range. With packing, a stale range would draw another mesh's triangles, while today the same mistake gives an error or draws nothing. UV sets that few meshes have
  waste space in a page.
- **Test:**
  - The allocator alone, without a GPU: random allocations and frees, no overlaps, and everything joined again at the end.
  - Random adds, edits, removals and cuts, each picture compared with one from a fresh cache, ids and depth included.
  - `forgedcc_render_dump` byte for byte on WARP and hardware.
  - `test_rules*.cc`: an unchanged frame still writes 0 bytes and encodes nothing. Add a count of buffers created, which should be 0 for a
    second cut of similar size.
- **Measure:** `forgedcc_render_times` with `--cut`, old and new in turns; the first cut, and memory after four cuts that differ (which may need an
  addition to that tool). The default small scene
  must not be more than 3% slower on WARP, the limit in `docs/renderer/README.md`.

### Stage 3: merged draws, optional
- **Decide after stage 2,** from later pictures of a real model on WARP.
- **Change:** option E with an index buffer for each list, for meshes below some size. Larger ones keep their own draw.
- **Test:** the dump again, plus hiding, mirrored objects, linked copies, mixed materials, a cut, and point light shadows.
- **Risk:** the most code of the three stages, touching every material program's vertex stage, for a gain on one adapter.

## 6. What would make this wrong
- **Real scenes have few, large meshes.** Then few buffers are made, and packing gains little. Stage 1 depends on the number of meshes and
  objects too, so it would also gain less.
- **Cuts of large scenes are rare,** and memory isn't a concern. Then stage 1 alone may be enough.
- **The memory isn't the 64 KB alignment.** The prototype's saving would still stand, since it was measured, but cheaper fixes might exist.
- **Most documents may have fewer than about 100 objects.** For such documents I estimate that packing saves at most some tens of milliseconds, so work on the startup time (6 to 8 s) would gain more.
- **A newer Dawn packs small buffers itself.** I didn't check whether that is planned.
- **The prototype left out hard parts:** it never freed a range, had one page, and left out UV sets and mirrored objects. Freeing adds work that
  isn't in the numbers; I expect it to be small (estimated).

## Questions for the owner
1. How many objects do the scenes you care about have, and do they mostly have their own meshes?
2. Is WARP a target for speed, or only for tests and machines without a GPU? Stage 3 depends on this.
3. Is several GB of memory for a cut of 4,000 objects a problem in your use? If so, stage 2 is urgent whatever the times say.
4. May `RenderMesh` get a mark for short-lived meshes, so that a cut has its own pages?
5. Should startup come before stage 2? Startup takes longer than any other single step that this report measured, and packing would not make startup any faster.

## Sources
Dawn's sources are at the pinned revision `0f88ff9bbaa18dd32720943eb31cbc91d5f8df0b`. The web pages were read
through a tool that summarizes them. [2] and [3] were then checked in the files themselves: `Alignment = 0`, heaps of at least 4 MB, and
the comment "D3D buffers are always resource size aligned to 64KB".

1. Microsoft, [D3D12_RESOURCE_DESC](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ns-d3d12-d3d12_resource_desc), "Buffers".
2. Dawn, `src/dawn/native/d3d12/BufferD3D12.cpp`, `Buffer::Initialize`.
3. Dawn, `src/dawn/native/d3d12/ResourceAllocatorManagerD3D12.cpp` and `.h`: placed resources in heaps of at least 4 MB.
4. MDN, [drawIndexed](https://developer.mozilla.org/en-US/docs/Web/API/GPURenderPassEncoder/drawIndexed).
5. MDN, [GPUSupportedLimits](https://developer.mozilla.org/en-US/docs/Web/API/GPUSupportedLimits).
6. MDN, [drawIndexedIndirect](https://developer.mozilla.org/en-US/docs/Web/API/GPURenderPassEncoder/drawIndexedIndirect).
7. Dawn, `docs/dawn/features/multi_draw_indirect.md`, and `webgpu.h` in the pinned package.
