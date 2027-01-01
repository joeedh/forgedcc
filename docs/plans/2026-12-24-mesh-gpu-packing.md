# Packing meshes into shared GPU buffers

**State:** draft 2 (2026-12-23), pressure-tested, approved by the owner without merged draws (2026-12-23); both stages are
built, see "Stage 1, as built" and "Stage 2, as built"; merged ([forgedcc#79](https://github.com/joeedh/forgedcc/pull/79)). It is stage 2 of the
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
   of milliseconds at most. *Recommended: yes, if you expect such scenes. If you don't expect such scenes, work on reducing startup time (6 to 8 s) instead.*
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
`render/pages/ranges.h` and `page_plan.h`, tested by `tests/render/test_mesh_pages.cc` (`ctest -R render_mesh_pages`). Stage 2 uses them.

**What stage 2 calls in a sync:** `begin()`, then `release()` and `want()` for the meshes' ranges, `place()`, and `end()`. After `place()`,
`made()` lists the pages that need buffers and `moved()` says which ranges to write whole. After `end()`, `released()` lists the pages whose
buffers go. A range that is found to be needed later, such as turned indices, can be asked for before a second `place()`.

**What the rules left open, and what was chosen**
- **"1/8 of the largest page"** is of the largest size possible, not of the largest page alive. Otherwise a first mesh would have nothing to be compared
  with. A range of exactly 1/8 still shares.
- **A range in a shared page has no spare room.** So a mesh that grows there moves with every edit and is written whole, as today. Only a page
  of its own has the extra quarter.
- **A mesh that outgrows its range counts as moved, even if its new range starts at the same element as the old one.**
  This rule sometimes encodes a bundle again without need, and it keeps the rule for generations simple.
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

## Stage 2, as built (2026-12-24)
- `render/pages/mesh_pages.h` has the pages' buffers and the uploads. `RenderCache::MeshRanges` replaces `MeshBuffers`.
- `MeshDraws` in `passes/lists.cc` sets a buffer only when it differs from the last one set.
- The new test is `tests/render/test_pages.cc` (`ctest -R render_pages`).

**The goals.** 4,000 unit boxes with a mesh each, whole headless requests at 768×768 with the preset `inspect`, after a one-box document had made the
pipelines ready. Four rounds on each adapter, a new process for each run, old and new in turn. Medians, with the lowest and highest in brackets. The
machine's load before the runs was 11 to 21%.

| | RTX 5050, before | RTX 5050, pages | WARP, before | WARP, pages |
|---|---|---|---|---|
| First cut | 1.81 s (1.76 to 1.87) | 0.70 s (0.66 to 0.71) | 2.60 s (2.48 to 2.66) | 1.18 s (1.14 to 1.23) |
| The next three cuts | 1.70 s (1.09 to 2.04) | 0.65 s (0.62 to 0.74) | 3.40 s (2.21 to 4.28) | 1.12 s (1.03 to 1.21) |
| First picture of the boxes | 1.94 s (1.88 to 2.00) | 1.38 s (1.36 to 1.40) | 2.14 s (2.06 to 2.15) | 1.68 s (1.60 to 1.72) |
| Later picture | 0.26 s (0.23 to 0.29) | 0.24 s (0.22 to 0.27) | 0.54 s (0.47 to 0.58) | 0.53 s (0.42 to 0.57) |
| Memory before any cut | 2.9 GB | 1.8 GB | 2.9 GB | 1.8 GB |
| Memory after four different cuts | 9.8 GB | 1.9 GB | 9.7 GB (9.6 to 9.8) | 1.9 GB (1.8 to 2.0) |

- The first cut is within its target of half the old time: it takes 38% of that time on the RTX 5050 and 45% on WARP. On WARP the slowest new run took just
  under half as long as the fastest old one.
- **The target of at most 2.5 GB after four cuts was met.** The target counts the memory that forgedcc's process has committed.
- **Later pictures no slower: met.** The difference is within the spread.
- **The small scene at most 3% slower: met.** `forgedcc_render_times 100 warp 512 --cores 3 --repeat 15`, eight rounds, load 11 to 26%. The median render time
  went from 46.4 ms (45.9 to 47.8) to 45.2 ms (45.0 to 48.4), so it is about 3% faster.
- **The target of unchanged pictures was met.** `forgedcc_render_dump` wrote 104 files on each adapter, before and after, and all are the same byte for byte. So are the
  PNGs of all the runs in the table.

**What the plan left open, and what was chosen**
- **A new UV set gets the lowest stream number that is free in its mesh.** Adding a UV set doesn't change the stream numbers of the mesh's existing sets.
- **A sync collects every request for a range before it allocates the first range,** so a mesh that grows can use the space that other meshes freed in the same sync.
- **A mesh whose index range moves gives up its turned indices.** They are made again in the same sync if a mirrored object is still drawn.
- **A mesh without triangles has no ranges.** It gets new ones, and is written whole, when it has triangles again.
- **Writes wait in one run for each buffer.** That memory is freed at the end of the sync.
- **Clearing the cache is `Renderer::render`'s work,** so every caller gets it, not only documents.

**The tests**
- **The random test** runs 60 steps with each of three seeds: plain, with shadows, and with shadows and cuts. Several changes are made in a step. It compares
  the picture, ids, depth, normals and face numbers with a new cache's.
- **It also checks the generation rule itself.** Pictures alone showed only one of three deliberate breaks:
  - With no new generation for a moved range, two of the three seeds drew wrong ids or a wrong picture.
  - With none for moved turned indices, or for a UV set's stream, every picture was still right. The lists' signatures have other
    signs of those changes today: whether an object is mirrored, the index count, and the program's list.
  - With the rule checked itself, all three breaks fail the test.
- **A second cut** of 1,024 boxes makes no buffers. Nor do the third, going back to no cut, and a cut after that.
- **A failed frame** is made by giving a new page's buffer a usage that WebGPU refuses. The next frame uploads every mesh and is right, and the one after it writes
  0 bytes.

**Not checked:** I did not test these cases: a real out-of-memory failure, several documents at once, real models, or meshes near the 256 MiB limit.

## Risks
- **A stale range draws another mesh's triangles, without an error.** Dawn checks the range of indices, but not the vertices that `baseVertex` leads
  to. The one rule for generations and the random test are the guard.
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
