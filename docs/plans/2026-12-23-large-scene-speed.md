# Large scenes: faster headless requests

- **Status:** draft 1, 2026-12-23. The owner asked for better performance on large scenes. Not pressure-tested yet.
- **Repositories:** coredcc (stage 1), UberTopo (stage 2), forgedcc (stages 3 and 4).

## What is slow

Measured 2026-12-23 on the owner's machine: RelWithDebInfo, the software adapter (WARP), one run each. "4,000 boxes" is
4,000 objects with a complex each. "Grid" is one complex with 300 × 300 faces.

- **Every change costs a save of the whole document.** The worker saves it to memory after each request that may have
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
- **Cutting itself is fast:** 0.22 s for 4,000 boxes. The first picture of a cut spends 2.2 s in the renderer, uploading
  8,000 meshes.

## Stage 1: coredcc, a save that favors speed

- `saveLibrary(const Library &, SaveReport *, const SaveOptions &)` with `SaveOptions::fast`, false by default. It makes
  every `pack` of the save use the `fast` parameter that `pack` already has.
- The script facade: `saveLibrary(ctx, {fast: true})`.
- The format doesn't change: a reader doesn't care which mode compressed the data.
- Equal libraries still give equal bytes, for equal options.

## Stage 2: UberTopo, a complex that didn't change isn't written again

- `ComplexBlock` remembers the stream of its last save, with a stamp. `ComplexProvider::serialize` gives those bytes again
  while the stamp is the same.
- **The stamp** holds everything `topo::try_write` reads: the version of each of the nine groups it writes
  (`AttrGroup::version()`), the geometry store's `version()`, and by value the frame, `regions_dirty`, whether it is
  frozen, and the seven floors. Versions are unique in the process, so two different states never share one.
- **Memory:** a program that saves once shouldn't keep a second copy of every complex. The first save keeps only the
  stamp. The bytes are kept from the second save on that finds the stamp unchanged.
- The checks before the write (no data, an edit open) stay.

## Stage 3: forgedcc, the copies in memory use both

- `document.ts` makes its copies with `fast`. `document.save` writes the file with the usual compression and makes its
  copy separately, since digests are only compared between copies made the same way.
- Needs stages 1 and 2 merged and pinned.

## Stage 4: forgedcc, lists and pictures

- **Summary:** each item's path is resolved once, to a ref; its members are read through the ref.
- **`hide` and `isolate`:** what is drawn comes from the extracted world, without drawing it.
- **`cutAreas` and `overlaps`:** the 200 largest by area, with `cutAreaCount` and `overlapCount` beside them.
- **`docs/headless.md`** says that `FORGEDCC_ADAPTER=hardware` draws later pictures of 4,000 boxes in a third of the time
  or less, and what the limits are.

## What this leaves alone

- **Saving only when needed.** A script that only read still causes a save. The history's serial doesn't move for members
  that are set without undo, so it can't prove that nothing changed. After stages 1 and 2 such a save should be cheap.
- **Drawing one object at a time.** Most of a picture's time on WARP is its draws, about 0.12 ms an object. Drawing equal
  meshes together, or keeping many meshes in one buffer, would be a plan of its own.
- **Making a box** takes about 0.5 to 0.7 ms, and grows linearly.
- **`complexes[i]` in a client's own loop** still walks the library each time.

## Expected

- The wait after a change: 4,000 boxes from 2.4 s to about 0.3 s, the grid from 2.0 s to about 0.15 s.

## Tests

- **coredcc:** a fast save loads to an equal library; the default's bytes are what they were; two fast saves are equal.
- **UberTopo:** for each kind of edit, undo and redo, a save after it equals the bytes of a new copy of the block, which has
  nothing remembered. A test that changes each part of the stamp alone, and one that the first save keeps no bytes.
- **forgedcc:** `unsaved` is false right after `document.save` and after opening; a failed script goes back; the limits;
  hiding and isolating give the same pictures as before.
