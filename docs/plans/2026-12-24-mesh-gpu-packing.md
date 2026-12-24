# Packing meshes into shared GPU buffers

**State:** draft 2 (2026-12-23), pressure-tested, approved by the owner without merged draws (2026-12-23); stage 1 is built, see
"Stage 1, as built". It is stage 2 of the
[design report](../research/2026-12-24-mesh-gpu-packing.md), which has the measurements and the options that were turned down.
It builds on the report's stage 1, the lookups ([forgedcc#74](https://github.com/joeedh/forgedcc/pull/74)).

## Goal
- **Now:** each mesh has its own GPU buffers, four or more. A small buffer costs about 33 µs to make and 64 KB of memory, however
  little is in it. The first cut of 4,000 boxes makes 32,000 buffers.
- **Then:** meshes share a few large buffers, and a mesh is a range in them.

4,000 boxes with a mesh each, whole headless requests, both columns with the lookups. "Pages" is a rough version of this design, written for the
pressure test and thrown away.

| | RTX 5050, #74 | RTX 5050, pages | WARP, #74 | WARP, pages |
|---|---|---|---|---|
| First cut | 1.9 to 2.0 s | 0.74 s | 2.73 s | 1.23 s |
| Later picture (median) | 0.30 s | 0.27 s | 0.58 s | 0.58 s |
| Process memory after four different cuts | 9.3 GB | 1.8 GB | 9.1 GB | 1.9 GB |

**What must hold at the end,** old and new measured in turn:
- The first cut takes at most half as long as before, on both adapters.
- At most 2.5 GB after four different cuts.
- Later pictures are no slower, and the default small scene on WARP at 512² is at most 3% slower (`docs/renderer/README.md`).
- Pictures, ids, depth and normals are the same, byte for byte, on both adapters.

## Decisions for the owner
Both decided as recommended (2026-12-23): build this, after the first picture's startup, and leave merged draws out.

1. **Build this?** It helps scenes with thousands of separate meshes, most of all when they are cut. With under about 100 objects it saves tens
   of milliseconds at most. *Recommended: yes, if you expect such scenes. If not, startup (6 to 8 s) is the better target.*
2. **Leave merged draws out?** They are the report's stage 3: about 0.1 s off later pictures on WARP, nothing clear on the RTX 5050, and
   the most code. *Recommended: yes, until a real model shows the need.*

## Design

### Ranges, without a GPU
- `RangeAllocator` (`render/pages/ranges.h`) hands out ranges of a page of N elements, first fit, and joins freed neighbours.
- `PagePlan` (`render/pages/page_plan.h`) decides which page a range comes from, and when a page is made or released. It knows
  sizes and no buffers, so the rules below are tested without a GPU.

### Pages
`MeshPages` (`render/pages/mesh_pages.h`) owns the buffers. There are two kinds of page, since a draw sets its index buffer apart from its
vertex buffers.
- **A vertex page** has parallel streams of one length: positions (12 bytes a vertex) and normals (12), and, made when first needed, face
  numbers (4) and UV sets (8 each). One range serves them all, since a draw has one `baseVertex`.
- **An index page** is one buffer of 32-bit indices. A mesh's turned indices, for mirrored objects, are a second range in any index page.

Rules for pages:
- **Size of a new page:** twice the largest shared page now alive, from 16 Ki vertices up to 1 Mi, and from 64 Ki indices up to 4 Mi. A range
  that wouldn't fit gets the next power of two that holds it.
- **Large meshes:** a range over 1/8 of the largest size a shared page can have (131,072 vertices, 524,288 indices) gets a page of its own, with a quarter more room than it needs, up to the 256 MiB that a
  buffer may have. That page goes when the mesh leaves it.
- **Order in a sync:** first free the ranges of meshes that are gone or have outgrown theirs, then hand out new ones. Freeing first lets a growing
  mesh use its old room again.
- **Releasing:** only at the end of the sync, and the largest empty shared page of each kind is kept. So the next cut finds room.
- **No compaction.** 40,000 random extrusions of 4,000 boxes left pages 50 to 82% full (simulated).

### UV sets
- A page's UV streams are numbered. A mesh's k-th drawn set is in stream k, and the mesh keeps each set's name, so different names share a stream.
- One mesh with a UV set gives its whole page that stream: 8 MB for the largest page.
- A set keeps its number while the mesh has it.

### What makes a bundle stale
- **One rule:** a mesh's `generation` changes whenever anything that a bundle uses for it changes: a page, a range, or the stream of
  a UV set. A generation is never used twice.
- The signatures of draw lists and caster groups already hold the generation and the index count, so they stay as they are.
- **A moved range is written whole.** Moving a vertex range forgets the versions of the face numbers and UV sets with it, and moving an index range
  that of the turned indices. The mesh's lists of changed ranges are used only when neither range moved.

### Uploads
- Writes that lie next to each other in one buffer are sent as one, in pieces of at most 4 MB. In the rough version the
  upload of a first cut fell from 1.1 s to about 0.02 s, with making the buffers included.
- `bytesUploaded` still counts the bytes asked for, so the numbers in the tests don't change. `SyncCounts` gets `buffersCreated`.

### Draws
- `encodeBundle`, `encodeCastBundle` and the direct draws in `drawCasts` (`passes/lists.cc`) set a buffer only when it differs from
  the last one set, and pass `firstIndex` and `baseVertex`.
- The order of draws, the slots and the shaders don't change.

### When a frame fails
- **Today:** a document keeps its cache after a failed frame (`host/render/document.cc`). If making a buffer failed, the cache still
  holds that mesh as uploaded, and it stays broken. With pages that would be every mesh in the page.
- **Then:** a frame that fails after the sync began clears the cache, and the next frame uploads everything again.

## Stages
Each is a PR of its own.

1. **Ranges and the page plan,** used by nothing yet. Tests, without a GPU:
   - Random allocations and frees against a plain list: no overlaps, and one free range at the end.
   - Counts of pages made and how full they are, for the inputs that broke draft 1: two cuts in a row; a cut, no cut and a cut again; ten meshes of 530,000
     vertices; a mesh of 100,000 vertices that grows 8,000 times beside 4,000 boxes; a first mesh of 900,000 vertices.
2. **The cache draws from pages.** `MeshBuffers` becomes ranges.
   - `forgedcc_render_dump`: all files the same on WARP and the RTX 5050. The existing rules tests (`test_rules*.cc`) pass unchanged.
   - A new test does random things to a world: add, edit, grow, shrink to nothing and back, remove, hide, mirror, add and remove UV sets, cut. After each step the
     picture, ids, depth and normals equal those from a new cache. Point light and sun shadows are on in some of the runs.
   - In that test, freed ranges are filled with garbage, so a bundle that still draws from one shows it.
   - A second cut makes no buffers. A frame that is made to fail is followed by a right one.
   - The figures under "Goal", written here, in the report and in `docs/headless.md`.

**Stop and think again** if stage 2 misses the first two goals. It isn't merged then.

## Stage 1, as built (2026-12-24)
`render/pages/ranges.h` and `page_plan.h`, tested by `tests/render/test_mesh_pages.cc` (`ctest -R render_mesh_pages`). Nothing uses them yet.

**What stage 2 calls in a sync:** `begin()`, then `release()` and `want()` for the meshes' ranges, `place()`, and `end()`. After `place()`,
`made()` lists the pages that need buffers and `moved()` says which ranges to write whole. After `end()`, `released()` lists the pages whose
buffers go. A range that is found to be needed later, such as turned indices, can be asked for before a second `place()`.

**What the rules left open, and what was chosen**
- **"1/8 of the largest page"** is of the largest size possible, not of the largest page alive. Otherwise a first mesh would have nothing to be compared
  with. A range of exactly 1/8 still shares.
- **A range in a shared page has no spare room.** So a mesh that grows there moves with every edit and is written whole, as today. Only a page
  of its own has the extra quarter.
- **An outgrown range counts as moved even if it starts at the same element again.** That costs a bundle now and then, and keeps the
  rule for generations simple.
- **Pages of their own also go only at the end of the sync.** While a large mesh moves, its old and new buffers both exist. Today the old
  ones are destroyed first.
- **An empty page of its own isn't given to another large mesh.** So a second cut makes no buffers only if its meshes share pages. Meshes over the
  limit get new buffers with each cut, as today.
- **Over 256 MiB:** `want()` returns an error above 22,369,621 vertices or 67,108,864 indices, and changes nothing.

**Measured.** Fill is the part of the pages in use that meshes asked for; an empty spare page isn't counted. A box has 24 vertices and 36
indices. A cut makes two meshes for each box, with random sizes: 24 to 30 vertices and 36 to 60 indices, and a face of 3 to 6 corners.

| Input | Vertex pages made | Alive (empty) | Fill | Index pages made | Alive (empty) | Fill |
|---|---|---|---|---|---|---|
| 4,000 boxes | 3 | 3 | 84% | 2 | 2 | 73% |
| Then a first cut | 1 | 4 | 90% | 1 | 3 | 79% |
| Three more cuts in a row, each | 0 | 4 | 90% | 0 | 3 | 80% |
| Then no cut | 0 | 4 (1) | 84% | 0 | 3 (1) | 73% |
| Then a cut again | 0 | 4 | 90% | 0 | 3 | 80% |
| Ten meshes of 530,000 vertices, 3,180,000 indices | 10 | 10 | 80% | 10 | 10 | 80% |
| A first mesh of 900,000 vertices, 5,400,000 indices | 1 | 1 | 80% | 1 | 1 | 80% |
| Then 4,000 boxes | 3 | 4 | 80% | 2 | 3 | 80% |

A mesh of 100,000 vertices and 150,000 indices that grows 8,000 times beside 4,000 boxes. "Made" includes the first picture's pages, and "lowest" is the
lowest fill after any edit:

| Growth an edit (vertices, indices) | Mesh is | Vertex pages made | Most alive | Fill: lowest, end | Index pages made | Most alive | Fill: lowest, end |
|---|---|---|---|---|---|---|---|
| 16, 24 | after the boxes | 7 | 5 | 80%, 87% | 4 | 4 | 56%, 67% |
| 160, 240 | after the boxes | 15 | 5 | 80%, 90% | 11 | 4 | 56%, 82% |
| 16, 24 | before the boxes | 5 | 3 | 41%, 50% | 2 | 2 | 37%, 62% |
| 160, 240 | before the boxes | 13 | 3 | 41%, 77% | 10 | 4 | 35%, 67% |

- **40,000 random extrusions** of 4,000 boxes, 16 vertices and 24 indices each: 71% of the vertex pages and 54% of the index pages are
  full at the end. The lowest was 43% and 38%, below the 50% given under "No compaction". A new page is larger than all the smaller ones together, so the fill
  drops whenever one is made. The rule against compaction stays as it is.
- **Time:** the plan's part of a sync with 8,000 new ranges of each kind took about 1 ms for two of the cuts and 11 ms for the third, in one
  run on a machine that was also doing other work.

## Risks
- **A stale range draws another mesh's triangles, without an error.** Dawn checks the range of indices, but not the vertices that `baseVertex` leads
  to. The one rule for generations and the random test are the guard.
- **The small scene's 3% isn't settled.** The pressure test's runs were too noisy to tell. Stage 2 measures it with `forgedcc_render_times`.
- **Small documents** take about 0.7 MB for their first pages, against 0.25 MB for one box today.
- **Large meshes gain nothing,** and take up to a quarter more memory than today.

## Pressure test (2026-12-23)
A fresh agent got draft 1 and the code. It read the code and Dawn's sources, and built a rough version on top of #74 with several pages and freed ranges.

**Held**
- `firstIndex` and `baseVertex` work in render bundles together with `firstInstance`, without a feature (Dawn's source, and run).
- No shader that draws meshes reads the vertex number (read).
- Nothing outside the cache and `passes/lists.cc` uses a mesh's buffers; `renderer.cc` reads only the index count (read).
- A freed range can be written again in the same sync: writes run in the order they were queued (read, and run).
- The goals are within reach when ranges are freed and pages are limited (run, the table above). The color pictures were the same.
- The generation and the index count are enough for the signatures: run for plain meshes, only inferred for face numbers, turned indices and
  UV sets. Stage 2's random test has to show it.

**Broke, and what changed**

| Draft 1 | Input that broke it | Now |
|---|---|---|
| Nothing about failed frames | Making a page fails: all its meshes stay broken | A failed frame clears the cache |
| An empty page goes at once, except one | Two cuts in a row: the second made buffers again | Pages go at the end of the sync; the largest empty one stays |
| Any mesh up to 1 Mi vertices shares a page | Ten meshes of 530,000 vertices: pages half empty | Pages of their own above 1/8 of the largest page |
| No order for freeing and handing out | A large mesh that grows with every edit: thousands of pages, or pages 23% full | Free first, release last |
| "Twice the last" page | A first mesh of 900,000 vertices fits no first page | Next power of two that holds it |
| Only changed ranges are written | Only the indices outgrow their range | A moved range is written whole |
| A rare UV set costs a page nothing | One mesh with a UV set | The sentence was wrong; the design stays |
| Stop if the first cut isn't under 1.2 s | The machine's load decides that | At most half the time before, measured in turn |
| A cut's meshes get pages of their own, through a mark on `RenderMesh` | Measured: 0.75 s without the mark, 0.74 to 0.76 s with it. Without it, no cut after the first made a buffer | Left out, and the third stage with it |

**Not checked:** running out of memory for real, several documents at once, real models, and drawing UV sets, mirrored objects or point light shadows from
pages. The rules for large and growing meshes were only simulated.
