# Large scenes: faster headless requests

- **Status:** draft 2, 2026-12-23, all stages written; "Outcome" says where each is. The owner asked for better performance on
  large scenes. Draft 1 was pressure-tested by a
  fresh agent; "What the pressure test changed" has the outcome.
- **Repositories:** coredcc (stage 1), UberTopo (stage 2), forgedcc (stages 3 and 4).

## What is slow

Measured 2026-12-23 on the owner's machine: RelWithDebInfo, the software adapter (WARP), one run each. "4,000 boxes" is
4,000 objects with a complex each. "Grid" is one complex with 300 × 300 faces.

- After every change, forgedcc saves the whole document. The worker saves the document to memory after each request that may have
  changed something, and the next request waits for that (`source/forgedcc/ts/headless/document.ts`, `keep`).

| | 4,000 boxes | Grid |
|---|---|---|
| The wait after setting one object's location | 2.4 s | 2.0 s |
| The same with lz4's fast mode in `pack` (an experiment) | 0.73 s | about 0.4 s |

- **Where a save in fast mode spends its time** (temporary timers, since removed):

| | 4,000 boxes | Grid |
|---|---|---|
| The whole `cdcc.saveLibrary` | 817 ms | 367 ms |
| UberTopo: a canonical copy of each complex | about 135 ms | about 0 ms |
| UberTopo: writing its groups | about 240 ms | about 155 ms |
| UberTopo: its content hash | about 120 ms | about 63 ms |
| lz4, fast | 86 ms | 49 ms |
| sha256 of the result, in the worker | not measured (2 ms for 1,000 boxes) | 16 ms |

- **Size:** fast mode's bytes are larger: 3.55 MB against 2.59 MB for 1,000 boxes, 25.6 MB against 23.2 MB for the grid.
- **`document.summary` of complexes:** 0.48 s for 200 of 4,000. `complexes[i]` walks the whole library, and the summary
  resolves it for each member of each item.
- **`hide` and `isolate`** draw the scene twice: once at 16 pixels to learn what is drawn (about 0.3 s for 4,000 boxes),
  then the picture.
- **`cutAreas` and `overlaps` have no limit.** 4,000 objects in one place gave so many overlaps that the answer failed
  with "Invalid string length".
- Cutting 4,000 boxes takes only 0.22 s. The first picture of a cut spends 2.2 s in the renderer, uploading
  8,000 meshes.

## Stage 1: coredcc, a save that will be repeated

- `SaveOptions::repeated`, false by default: another save of the library follows soon, as for a copy in memory after each
  change.
  - Every `pack` of the save uses lz4's fast mode, which `pack` already has as a parameter.
  - `BlockWriter::repeated()` tells providers. One may then keep what it wrote, to give it again next time.
- `saveLibrary(lib, report, options)` in C++, `saveLibrary(ctx, {repeated: true})` in scripts.
- The format doesn't change: `unpack` ignores the mode. A save without the option gives the bytes it always gave.
- Equal libraries still give equal bytes for equal options.

## Stage 2: UberTopo, a complex that didn't change isn't written again

- In a repeated save, `ComplexProvider::serialize` keeps the complex's stream in its `ComplexBlock`, with a stamp, and
  gives those bytes again while the stamp is the same. Other saves, undo snapshots and duplicates neither keep nor use
  them.
- A complex's **stamp** records everything that `topo::try_write` reads:
  - for each of the nine groups it writes, `AttrGroup::version()` **and** `schema_version()`;
  - the geometry store's `version()`;
  - by value: the frame (its doubles by their bits), `regions_dirty`, whether it is frozen, and the seven floors. Floors
    change without a version.
- **Why both versions:** `version()` is the newest of the columns' stamps and the schema's. Undo and redo of a column
  change put an old schema stamp back, which a newer column stamp hides.
- **Memory:** the kept stream isn't compressed. `byteSize` counts it.
- The checks before the write (no data, an edit open) stay in front. Saving stays on the document's thread, since reading
  a version writes a cache.

## Stage 3: forgedcc, the copies in memory are repeated saves

- All three places in `document.ts` that make a copy use `repeated`: `keep`, `backToCopy` and `document.save`. If one
  didn't, equal documents would have different digests, and each failed script would load the document again.
- `document.save` writes the file from an ordinary save, and takes its digest from the copy. If only the copy fails, the
  file is still reported as written, and `unsaved` counts it as changed until a copy works.
- Needs stages 1 and 2 merged and pinned.

## Stage 4: forgedcc, lists and pictures

- **`complexes[i]` and `scenes[i]`** come from a list of handles that is made again when the library's epoch has moved.
  The epoch moves when a block is made, destroyed or changes its state. This also helps clients' own loops and
  `path.describe`.
- **`hide` and `isolate`:** a new function `forgedcc::drawnObjects` names what a render would draw from the extracted
  world, without drawing. `applyVisibility` looks names up in a set.
- **`cutAreas` and `overlaps`:** `RenderSettings::cut.most`, 0 for all, limits each list to the largest by area, before
  any text is made. Equal areas keep their order. `cutAreaCount` and `overlapCount` say how many there are. The headless
  mode asks for 200 and gives both counts.
- Add to **`docs/headless.md`** what the limits are, and that `FORGEDCC_ADAPTER=hardware` draws later pictures of 4,000 boxes
  about twice as fast (corrected 2026-12-24; it said 2 to 6 times).

## What this leaves alone

- **Saving only when needed.** A script that only read still causes a save. The history's serial doesn't move for members
  that are set without undo, so it can't prove that nothing changed. After stages 1 and 2 such a save should be cheap.
- **Drawing one object at a time.** Most of a picture's time on WARP is its draws, about 0.12 ms an object. Drawing equal
  meshes together, or keeping many meshes in one buffer, would be a plan of its own.
- **Making a box** takes about 0.5 to 0.7 ms, and grows linearly.
- **Thousands of objects in one place** still make the cut itself slow: every pair overlaps.

## Expected

| The wait after a change | 4,000 boxes | Grid |
|---|---|---|
| Now | 2.4 s | 2.0 s |
| Of another block | about 0.3 s | about 0.15 s |
| Of the grid itself | | about 0.4 s |

## What the pressure test changed

- **Broke: "two different states never share a stamp".** Unwrap, rename a layout, undo twice and redo twice gave one
  version for two layout names. The stamp now has `schema_version()` too.
- **Broke: "members are read through the ref".** A path can't begin with a ref. The list itself is made fast instead.
- **Broke: keeping bytes from the second save on.** The first change would have gained nothing, and any program that saves
  twice would have kept a second copy of every complex. The option says it instead.
- **Broke: one expected time for every change.** The table in "Expected" now gives each kind of change its own time.
- **Found: the limit on overlaps must apply in C++**, before 8 million strings are made, and `applyVisibility` compared
  every name with every other.
- **Survived:** the rest of the stamp, refusing to save during an edit, reading either compression mode, comparing digests
  when every copy is made alike, and knowing what is drawn without drawing it.

## Tests

- **coredcc:** a repeated save loads to an equal library; the default's bytes are what they were; two repeated saves are
  equal; providers see the option only in a repeated save.
- **UberTopo:** after each step of a list of edits, undo and redo, a repeated save equals an ordinary one. The steps include
  unwrap, rename and delete of a layout, with two saves before the last redo. An ordinary save keeps nothing.
- **forgedcc:** `unsaved` is false right after `document.save` and after opening; a failed script goes back; the limits;
  hiding and isolating give the same pictures as before.

## Outcome (2026-12-23)

- **Stage 1:** merged, [coredcc#17](https://github.com/joeedh/coredcc/pull/17). Its review added an audit: in tests and Debug builds a
  repeated save also writes each payload the ordinary way, and fails if the two differ.
- **Stage 2:** merged, [UberTopo#6](https://github.com/joeedh/UberTopo/pull/6).
- **Stage 3:** built on branch `forgedcc/repeated-copies`, with both pinned.
- **Stage 4:** merged, [forgedcc#69](https://github.com/joeedh/forgedcc/pull/69).

Times in milliseconds through the headless mode (WARP, one run each, some a median of 3). "Before" is forgedcc at `178cba1`,
"after" has all four stages.

| 4,000 boxes | Before | After |
|---|---|---|
| The wait after setting one object's location | 2,400 | 250 |
| The wait after the script that made them | not kept | 930 |
| `document.summary` of everything | 560 | 110 |
| A picture with one object isolated | 960 | 590 |
| A second picture | 680 | 710 |
| The first picture of a cut | 3,100 | 3,050 |

- **The grid:** the wait after another object's change went from about 2,000 to 200 ms, and to 380 ms after the grid itself was made.
- **4,000 objects that share one complex:** a wait of 50 ms.
- Pictures of the whole scene and the first cut are no faster than before. The first cut spends its time making a separate GPU mesh for each of 8,000 meshes.
  Keeping many meshes in one buffer is the next thing to look at, and needs a plan.
- **`forgedcc::drawnObjects`** returns a `RenderResult` with only its id table, so scripts have no new type to learn.
