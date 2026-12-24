# Packing meshes into shared GPU buffers

**State:** draft 1 (2026-12-23), not approved. It is stage 2 of the
[design report](../research/2026-12-24-mesh-gpu-packing.md), which has the measurements and the options that were turned down.
Stage 1, the lookups, is [forgedcc#74](https://github.com/joeedh/forgedcc/pull/74). Merged draws, the report's stage 3, aren't part of this
plan.

## Goal
- **Now:** each mesh has its own GPU buffers, four or more. A buffer costs about 33 µs to make and 64 KB of memory, however small
  the mesh is. The first cut of 4,000 boxes makes 32,000 buffers and takes the process to 5 GB.
- **Then:** meshes share a few large buffers, and a mesh is a range in them.

| 4,000 boxes, RTX 5050, whole headless request | With the lookups | Goal |
|---|---|---|
| First cut | 1.96 s | at most 0.9 s |
| Process memory after four different cuts | 9.3 GB | at most 2.5 GB |
| Later picture | 0.25 s | no slower |
| The default small scene on WARP at 512² | – | at most 3% slower (`docs/renderer/README.md`) |

- **Pictures stay the same,** byte for byte, on both adapters.

## Decisions for the owner
Each has a recommendation, which the plan assumes.

1. **Build this at all?** It helps scenes with thousands of separate meshes, and most of all their cuts. With under about 100 objects it saves tens of
   milliseconds. *Recommended: yes, if such scenes or their memory matter to you. If not, starting forgedcc (6 to 8 s) is the better target.*
2. **May `RenderMesh` get a mark for short-lived meshes?** The cut sets it, and its meshes then get pages of their own, which empty
   completely when the cut goes. *Recommended: yes.*
3. **Leave merged draws out?** They made later pictures about 0.1 s faster on WARP and changed nothing clear on the RTX 5050, for the most code of all
   the steps. *Recommended: yes, leave them out until a real model shows the need.*

## Design

### Ranges (no GPU)
- **`RangeAllocator`** (`render/pages/ranges.h`): hands out ranges of a page of N elements, first fit, and joins freed neighbours. It knows nothing of
  buffers, so it is tested alone.

### Pages
- **`MeshPages`** (`render/pages/mesh_pages.h`, `.cc`) owns the buffers. It has two kinds of page, because a draw sets its index buffer
  apart from its vertex buffers:
  - **A vertex page** has parallel streams of the same length: positions (12 bytes), normals (12), and, made when first needed, face
    numbers (4) and UV sets (8 each). One vertex range serves them all, since a draw has one `baseVertex`.
  - **An index page** is one buffer of 32-bit indices. A mesh's turned indices, for mirrored objects, are a second range in any index
    page, so one mirrored mesh doesn't double a page.
- **Sizes:** the first vertex page holds 16 Ki vertices, and each new one twice the last, up to 1 Mi (12 MB for positions). Index pages hold
  64 Ki to 4 Mi indices. A mesh too large for the largest page gets one of its own, of exactly its size. The extractor already
  refuses a mesh that needs a buffer over 256 MiB.
- **Lifetimes:** meshes with the mark `shortLived` have pages of their own. An empty page is released, except one of each kind and lifetime,
  which is kept for the next cut.
- **No compaction.** A page that stays mostly empty is left alone. The tests report how full pages are after many edits, and compaction is
  added only if that shows a need.

### UV sets
- A page's UV streams are numbered, not named: a mesh's k-th drawn set is in stream k, and the mesh keeps the name of each. So a set that few meshes have
  costs no page a stream of its own.
- A set keeps its number while the mesh has it. A number is given again only with a new generation (below).

### What makes a bundle stale
- **One rule:** a mesh's `generation` changes whenever anything that a bundle binds or passes for it changes: its page, either
  range, or the stream of a UV set. Generations are never used twice.
- The signatures of the draw lists and the caster groups already hold the generation and the index count, so they don't change.
- The turned range is made in the first frame that draws the mesh mirrored. The list's signature already holds whether each item is mirrored.

### Uploads
- A mesh whose version changed and that still fits its ranges is written in place, only its changed ranges, as now.
- Writes that lie next to each other in one buffer are joined and sent as one, in pieces of at most 4 MB. New meshes are given
  neighbouring ranges, so 4,000 new boxes need a few writes per stream, not 4,000.
- `bytesUploaded` still counts the bytes asked for, so the tests' numbers don't change. `SyncCounts` gets `buffersCreated`.

### Draws
- `encodeBundle`, `encodeCastBundle` and the direct draws in `drawCasts` (`passes/lists.cc`) set a buffer only when it differs from
  the last one set, and pass `firstIndex` and `baseVertex`.
- The order of draws, the slots and the shaders stay as they are. The mesh shaders read no vertex number (`SV_VertexID`), which `baseVertex` would
  change.

## Stages
Each has its own PR, and is measured against the one before, old and new in turn.

1. **Ranges and pages,** used by nothing yet.
   - Test without a GPU: random allocations and frees, checked against a plain list; no overlaps; one free range at the end.
   - Test on both adapters: pages are made, filled, emptied and released as described, by the number of buffers made.
2. **The cache draws from pages.** `MeshBuffers` becomes ranges; its old buffers go.
   - `forgedcc_render_dump`: all files the same on WARP and the RTX 5050.
   - A new test does random things to a world (add, edit, grow, shrink, remove, hide, mirror, UV sets added and removed, cuts). After each, the picture,
     ids, depth and normals must equal those of a cache made fresh for that world. A bundle that draws from an old range shows up here.
   - The existing rules tests (`test_rules*.cc`): an unchanged frame writes 0 bytes and encodes nothing.
3. **The cut's own pages:** the mark, set in `WorldCut::keep`, and the spare pages.
   - A second cut of about the same size makes no buffers. Four cuts that differ don't add memory after the second.
   - Measure everything in the table under "Goal", and write the results here, in the report and in `docs/headless.md`.

**Stop after stage 2** if the first cut isn't under 1.2 s by then: the prototype's gain would not have survived freeing ranges, and the design
needs another look before stage 3.

## Risks
- **A stale range draws another mesh's triangles,** where a stale buffer today gives an error or nothing. The one rule for generations and the random test
  are the guard.
- **Small documents pay for pages they don't fill.** The first pages take about 0.7 MB, against 0.25 MB for one box today.
- **A page's buffer is cleared when it is first written in part.** Dawn probably does this. It should cost little, but it wasn't measured apart.
- **Large meshes gain nothing.** They are the case where one buffer for each mesh was already right.

## Claims to test
1. Dawn allows `firstIndex` and `baseVertex` in render bundles without a feature, together with a `firstInstance` other than 0.
2. No shader that draws meshes, material programs included, reads the vertex number.
3. The generation and the index count are enough for the signatures of lists and caster groups, also for turned indices, face numbers and UV sets.
4. Nothing outside the cache and `passes/lists.cc` uses a mesh's buffers.
5. A freed range can be written again in the same sync without disturbing a frame submitted earlier.
6. The cut's meshes all go through `WorldCut::keep`, and a moved `RenderMesh` keeps its mark.
7. Joining writes and giving out neighbouring ranges works for a real first cut, whose clipped meshes and faces come in turns.
8. The goals are within reach when ranges are freed and pages have limits, which the prototype didn't have.
